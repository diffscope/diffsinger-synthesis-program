#include "Negotiation.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <utility>

namespace dssp::media {
    namespace {
        bool isAsciiAlpha(unsigned char c) noexcept {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        }

        bool isAsciiDigit(unsigned char c) noexcept {
            return c >= '0' && c <= '9';
        }

        bool isAsciiAlnum(unsigned char c) noexcept {
            return isAsciiAlpha(c) || isAsciiDigit(c);
        }

        bool isRestrictedNameChar(unsigned char c) noexcept {
            return isAsciiAlnum(c) || c == '!' || c == '#' || c == '$' || c == '&' || c == '^' || c == '_' || c == '.' || c == '+' || c == '-';
        }

        bool isTokenChar(unsigned char c) noexcept {
            return isAsciiAlnum(c) || c == '!' || c == '#' || c == '$' || c == '%' || c == '&' || c == '\'' || c == '*' || c == '+' || c == '-' || c == '.' || c == '^' || c == '_' || c == '`' || c == '|' || c == '~';
        }

        bool isOws(unsigned char c) noexcept {
            return c == ' ' || c == '\t';
        }

        unsigned char asciiLower(unsigned char c) noexcept {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
        }

        std::string toLowerAscii(std::string_view text) {
            std::string result(text);
            for (auto &c : result) {
                c = static_cast<char>(asciiLower(static_cast<unsigned char>(c)));
            }
            return result;
        }

        bool equalsInsensitive(std::string_view lhs, std::string_view rhs) noexcept {
            if (lhs.size() != rhs.size()) {
                return false;
            }
            for (std::size_t i = 0; i < lhs.size(); ++i) {
                if (asciiLower(static_cast<unsigned char>(lhs[i])) != asciiLower(static_cast<unsigned char>(rhs[i]))) {
                    return false;
                }
            }
            return true;
        }

        bool isValidRestrictedName(std::string_view name) noexcept {
            if (name.empty() || name.size() > 127 || !isAsciiAlnum(static_cast<unsigned char>(name.front()))) {
                return false;
            }
            for (std::size_t i = 1; i < name.size(); ++i) {
                if (!isRestrictedNameChar(static_cast<unsigned char>(name[i]))) {
                    return false;
                }
            }
            return true;
        }

        struct ParsedMediaType {
            std::string type;
            std::string subtype;
            std::map<std::string, std::string> parameters;
        };

