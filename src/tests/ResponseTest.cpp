#include <gtest/gtest.h>

#include <dsspapiv1/ArchitectureErrors.h>
#include <dsspapiv1/ResponseCodec.h>
#include <dssphttp/Response.h>

namespace dssp::tests {

    TEST(Response, ApplicationInfoSerializesFlatVersionCapabilitiesAndServerMetadata) {
        const api_v1::dto::ApplicationInfoResponse info{
            {3, 2},
            {true, true, true, api_v1::dto::ServerMediaCapabilities{{"data"}, {"data"}, 1024}},
            api_v1::dto::ServerImplementationInfo{"Test Server", "1.2.3"}};
        const auto body = api_v1::toJson(info);
        EXPECT_FALSE(body.isMember("dssp"));
        const auto &version = body["apiVersion"];
        ASSERT_TRUE(version.isObject());
        ASSERT_TRUE(version["major"].isIntegral());
        ASSERT_TRUE(version["minor"].isIntegral());
        EXPECT_EQ(version.size(), 2U);
        EXPECT_EQ(version["major"].asUInt(), 3U);
        EXPECT_EQ(version["minor"].asUInt(), 2U);
        EXPECT_TRUE(body["capabilities"]["synthesis"].asBool());
        EXPECT_TRUE(body["capabilities"]["extraction"].asBool());
        EXPECT_TRUE(body["capabilities"]["streaming"].asBool());
        EXPECT_EQ(body["capabilities"]["media"]["inputSchemes"][0].asString(), "data");
        EXPECT_EQ(body["capabilities"]["media"]["outputSchemes"][0].asString(), "data");
        EXPECT_EQ(body["capabilities"]["media"]["maxPayloadBytes"].asUInt64(), 1024U);
        EXPECT_EQ(body["server"]["name"].asString(), "Test Server");
        EXPECT_EQ(body["server"]["version"].asString(), "1.2.3");
    }

    TEST(Response, EmptyCollectionsKeepTheirContractTypes) {
        const auto extractors = api_v1::toJson(api_v1::dto::ExtractorList{});
        for (const auto key : {"note", "tempo", "pitch", "separation"}) {
            EXPECT_TRUE(extractors[key].isArray());
            EXPECT_TRUE(extractors[key].empty());
        }

        const auto separator = api_v1::toJson(api_v1::dto::SeparationExtractorInfo{});
        EXPECT_TRUE(separator["tracks"].isArray());
        EXPECT_TRUE(separator["tracks"].empty());
        EXPECT_TRUE(separator["inputAudio"].isObject());
        EXPECT_FALSE(separator.isMember("outputAudio"));
        EXPECT_FALSE(api_v1::toJson(api_v1::dto::ExtractorInfo{}).isMember("tracks"));
        const auto parameters = api_v1::toJson(api_v1::dto::ParameterResponse{});
        EXPECT_TRUE(parameters["output"]["parameters"].isObject());
        EXPECT_FALSE(parameters.isMember("state"));
        const auto envTag = api_v1::toJson(api_v1::dto::EnvTagResponse{{"tag"}});
        EXPECT_EQ(envTag["output"]["envTag"].asString(), "tag");
        const auto avatar = api_v1::toJson(api_v1::dto::SingerAvatarResponse{std::nullopt});
        EXPECT_TRUE(avatar["avatarUrl"].isNull());
        const auto group = api_v1::toJson(api_v1::dto::GroupMetadata{});
        EXPECT_TRUE(group["languages"].isObject());
        EXPECT_TRUE(group["languages"].empty());
        EXPECT_EQ(group["durationMode"].asString(), "skip");
        EXPECT_TRUE(group["parameterPipeline"].isObject());
        EXPECT_TRUE(group["audioDependencies"].isArray());
        EXPECT_TRUE(group.isMember("archSpecificInfo"));
        EXPECT_TRUE(group["archSpecificInfo"].isNull());
        EXPECT_FALSE(group.isMember("defaultArchExtra"));
        const auto architecture = api_v1::toJson(api_v1::dto::ArchitectureMetadata{});
        EXPECT_TRUE(architecture["parameters"].isArray());
        EXPECT_TRUE(architecture.isMember("defaultArchExtra"));
        EXPECT_TRUE(architecture["defaultArchExtra"].isNull());
        EXPECT_FALSE(architecture.isMember("archExtraSchema"));
    }

