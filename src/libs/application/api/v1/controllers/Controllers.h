#ifndef DSSP_API_V1_CONTROLLERS_CONTROLLERS_H
#define DSSP_API_V1_CONTROLLERS_CONTROLLERS_H

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

#include <dssparch/ArchitectureCatalog.h>
#include <dsspextraction/Service.h>
#include <dssphttp/RequestLifetime.h>
#include <dssphttp/Response.h>

namespace dssp::api_v1 {

    class ControllerSupport {
    public:
        explicit ControllerSupport(std::shared_ptr<http::RequestLifetimeRegistry> lifetime, std::chrono::seconds heartbeatInterval = std::chrono::seconds(10)) : m_lifetime(std::move(lifetime)), m_heartbeatInterval(heartbeatInterval) {}

    protected:
        std::shared_ptr<http::RequestLifetimeRegistry> m_lifetime;
        std::chrono::seconds m_heartbeatInterval;
    };

    class ApplicationController final : public drogon::HttpController<ApplicationController, false>, public ControllerSupport {
    public:
        explicit ApplicationController(std::shared_ptr<http::RequestLifetimeRegistry> lifetime = std::make_shared<http::RequestLifetimeRegistry>(), std::optional<std::uint64_t> maxPayloadBytes = std::nullopt) : ControllerSupport(std::move(lifetime)), m_maxPayloadBytes(maxPayloadBytes) {}

        METHOD_LIST_BEGIN
            ADD_METHOD_TO(ApplicationController::info, "/v1/info", drogon::Get);
        METHOD_LIST_END
        void info(const drogon::HttpRequestPtr &, http::Callback &&) const;

    private:
        std::optional<std::uint64_t> m_maxPayloadBytes;
    };

    class CatalogController final : public drogon::HttpController<CatalogController, false>, public ControllerSupport {
    public:
        explicit CatalogController(std::shared_ptr<const arch::ArchitectureCatalog> architectures, std::shared_ptr<http::RequestLifetimeRegistry> lifetime = std::make_shared<http::RequestLifetimeRegistry>()) : ControllerSupport(std::move(lifetime)), m_architectures(std::move(architectures)) {}

        METHOD_LIST_BEGIN
            ADD_METHOD_TO(CatalogController::architectures, "/v1/architectures", drogon::Get);
            ADD_METHOD_TO(CatalogController::architecture, "/v1/architecture", drogon::Get);
            ADD_METHOD_TO(CatalogController::groups, "/v1/groups", drogon::Get);
            ADD_METHOD_TO(CatalogController::group, "/v1/group", drogon::Get);
            ADD_METHOD_TO(CatalogController::singers, "/v1/singers", drogon::Get);
            ADD_METHOD_TO(CatalogController::singer, "/v1/singer", drogon::Get);
            ADD_METHOD_TO(CatalogController::avatar, "/v1/singer/avatar", drogon::Get);
            ADD_METHOD_TO(CatalogController::background, "/v1/singer/background", drogon::Get);
            ADD_METHOD_TO(CatalogController::demoAudio, "/v1/singer/demo-audio", drogon::Get);
        METHOD_LIST_END
        void architectures(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void architecture(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void groups(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void group(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void singers(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void singer(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void avatar(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void background(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void demoAudio(const drogon::HttpRequestPtr &, http::Callback &&) const;

    private:
        const std::shared_ptr<const arch::ArchitectureCatalog> m_architectures;
    };

    class SynthesisController final : public drogon::HttpController<SynthesisController, false>, public ControllerSupport {
    public:
        SynthesisController(std::shared_ptr<http::RequestLifetimeRegistry> lifetime, std::shared_ptr<const arch::ArchitectureCatalog> architectures, std::chrono::seconds heartbeatInterval = std::chrono::seconds(10)) : ControllerSupport(std::move(lifetime), heartbeatInterval), m_architectures(std::move(architectures)) {}

        METHOD_LIST_BEGIN
            ADD_METHOD_TO(SynthesisController::envTag, "/v1/synth/env-tag", drogon::Post);
            ADD_METHOD_TO(SynthesisController::pronunciation, "/v1/synth/pronunciation", drogon::Post);
            ADD_METHOD_TO(SynthesisController::phoneme, "/v1/synth/phoneme", drogon::Post);
            ADD_METHOD_TO(SynthesisController::duration, "/v1/synth/duration", drogon::Post);
            ADD_METHOD_TO(SynthesisController::parameter, "/v1/synth/parameter", drogon::Post);
            ADD_METHOD_TO(SynthesisController::audio, "/v1/synth/audio", drogon::Post);
        METHOD_LIST_END
        void envTag(const drogon::HttpRequestPtr &, http::Callback &&) const;
        drogon::Task<> pronunciation(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> phoneme(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> duration(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> parameter(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> audio(drogon::HttpRequestPtr, http::Callback) const;

    private:
        const std::shared_ptr<const arch::ArchitectureCatalog> m_architectures;
    };

    class ExtractionController final : public drogon::HttpController<ExtractionController, false>, public ControllerSupport {
    public:
        ExtractionController(std::shared_ptr<http::RequestLifetimeRegistry> lifetime, std::shared_ptr<extraction::Service> service, std::chrono::seconds heartbeatInterval = std::chrono::seconds(10)) : ControllerSupport(std::move(lifetime), heartbeatInterval), m_service(std::move(service)) {}

        METHOD_LIST_BEGIN
            ADD_METHOD_TO(ExtractionController::extractors, "/v1/extractors", drogon::Get);
            ADD_METHOD_TO(ExtractionController::noteExtractor, "/v1/extractor/note", drogon::Get);
            ADD_METHOD_TO(ExtractionController::tempoExtractor, "/v1/extractor/tempo", drogon::Get);
            ADD_METHOD_TO(ExtractionController::pitchExtractor, "/v1/extractor/pitch", drogon::Get);
            ADD_METHOD_TO(ExtractionController::separationExtractor, "/v1/extractor/separation", drogon::Get);
            ADD_METHOD_TO(ExtractionController::note, "/v1/extract/note", drogon::Post);
            ADD_METHOD_TO(ExtractionController::tempo, "/v1/extract/tempo", drogon::Post);
            ADD_METHOD_TO(ExtractionController::pitch, "/v1/extract/pitch", drogon::Post);
            ADD_METHOD_TO(ExtractionController::separation, "/v1/extract/separation", drogon::Post);
        METHOD_LIST_END
        void extractors(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void noteExtractor(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void tempoExtractor(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void pitchExtractor(const drogon::HttpRequestPtr &, http::Callback &&) const;
        void separationExtractor(const drogon::HttpRequestPtr &, http::Callback &&) const;
        drogon::Task<> note(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> tempo(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> pitch(drogon::HttpRequestPtr, http::Callback) const;
        drogon::Task<> separation(drogon::HttpRequestPtr, http::Callback) const;

    private:
        const std::shared_ptr<extraction::Service> m_service;
    };

    void registerControllers(drogon::HttpAppFramework &app, const std::shared_ptr<http::RequestLifetimeRegistry> &lifetime, const std::shared_ptr<const arch::ArchitectureCatalog> &architectures, const std::shared_ptr<extraction::Service> &extraction, std::chrono::seconds heartbeatInterval = std::chrono::seconds(10), std::optional<std::uint64_t> maxPayloadBytes = std::nullopt);

}

#endif // DSSP_API_V1_CONTROLLERS_CONTROLLERS_H
