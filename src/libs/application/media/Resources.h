#ifndef DSSP_MEDIA_RESOURCES_H
#define DSSP_MEDIA_RESOURCES_H

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>
#include <string>

#include <dsspmedia/MediaError.h>

namespace dssp::media {
    enum class Kind { Image, Audio };

    struct Resource {
        std::string mime;
        std::string dataUrl;
        std::string codec;
        std::uint32_t sampleRate = 0;
        std::uint32_t channelCount = 0;
    };

    class Resources final {
    public:
        static std::expected<std::shared_ptr<Resources>, MediaError> create(const std::filesystem::path &dictionary);
        ~Resources();
        Resources(const Resources &) = delete;
        Resources &operator=(const Resources &) = delete;

        std::expected<std::string, MediaError> mime(std::span<const char>, Kind) const;
        std::expected<Resource, MediaError> read(const std::filesystem::path &, Kind) const;

    private:
        class Impl;
        explicit Resources(std::unique_ptr<Impl>);
        std::unique_ptr<Impl> m_impl;
    };
}

#endif // DSSP_MEDIA_RESOURCES_H
