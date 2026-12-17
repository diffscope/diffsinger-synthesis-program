#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include <dsspapiv1/DiscoveryController.h>

namespace dssp::tests {
    namespace {
        std::string readDocFile(const std::filesystem::path &relativePath) {
            std::ifstream source(std::filesystem::path(u8"" DSSP_TEST_DOCS_V1_DIR) / relativePath, std::ios::binary);
            EXPECT_TRUE(source) << relativePath.generic_string();
            return {std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
        }

        drogon::HttpResponsePtr expectEmbeddedDocument(
            void (api_v1::DiscoveryController::*handler)(const drogon::HttpRequestPtr &, http::Callback &&) const,
            const std::filesystem::path &relativePath,
            std::string_view expectedContentType) {
            const auto expected = readDocFile(relativePath);
            EXPECT_FALSE(expected.empty()) << relativePath.generic_string();

            api_v1::DiscoveryController controller;
            drogon::HttpResponsePtr response;
            (controller.*handler)(drogon::HttpRequest::newHttpRequest(), [&](const auto &value) { response = value; });
            EXPECT_NE(response, nullptr);
            if (!response) {
                return {};
            }
            EXPECT_EQ(response->statusCode(), drogon::k200OK);
            EXPECT_EQ(response->contentTypeString(), expectedContentType);
            EXPECT_EQ(response->body(), expected);
            return response;
        }
    }

    TEST(Discovery, CatalogLinksTheApiToItsSpecificationAndDocumentation) {
        api_v1::DiscoveryController controller;
        drogon::HttpResponsePtr response;
        controller.catalog(drogon::HttpRequest::newHttpRequest(), [&](const auto &value) { response = value; });
        ASSERT_NE(response, nullptr);
        EXPECT_EQ(response->statusCode(), drogon::k200OK);
        EXPECT_EQ(response->contentTypeString(), "application/linkset+json; profile=\"https://www.rfc-editor.org/info/rfc9727\"");
        EXPECT_EQ(response->getHeader("link"), "</.well-known/api-catalog>; rel=\"api-catalog\"; type=\"application/linkset+json\"");
        const auto body = response->getJsonObject();
        ASSERT_NE(body, nullptr);
        EXPECT_EQ(body->size(), 1U);
        const auto &links = (*body)["linkset"];
        ASSERT_TRUE(links.isArray());
        ASSERT_EQ(links.size(), 2U);
        EXPECT_EQ(links[0]["anchor"].asString(), "/.well-known/api-catalog");
        ASSERT_TRUE(links[0]["item"].isArray());
        ASSERT_EQ(links[0]["item"].size(), 1U);
        EXPECT_EQ(links[0]["item"][0]["href"].asString(), "/v1");
        EXPECT_EQ(links[1]["anchor"], links[0]["item"][0]["href"]);

        ASSERT_TRUE(links[1]["service-desc"].isArray());
        ASSERT_EQ(links[1]["service-desc"].size(), 1U);
        EXPECT_EQ(links[1]["service-desc"][0]["href"].asString(), "/v1/x-docs/api/openapi.json");
        EXPECT_EQ(links[1]["service-desc"][0]["type"].asString(), "application/json");

        ASSERT_TRUE(links[1]["service-doc"].isArray());
        ASSERT_EQ(links[1]["service-doc"].size(), 1U);
        EXPECT_EQ(links[1]["service-doc"][0]["href"].asString(), "/v1/x-docs/implementation.md");
        EXPECT_EQ(links[1]["service-doc"][0]["type"].asString(), "text/markdown");
    }

    TEST(Discovery, EmbeddedDocumentsPreserveTheSourceBytes) {
        const auto openApiResponse = expectEmbeddedDocument(
            &api_v1::DiscoveryController::openApiSpecification,
            "api/openapi.json",
            "application/json");
        ASSERT_NE(openApiResponse, nullptr);
        const auto body = openApiResponse->getJsonObject();
        ASSERT_NE(body, nullptr);
        EXPECT_EQ((*body)["externalDocs"]["url"].asString(), "protocol.md");
        EXPECT_TRUE((*body)["paths"].isMember("/info"));
        EXPECT_FALSE((*body)["paths"].isMember("/.well-known/api-catalog"));
        EXPECT_FALSE((*body)["paths"].isMember("/openapi.json"));
        EXPECT_FALSE((*body)["paths"].isMember("/x-docs/api/openapi.json"));

        expectEmbeddedDocument(
            &api_v1::DiscoveryController::implementationDocument,
            "implementation.md",
            "text/markdown; charset=utf-8");
        expectEmbeddedDocument(
            &api_v1::DiscoveryController::protocolDocument,
            "api/protocol.md",
            "text/markdown; charset=utf-8");
        expectEmbeddedDocument(
            &api_v1::DiscoveryController::diffSingerDocument,
            "architectures/diffsinger.md",
            "text/markdown; charset=utf-8");
    }
}
