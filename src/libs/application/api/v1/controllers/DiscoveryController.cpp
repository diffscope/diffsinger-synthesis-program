#include "DiscoveryController.h"

#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace dssp::api_v1 {
    namespace {
        constexpr unsigned char openApiSpec[] = {
#include "OpenApiSpecData.inc"
        };

        constexpr unsigned char implementationDoc[] = {
#include "ImplementationDocData.inc"
        };

        constexpr unsigned char protocolDoc[] = {
#include "ProtocolDocData.inc"
        };

        constexpr unsigned char diffSingerDoc[] = {
#include "DiffSingerDocData.inc"
        };

        void sendEmbeddedDocument(std::span<const unsigned char> data, std::string_view contentType, http::Callback &&callback) {
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setContentTypeString(std::string(contentType));
            response->setBody(std::string(reinterpret_cast<const char *>(data.data()), data.size()));
            callback(response);
        }
    }

    void DiscoveryController::catalog(const drogon::HttpRequestPtr &request, http::Callback &&callback) const {
        // Root-relative references preserve the external origin behind TLS termination.
        Json::Value catalog;
        Json::Value index;
        index["anchor"] = "/.well-known/api-catalog";
        Json::Value api;
        api["href"] = "/v1";
        index["item"].append(std::move(api));
        catalog["linkset"].append(std::move(index));

        Json::Value service;
        service["anchor"] = "/v1";
        Json::Value description;
        description["href"] = "/v1/x-docs/api/openapi.json";
        description["type"] = "application/json";
        service["service-desc"].append(std::move(description));

        Json::Value documentation;
        documentation["href"] = "/v1/x-docs/implementation.md";
        documentation["type"] = "text/markdown";
        service["service-doc"].append(std::move(documentation));

        catalog["linkset"].append(std::move(service));

        auto response = http::jsonResponse(catalog, m_lifetime->responseContext(*request));
        if (response->statusCode() == drogon::k200OK) {
            response->setContentTypeString("application/linkset+json; profile=\"https://www.rfc-editor.org/info/rfc9727\"");
        }
        response->addHeader("link", "</.well-known/api-catalog>; rel=\"api-catalog\"; type=\"application/linkset+json\"");
        callback(response);
    }

    void DiscoveryController::openApiSpecification(const drogon::HttpRequestPtr &, http::Callback &&callback) const {
        sendEmbeddedDocument(openApiSpec, "application/json", std::move(callback));
    }

    void DiscoveryController::implementationDocument(const drogon::HttpRequestPtr &, http::Callback &&callback) const {
        sendEmbeddedDocument(implementationDoc, "text/markdown; charset=utf-8", std::move(callback));
    }

    void DiscoveryController::protocolDocument(const drogon::HttpRequestPtr &, http::Callback &&callback) const {
        sendEmbeddedDocument(protocolDoc, "text/markdown; charset=utf-8", std::move(callback));
    }

    void DiscoveryController::diffSingerDocument(const drogon::HttpRequestPtr &, http::Callback &&callback) const {
        sendEmbeddedDocument(diffSingerDoc, "text/markdown; charset=utf-8", std::move(callback));
    }
}
