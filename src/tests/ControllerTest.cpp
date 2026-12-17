#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

#include <gtest/gtest.h>

#include <dsspapiv1/Controllers.h>
#include <dssplocalization/Catalog.h>
#include <dssptests/TestArchitecture.h>
#include <dssptests/TestCoroutine.h>

namespace dssp::tests {
    namespace {
        drogon::HttpRequestPtr jsonRequest(std::string body) {
            auto request = drogon::HttpRequest::newHttpRequest();
            request->setMethod(drogon::Post);
            request->addHeader("content-type", "application/json");
            request->setBody(std::move(body));
            return request;
        }

        drogon::HttpRequestPtr queryRequest(std::initializer_list<std::pair<std::string, std::string>> params) {
            auto request = drogon::HttpRequest::newHttpRequest();
            for (const auto &[key, value] : params) {
                request->setQueryParameter(key, value);
            }
            return request;
        }
    }

    TEST(Controller, InfoReturnsFlatApiVersionCapabilitiesAndServerIdentity) {
        api_v1::ApplicationController application(std::make_shared<http::RequestLifetimeRegistry>(), 4096);
        drogon::HttpResponsePtr response;
        application.info(drogon::HttpRequest::newHttpRequest(), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        const auto body = response->getJsonObject();
        ASSERT_NE(body, nullptr);
        EXPECT_FALSE(body->isMember("dssp"));
        const auto &version = (*body)["apiVersion"];
        ASSERT_TRUE(version.isObject());
        ASSERT_TRUE(version["major"].isIntegral());
        ASSERT_TRUE(version["minor"].isIntegral());
        EXPECT_EQ(version.size(), 2U);
        EXPECT_EQ(version["major"].asUInt(), 1U);
        EXPECT_EQ(version["minor"].asUInt(), 0U);
        EXPECT_TRUE((*body)["capabilities"]["synthesis"].asBool());
        EXPECT_TRUE((*body)["capabilities"]["extraction"].asBool());
        EXPECT_TRUE((*body)["capabilities"]["streaming"].asBool());
        EXPECT_EQ((*body)["capabilities"]["media"]["inputSchemes"][0].asString(), "data");
        EXPECT_EQ((*body)["capabilities"]["media"]["outputSchemes"][0].asString(), "data");
        EXPECT_EQ((*body)["capabilities"]["media"]["maxPayloadBytes"].asUInt64(), 4096U);
        EXPECT_EQ((*body)["server"]["name"].asString(), "DiffSinger Synthesis Program");
        EXPECT_FALSE((*body)["server"]["version"].asString().empty());
    }

    TEST(Controller, EnvTagDoesNotUseRequestCancellationAndReturnsOutputEnvelope) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        api_v1::SynthesisController controller(lifetime, testCatalog());
        lifetime->cancelAll();
        drogon::HttpResponsePtr response;
        controller.envTag(jsonRequest(R"({"context":{"arch":"diffsinger","singers":[{"id":"unknown"}]}})"), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_EQ((*response->getJsonObject())["output"]["envTag"].asString(), "");
    }

    TEST(Controller, AbsentInjectedArchitectureDetailsReturn404AndMissingQueryParamsReturn400) {
        api_v1::CatalogController catalog(testCatalog());
        drogon::HttpResponsePtr response;
        catalog.singer(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        ASSERT_NE(response->getJsonObject(), nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k404NotFound);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");

        catalog.group(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}}), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k404NotFound);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");