    TEST(Response, ValidationProblemsContainReasonsAndPointersWithAboutBlankType) {
        const auto response = http::problemResponse(http::ValidationError({{"/input/notes/0/cent", "maximum", "Too high"}}));
        ASSERT_EQ(response->statusCode(), drogon::k400BadRequest);
        EXPECT_EQ(response->contentTypeString(), "application/problem+json");
        const auto json = response->getJsonObject();
        ASSERT_NE(json, nullptr);
        EXPECT_EQ((*json)["type"].asString(), "about:blank");
        EXPECT_EQ((*json)["status"].asInt(), 400);
        EXPECT_EQ((*json)["errors"][0]["pointer"].asString(), "/input/notes/0/cent");
        EXPECT_EQ((*json)["errors"][0]["detail"].asString(), "Too high");
    }

    TEST(Response, InternalCauseIsNotPublishedInProblemDetails) {
        http::RequestErrors error{http::HttpBoundaryError("Parser failure", std::make_shared<ExternalError>("private resource location", NativeDiagnostic{"test", "parse", "native", 5}))};
        const auto response = http::problemResponse(error);
        EXPECT_EQ(response->statusCode(), drogon::k500InternalServerError);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");
        EXPECT_EQ(response->body().find("private resource location"), std::string_view::npos);
    }

    TEST(Response, ArchitectureErrorsUseExplicitStatusesStandardTypesAndKeepNativeCausesPrivate) {
        const auto missing = api_v1::architectureProblemResponse(arch::CatalogErrors{arch::ResourceNotFoundError("Missing group")});
        EXPECT_EQ(missing->statusCode(), drogon::k404NotFound);
        EXPECT_EQ((*missing->getJsonObject())["type"].asString(), "about:blank");

        const auto invalid = api_v1::architectureProblemResponse(arch::EnvironmentErrors{arch::InvalidInputError("Invalid speaker")});
        EXPECT_EQ(invalid->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*invalid->getJsonObject())["type"].asString(), "about:blank");
        EXPECT_EQ((*invalid->getJsonObject())["detail"].asString(), "Invalid speaker");

        const auto notFoundInput = api_v1::architectureProblemResponse(arch::SynthesisErrors{arch::InvalidInputError(arch::InputErrorCategory::ResourceNotFound, "Missing singer")});
        EXPECT_EQ(notFoundInput->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*notFoundInput->getJsonObject())["type"].asString(), "urn:dssp:error:resource-not-found");

        const auto outputMedia = api_v1::architectureProblemResponse(arch::SynthesisErrors{arch::InvalidInputError(arch::InputErrorCategory::UnsupportedOutputMedia, "Unsupported format")});
        EXPECT_EQ(outputMedia->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*outputMedia->getJsonObject())["type"].asString(), "urn:dssp:error:unsupported-output-media");

        const auto failure = api_v1::architectureProblemResponse(arch::SynthesisErrors{arch::OperationError("Failed model execution", std::make_shared<ExternalError>("private model path", NativeDiagnostic{"dsinfer", "execute", "native", 7}))});
        EXPECT_EQ(failure->statusCode(), drogon::k500InternalServerError);
        EXPECT_EQ((*failure->getJsonObject())["type"].asString(), "about:blank");
        EXPECT_EQ(failure->body().find("private model path"), std::string_view::npos);
        EXPECT_EQ((*failure->getJsonObject())["detail"].asString(), "Architecture operation failed");
    }

    TEST(Response, AstAndParameterDefinitionUseSchemaFieldNames) {
        api_v1::dto::ParameterPresentation presentation;
        presentation.displayValueMappingExpression.value = api_v1::dto::AST::Operation{"*", {api_v1::dto::AST{12800.0}, api_v1::dto::AST{api_v1::dto::AST::Operation{"x", {}}}}};
        api_v1::dto::ParameterDefinition definition{"pitch", "Pitch", 0.0, presentation};
        const auto json = api_v1::toJson(definition);
        EXPECT_EQ(json["id"].asString(), "pitch");
        EXPECT_EQ(json["name"].asString(), "Pitch");
        EXPECT_DOUBLE_EQ(json["defaultValue"].asDouble(), 0.0);
        EXPECT_EQ(json["presentation"]["displayValueMappingExpression"]["operator"].asString(), "*");
        EXPECT_TRUE(json["presentation"].isMember("fallbackOnDefaultValue"));
        EXPECT_EQ(json["presentation"]["displayValueDecimalPlaces"].asUInt(), 2U);
    }

}
