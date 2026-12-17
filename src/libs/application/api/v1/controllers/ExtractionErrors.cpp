#include "ExtractionErrors.h"

#include <string_view>
#include <utility>

#include <stdcorelib/support/logging.h>

namespace dssp::api_v1 {
    namespace {
        stdc::LogCategory log("dssp.api_v1.ExtractionErrors");

        std::pair<std::string_view, std::string_view> inputErrorTypes(extraction::InputErrorCategory category) noexcept {
            switch (category) {
                case extraction::InputErrorCategory::General: return {"about:blank", "invalid-input"};
                case extraction::InputErrorCategory::ResourceNotFound: return {"urn:dssp:error:resource-not-found", "resource-not-found"};
                case extraction::InputErrorCategory::UnsupportedCapability: return {"urn:dssp:error:unsupported-capability", "unsupported-capability"};
                case extraction::InputErrorCategory::UnsupportedInputMedia: return {"urn:dssp:error:unsupported-input-media", "unsupported-input-media"};
                case extraction::InputErrorCategory::UnsupportedOutputMedia: return {"urn:dssp:error:unsupported-output-media", "unsupported-output-media"};
                case extraction::InputErrorCategory::LimitExceeded: return {"urn:dssp:error:limit-exceeded", "limit-exceeded"};
            }
            return {"about:blank", "invalid-input"};
        }

        template <class Errors>
        drogon::HttpResponsePtr present(const Errors &errors, const http::ResponseContext &context) {
            return errors.visit(Overload{
                [&context](const extraction::ResourceNotFoundError &error) {
                    return http::problemResponse(404, "about:blank", "resource-not-found", context.locale.text("http.title_resource_not_found", "Resource not found"), error.message(), context);
                },
                [&context](const extraction::InvalidInputError &error) {
                    const auto [typeUri, logType] = inputErrorTypes(error.category());
                    auto response = http::problemResponse(422, typeUri, logType, context.locale.text("http.title_invalid_input", "Invalid input"), error.message(), context);
                    if (response->statusCode() == drogon::k422UnprocessableEntity) {
                        context.log.problem(logType, error.message());
                    }
                    return response;
                },
                [&context](const extraction::OperationError &error) {
                    log.stdcCritical("%1 Extraction failed: %2", context.log.description(), http::quoteLogValue(error.formatChain(), 8192));
                    return http::problemResponse(500, "about:blank", "extraction", context.locale.text("http.title_internal_server_error", "Internal server error"), error.message(), context);
                },
                [&context](const extraction::CancelledError &error) {
                    log.stdcCritical("%1 Extraction cancelled while the HTTP request was still active: %2", context.log.description(), http::quoteLogValue(error.formatChain(), 8192));
                    return http::problemResponse(500, "about:blank", "cancelled", context.locale.text("http.title_operation_cancelled", "Operation canceled"), error.message(), context);
                }});
        }
    }

    drogon::HttpResponsePtr extractionProblemResponse(const extraction::CatalogErrors &errors, const http::ResponseContext &context) { return present(errors, context); }

    drogon::HttpResponsePtr extractionProblemResponse(const extraction::ExtractionErrors &errors, const http::ResponseContext &context) { return present(errors, context); }
}
