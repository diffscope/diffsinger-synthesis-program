#ifndef DSSP_MEDIA_NEGOTIATION_H
#define DSSP_MEDIA_NEGOTIATION_H

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dssp::media {

    // Returns whether text is a valid RFC 9110 media type or media range with optional parameters.
    bool isValidMediaTypePattern(std::string_view text) noexcept;

    // Returns whether text is "*" or a valid RFC 3986 URI scheme.
    bool isValidSchemePattern(std::string_view text) noexcept;

    // Returns whether pattern matches the offered concrete media type and its parameters.
    bool mediaTypePatternMatches(std::string_view pattern, std::string_view offered);

    // Returns whether patterns is empty or contains a pattern matching offered.
    bool acceptsMediaType(std::span<const std::string> patterns, std::string_view offered);

    // Returns whether schemes is empty or contains "*" or a case-insensitive match for offered.
    bool acceptsScheme(std::span<const std::string> schemes, std::string_view offered) noexcept;

    // Returns whether rates is empty or contains a positive offered sample rate.
    bool acceptsSampleRate(std::span<const std::uint32_t> rates, std::uint32_t offered) noexcept;

    // Returns whether counts is empty or contains a positive offered channel count.
    bool acceptsChannelCount(std::span<const std::uint32_t> counts, std::uint32_t offered) noexcept;

    // Formats a MIME type with an optional codecs parameter.
    std::string formatMediaType(std::string_view mime, std::string_view codec = {});

}

#endif // DSSP_MEDIA_NEGOTIATION_H