        catalog.singer(drogon::HttpRequest::newHttpRequest(), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k400BadRequest);
        EXPECT_EQ((*response->getJsonObject())["errors"].size(), 2U);
    }

    TEST(Controller, ArchitectureCatalogListsTheInjectedImplementationInItemsEnvelopes) {
        api_v1::CatalogController controller(testCatalog());
        const auto request = drogon::HttpRequest::newHttpRequest();
        drogon::HttpResponsePtr response;
        controller.architectures(request, [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        const auto list = response->getJsonObject();
        ASSERT_NE(list, nullptr);
        ASSERT_TRUE((*list)["items"].isArray());
        ASSERT_EQ((*list)["items"].size(), 1U);
        EXPECT_EQ((*list)["items"][0]["id"].asString(), "diffsinger");
        EXPECT_TRUE((*list)["items"][0]["parameters"].isArray());

        controller.architecture(queryRequest({{"id", "diffsinger"}}), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_EQ((*response->getJsonObject())["id"].asString(), "diffsinger");

        controller.singers(request, [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["items"].isArray());
        EXPECT_TRUE((*response->getJsonObject())["items"].empty());

        controller.singers(queryRequest({{"group", "group-1"}}), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k400BadRequest);
    }

    TEST(Controller, UnknownArchitectureHasCatalogAndProcessStatuses) {
        api_v1::CatalogController catalog(testCatalog());
        drogon::HttpResponsePtr response;
        catalog.architecture(queryRequest({{"id", "future"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k404NotFound);
        EXPECT_EQ(response->contentTypeString(), "application/problem+json");
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");

        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        api_v1::SynthesisController synthesis(lifetime, testCatalog());
        synthesis.envTag(jsonRequest(R"({"context":{"arch":"future","singers":[{"id":"unknown"}]}})"), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "urn:dssp:error:resource-not-found");
        EXPECT_FALSE(response->getJsonObject()->isMember("errors"));

        startCoroutine(synthesis.pronunciation(jsonRequest(R"({"context":{"arch":"future","singer":{"id":"unknown"}},"input":{"notes":[]}})"), [&](const auto &r) { response = r; }));
        EXPECT_EQ(response->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "urn:dssp:error:resource-not-found");
        EXPECT_NE((*response->getJsonObject())["detail"].asString().find("future"), std::string::npos);
    }

    TEST(Controller, LocalizesProblemDetailsUsingTheRequestLanguage) {
        const auto errorRoot = std::filesystem::path(DSSP_TEST_RESOURCE_DIR) / "localization" / "errors";
        const localization::Catalog::Source sources[]{
            {"http", errorRoot / "http"},
            {"api_v1", errorRoot / "api_v1"},
        };
        const auto translations = localization::Catalog::load(sources, "en_US");
        ASSERT_TRUE(translations);
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>(*translations);
        api_v1::CatalogController catalog(testCatalog(), lifetime);
        api_v1::SynthesisController synthesis(lifetime, testCatalog());
        drogon::HttpResponsePtr response;
        const auto receive = [&](const auto &r) { response = r; };

        auto query = queryRequest({{"id", "future"}});
        query->addHeader("accept-language", "en-US;q=0.3,zh-CN;q=0.9");
        catalog.architecture(query, receive);
        ASSERT_NE(response, nullptr);
        ASSERT_EQ(response->statusCode(), drogon::k404NotFound);
        ASSERT_NE(response->getJsonObject(), nullptr);
        EXPECT_EQ(response->getHeader("vary"), "Accept-Language");
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");
        EXPECT_EQ((*response->getJsonObject())["title"].asString(), "找不到资源");
        EXPECT_EQ((*response->getJsonObject())["detail"].asString(), "不支持架构“future”");

        auto malformed = jsonRequest("{}");
        malformed->addHeader("accept-language", "zh-CN");
        synthesis.envTag(malformed, receive);
        ASSERT_EQ(response->statusCode(), drogon::k400BadRequest);
        ASSERT_NE(response->getJsonObject(), nullptr);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "about:blank");
        EXPECT_EQ((*response->getJsonObject())["title"].asString(), "请求无效");
        const auto &issue = (*response->getJsonObject())["errors"][0];
        EXPECT_EQ(issue["pointer"].asString(), "/context");
        EXPECT_EQ(issue["errorType"].asString(), "required");
        EXPECT_EQ(issue["detail"].asString(), "缺少必填字段");

        auto unmatched = queryRequest({{"id", "future"}});
        unmatched->addHeader("accept-language", "ja-JP");
        catalog.architecture(unmatched, receive);
        ASSERT_EQ(response->statusCode(), drogon::k404NotFound);
        ASSERT_NE(response->getJsonObject(), nullptr);
        EXPECT_EQ((*response->getJsonObject())["detail"].asString(), "Unsupported architecture: future");
    }

    TEST(Controller, EachControllerUsesItsInjectedSetAndPreservesItsOrder) {
        api_v1::CatalogController first(testCatalog({std::make_shared<TestArchitecture>("alpha"), std::make_shared<TestArchitecture>("beta")}));
        api_v1::CatalogController second(testCatalog({std::make_shared<TestArchitecture>("gamma")}));
        const auto request = drogon::HttpRequest::newHttpRequest();
        drogon::HttpResponsePtr response;
        first.architectures(request, [&](const auto &value) { response = value; });
        ASSERT_NE(response, nullptr);
        const auto body = response->getJsonObject();
        ASSERT_NE(body, nullptr);
        ASSERT_EQ((*body)["items"].size(), 2U);
        EXPECT_EQ((*body)["items"][0]["id"].asString(), "alpha");
        EXPECT_EQ((*body)["items"][1]["id"].asString(), "beta");
        second.architecture(queryRequest({{"id", "alpha"}}), [&](const auto &value) { response = value; });
        EXPECT_EQ(response->statusCode(), drogon::k404NotFound);
        second.architecture(queryRequest({{"id", "gamma"}}), [&](const auto &value) { response = value; });
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_EQ((*response->getJsonObject())["id"].asString(), "gamma");
    }

    TEST(Controller, DeferredSynthesisRetainsTheSelectedInstanceAfterControllerDestruction) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        arch::Completion<arch::PronunciationOutput> pending;
        std::weak_ptr<const arch::Architecture> observed;
        drogon::HttpResponsePtr response;
        {
            auto implementation = std::make_shared<TestArchitecture>("injected");
            observed = implementation;
            implementation->onPronunciation = [&](arch::PronunciationInput input, std::stop_token stop, arch::Completion<arch::PronunciationOutput> completion) {
                EXPECT_EQ(input.context.singer.id, "singer-A");
                EXPECT_FALSE(stop.stop_requested());
                pending = std::move(completion);
            };
            api_v1::SynthesisController controller(lifetime, testCatalog({implementation}));
            startCoroutine(controller.pronunciation(jsonRequest(R"({"context":{"arch":"injected","singer":{"id":"singer-A"}},"input":{"notes":[]}})"), [&](const auto &value) { response = value; }));
        }

        ASSERT_TRUE(pending);
        EXPECT_EQ(response, nullptr);
        EXPECT_FALSE(observed.expired());
        std::jthread worker([pending] { pending(arch::PronunciationOutput{}); });
        worker.join();
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        pending = {};
        EXPECT_TRUE(observed.expired());
    }

    TEST(Controller, CancellableSynthesisDoesNotStartAfterShutdown) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        api_v1::SynthesisController controller(lifetime, testCatalog());
        lifetime->cancelAll();
        for (const auto handler : {&api_v1::SynthesisController::pronunciation, &api_v1::SynthesisController::phoneme, &api_v1::SynthesisController::duration, &api_v1::SynthesisController::parameter, &api_v1::SynthesisController::audio}) {
            bool replied = false;
            startCoroutine((controller.*handler)(jsonRequest("{}"), [&](const auto &) { replied = true; }));
            EXPECT_FALSE(replied);
        }
    }

    TEST(Controller, CatalogCollectionsAndMediaUseInjectedResults) {
        api_v1::CatalogController controller(testCatalog());
        drogon::HttpResponsePtr response;

        controller.singers(queryRequest({{"arch", "diffsinger"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["items"].isArray());
        EXPECT_TRUE((*response->getJsonObject())["items"].empty());

        controller.singers(queryRequest({{"arch", "diffsinger"}, {"group", "unknown"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["items"].isArray());
        EXPECT_TRUE((*response->getJsonObject())["items"].empty());

        controller.groups(queryRequest({{"arch", "diffsinger"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["items"].isArray());
        EXPECT_TRUE((*response->getJsonObject())["items"].empty());

        controller.demoAudio(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["items"].isArray());
        EXPECT_TRUE((*response->getJsonObject())["items"].empty());

        controller.background(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}}), [&](const auto &r) { response = r; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["backgroundUrl"].isNull());
    }

    TEST(Controller, InvalidPayloadsAndFieldsReturn400AndUnsupportedPayloadsReturn415) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        api_v1::SynthesisController controller(lifetime, testCatalog());
        auto status = [&](const drogon::HttpRequestPtr &request) {
            drogon::HttpResponsePtr response;
            startCoroutine(controller.audio(request, [&](const auto &r) { response = r; }));
            return response->statusCode();
        };

        EXPECT_EQ(status(jsonRequest("{")), drogon::k400BadRequest);
        EXPECT_EQ(status(jsonRequest("")), drogon::k400BadRequest);
        EXPECT_EQ(status(jsonRequest("{}")), drogon::k400BadRequest);
        EXPECT_EQ(status(jsonRequest("null")), drogon::k400BadRequest);
        EXPECT_EQ(status(jsonRequest("{/*comment*/}")), drogon::k400BadRequest);
        EXPECT_EQ(status(jsonRequest(std::string(140, '[') + "0" + std::string(140, ']'))), drogon::k400BadRequest);
        auto unsupported = jsonRequest("{}");
        unsupported->addHeader("content-type", "text/plain");
        EXPECT_EQ(status(unsupported), drogon::k415UnsupportedMediaType);
        unsupported = jsonRequest("{}");
        unsupported->addHeader("content-encoding", "gzip");
        EXPECT_EQ(status(unsupported), drogon::k415UnsupportedMediaType);
        auto parameters = jsonRequest("{}");
        parameters->addHeader("content-type", "Application/JSON; charset=\"utf-8\"");
        EXPECT_EQ(status(parameters), drogon::k400BadRequest);
        parameters->addHeader("content-type", "application/json; charset=\"unterminated");
        EXPECT_EQ(status(parameters), drogon::k415UnsupportedMediaType);
    }

    TEST(Controller, ExtractionDistinguishesRequestValidationFromBusinessRejections) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        const auto environment = inference::Environment::create({});
        ASSERT_TRUE(environment);
        const auto service = extraction::Service::create(*environment);
        ASSERT_TRUE(service);
        api_v1::ExtractionController controller(lifetime, *service);
        drogon::HttpResponsePtr response;
        for (const auto body : {"{}", R"({"extractor":"unknown","input":{"audioUrl":7}})", R"({"extractor":"unknown","input":{"audioUrl":"relative.wav"}})"}) {
            startCoroutine(controller.note(jsonRequest(body), [&](const auto &r) { response = r; }));
            ASSERT_NE(response, nullptr);
            EXPECT_EQ(response->statusCode(), drogon::k400BadRequest);
            EXPECT_EQ((*response->getJsonObject())["status"].asInt(), 400);
            EXPECT_TRUE(response->getJsonObject()->isMember("errors"));
        }
        auto request = jsonRequest(R"({"extractor":"unknown","input":{"audioUrl":"https://example.com/a.flac"}})");
        startCoroutine(controller.note(request, [&](const auto &r) { response = r; }));
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k422UnprocessableEntity);
        EXPECT_EQ((*response->getJsonObject())["type"].asString(), "urn:dssp:error:resource-not-found");
        EXPECT_FALSE(response->getJsonObject()->isMember("errors"));
        startCoroutine(controller.tempo(request, [&](const auto &r) { response = r; }));
        EXPECT_EQ(response->statusCode(), drogon::k422UnprocessableEntity);
        startCoroutine(controller.separation(request, [&](const auto &r) { response = r; }));
        EXPECT_EQ(response->statusCode(), drogon::k422UnprocessableEntity);
        controller.extractors(request, [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        for (const auto key : {"note", "pitch", "tempo", "separation"}) EXPECT_TRUE((*response->getJsonObject())[key].empty());
        controller.noteExtractor(queryRequest({{"id", "unknown"}}), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k404NotFound);
        controller.noteExtractor(drogon::HttpRequest::newHttpRequest(), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k400BadRequest);
        (*service)->shutdown();
        (*environment)->shutdown();
    }

    TEST(Controller, ValidSynthesisRequestsReturnEmptyStageOutputs) {
        auto lifetime = std::make_shared<http::RequestLifetimeRegistry>();
        api_v1::SynthesisController controller(lifetime, testCatalog());
        const auto single = R"({"arch":"diffsinger","singer":{"id":"unknown"}})";
        const auto multi = R"({"arch":"diffsinger","singers":[{"id":"unknown"}]})";
        const auto notes = R"({"notes":[]})";
        const auto piece = R"({"pieceDuration":0,"notes":[],"mix":{"weights":[],"sampleRate":100},"parameters":{}})";
        auto call = [&](auto handler, const char *context, const char *input) {
            std::string body = std::string(R"({"context":)") + context;
            if (input) {
                body += std::string(R"(,"input":)") + input;
            }
            body += '}';
            drogon::HttpResponsePtr response;
            if constexpr (std::is_void_v<std::invoke_result_t<decltype(handler), const api_v1::SynthesisController &, drogon::HttpRequestPtr, http::Callback>>) {
                (controller.*handler)(jsonRequest(std::move(body)), [&](const auto &value) { response = value; });
            } else {
                startCoroutine((controller.*handler)(jsonRequest(std::move(body)), [&](const auto &value) { response = value; }));
            }
            EXPECT_NE(response, nullptr);
            return response;
        };

        const auto envTag = call(&api_v1::SynthesisController::envTag, multi, nullptr);
        ASSERT_NE(envTag, nullptr);
        EXPECT_EQ((*envTag->getJsonObject())["output"]["envTag"].asString(), "");
        for (const auto handler : {&api_v1::SynthesisController::pronunciation, &api_v1::SynthesisController::phoneme, &api_v1::SynthesisController::duration}) {
            const bool duration = handler == &api_v1::SynthesisController::duration;
            const auto response = call(handler, duration ? multi : single, duration ? piece : notes);
            ASSERT_NE(response, nullptr);
            EXPECT_EQ(response->statusCode(), drogon::k200OK);
            EXPECT_TRUE((*response->getJsonObject())["output"]["notes"].isArray());
            EXPECT_TRUE((*response->getJsonObject())["output"]["notes"].empty());
        }

        const auto parameters = call(&api_v1::SynthesisController::parameter, multi, piece);
        ASSERT_NE(parameters, nullptr);
        EXPECT_EQ(parameters->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*parameters->getJsonObject())["output"]["parameters"].isObject());
        const auto audio = call(&api_v1::SynthesisController::audio, multi, piece);
        ASSERT_NE(audio, nullptr);
        EXPECT_EQ(audio->statusCode(), drogon::k200OK);
        EXPECT_EQ((*audio->getJsonObject())["output"]["audioUrl"].asString(), "");
    }

    TEST(Controller, MediaQueryChecksSyntaxWithoutPerformingNegotiation) {
        api_v1::CatalogController controller(testCatalog());
        drogon::HttpResponsePtr response;
        controller.avatar(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}, {"acceptableFormats", "image/*"}, {"acceptableFormats", "image/png; level=1"}, {"acceptableSchemes", "*"}}), [&](const auto &r) { response = r; });
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_TRUE((*response->getJsonObject())["avatarUrl"].isNull());

        for (const auto invalid : {"not-a-media-type", "*/png", "image/png; level"}) {
            controller.avatar(queryRequest({{"arch", "diffsinger"}, {"id", "unknown"}, {"acceptableFormats", invalid}}), [&](const auto &r) { response = r; });
            EXPECT_EQ(response->statusCode(), drogon::k400BadRequest);
            const auto body = response->getJsonObject();
            ASSERT_NE(body, nullptr);
            EXPECT_EQ((*body)["errors"][0]["pointer"].asString(), "/acceptableFormats/0");
            EXPECT_EQ((*body)["errors"][0]["errorType"].asString(), "format");
        }
    }

}