        std::optional<ParsedMediaType> parseMediaType(std::string_view text) {
            if (text.empty()) {
                return std::nullopt;
            }

            const auto slash = text.find('/');
            if (slash == std::string_view::npos || slash == 0) {
                return std::nullopt;
            }

            const auto rawType = text.substr(0, slash);
            const auto firstSemi = text.find(';', slash + 1);
            const auto subtypeEnd = firstSemi == std::string_view::npos ? text.size() : firstSemi;
            auto rawSubtype = text.substr(slash + 1, subtypeEnd - (slash + 1));

            // Allow OWS before the first semicolon, but forbid trailing whitespace without parameters.
            if (firstSemi != std::string_view::npos) {
                while (!rawSubtype.empty() && isOws(static_cast<unsigned char>(rawSubtype.back()))) {
                    rawSubtype.remove_suffix(1);
                }
            }

            const bool typeWildcard = rawType == "*";
            const bool subtypeWildcard = rawSubtype == "*";
            if (!typeWildcard && !isValidRestrictedName(rawType)) {
                return std::nullopt;
            }
            if (!subtypeWildcard && !isValidRestrictedName(rawSubtype)) {
                return std::nullopt;
            }
            if (typeWildcard && !subtypeWildcard) {
                return std::nullopt;
            }

            ParsedMediaType parsed;
            parsed.type = toLowerAscii(rawType);
            parsed.subtype = toLowerAscii(rawSubtype);

            std::size_t pos = firstSemi;
            while (pos != std::string_view::npos && pos < text.size()) {
                if (text[pos] != ';') {
                    return std::nullopt;
                }
                ++pos;
                while (pos < text.size() && isOws(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
                const auto nameStart = pos;
                while (pos < text.size() && isTokenChar(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
                if (pos == nameStart || pos >= text.size() || text[pos] != '=') {
                    return std::nullopt;
                }
                auto name = toLowerAscii(text.substr(nameStart, pos - nameStart));
                ++pos;
                if (pos >= text.size()) {
                    return std::nullopt;
                }

                std::string value;
                if (text[pos] == '"') {
                    ++pos;
                    bool closed = false;
                    while (pos < text.size()) {
                        const auto c = static_cast<unsigned char>(text[pos]);
                        if (c == '"') {
                            ++pos;
                            closed = true;
                            break;
                        }
                        if (c == '\\') {
                            ++pos;
                            if (pos >= text.size()) {
                                return std::nullopt;
                            }
                            const auto escaped = static_cast<unsigned char>(text[pos]);
                            if (!(escaped == '\t' || (escaped >= 0x20 && escaped <= 0x7E) || escaped >= 0x80)) {
                                return std::nullopt;
                            }
                            value.push_back(static_cast<char>(escaped));
                            ++pos;
                            continue;
                        }
                        if (!(c == '\t' || (c >= 0x20 && c <= 0x7E) || c >= 0x80)) {
                            return std::nullopt;
                        }
                        value.push_back(static_cast<char>(c));
                        ++pos;
                    }
                    if (!closed) {
                        return std::nullopt;
                    }
                } else {
                    const auto valueStart = pos;
                    while (pos < text.size() && isTokenChar(static_cast<unsigned char>(text[pos]))) {
                        ++pos;
                    }
                    if (pos == valueStart) {
                        return std::nullopt;
                    }
                    value.assign(text.substr(valueStart, pos - valueStart));
                }

                parsed.parameters.insert_or_assign(std::move(name), std::move(value));

                const auto afterValue = pos;
                while (pos < text.size() && isOws(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
                if (pos == text.size()) {
                    if (pos != afterValue) {
                        // Reject trailing whitespace at the end of the media type string.
                        return std::nullopt;
                    }
                    break;
                }
                if (text[pos] != ';') {
                    return std::nullopt;
                }
            }

            return parsed;
        }
    }

    bool isValidMediaTypePattern(std::string_view text) noexcept {
        try {
            return parseMediaType(text).has_value();
        } catch (...) {
            return false;
        }
    }

    bool isValidSchemePattern(std::string_view text) noexcept {
        if (text == "*") {
            return true;
        }
        if (text.empty() || !isAsciiAlpha(static_cast<unsigned char>(text.front()))) {
            return false;
        }
        for (std::size_t i = 1; i < text.size(); ++i) {
            const auto c = static_cast<unsigned char>(text[i]);
            if (!isAsciiAlnum(c) && c != '+' && c != '-' && c != '.') {
                return false;
            }
        }
        return true;
    }

    bool mediaTypePatternMatches(std::string_view pattern, std::string_view offered) {
        const auto parsedPattern = parseMediaType(pattern);
        const auto parsedOffered = parseMediaType(offered);
        if (!parsedPattern || !parsedOffered) {
            return false;
        }
        if (parsedPattern->type != "*" && parsedPattern->type != parsedOffered->type) {
            return false;
        }
        const auto subtypeMatches = [&](std::string_view pType, std::string_view pSub, std::string_view oType, std::string_view oSub) {
            if (pSub == "*" || pSub == oSub) {
                return true;
            }
            return pType == "audio" && oType == "audio" && ((pSub == "wav" && oSub == "x-wav") || (pSub == "x-wav" && oSub == "wav"));
        };
        if (!subtypeMatches(parsedPattern->type, parsedPattern->subtype, parsedOffered->type, parsedOffered->subtype)) {
            return false;
        }
        for (const auto &[key, value] : parsedPattern->parameters) {
            const auto found = parsedOffered->parameters.find(key);
            if (found == parsedOffered->parameters.end() || !equalsInsensitive(found->second, value)) {
                return false;
            }
        }
        return true;
    }

    bool acceptsMediaType(std::span<const std::string> patterns, std::string_view offered) {
        if (patterns.empty()) {
            return true;
        }
        return std::ranges::any_of(patterns, [&](const std::string &pattern) {
            return mediaTypePatternMatches(pattern, offered);
        });
    }

    bool acceptsScheme(std::span<const std::string> schemes, std::string_view offered) noexcept {
        if (schemes.empty()) {
            return true;
        }
        return std::ranges::any_of(schemes, [&](const std::string &scheme) {
            return scheme == "*" || equalsInsensitive(scheme, offered);
        });
    }

    bool acceptsSampleRate(std::span<const std::uint32_t> rates, std::uint32_t offered) noexcept {
        if (rates.empty()) {
            return true;
        }
        return offered != 0 && std::ranges::find(rates, offered) != rates.end();
    }

    bool acceptsChannelCount(std::span<const std::uint32_t> counts, std::uint32_t offered) noexcept {
        if (counts.empty()) {
            return true;
        }
        return offered != 0 && std::ranges::find(counts, offered) != counts.end();
    }

    std::string formatMediaType(std::string_view mime, std::string_view codec) {
        if (codec.empty()) {
            return std::string(mime);
        }
        return std::string(mime) + "; codecs=" + std::string(codec);
    }

}
