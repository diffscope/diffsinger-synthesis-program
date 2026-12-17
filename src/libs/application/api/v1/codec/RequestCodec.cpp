#include "RequestCodec.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <drogon/utils/Utilities.h>
#include <stdcorelib/str.h>

#include <dssphttp/Uri.h>
#include <dsspmedia/Negotiation.h>

namespace dssp::api_v1 {
    namespace {
        using http::DtoErrors;
        using http::FieldIssue;
        using http::ValidationError;

        std::string escapePointer(std::string_view name) {
            std::string result;
            for (auto c : name) {
                result += c == '~' ? "~0" : c == '/' ? "~1"
                                                     : std::string(1, c);
            }
            return result;
        }

        // Small typed reader, not a second JSON parser or architecture validator.
        // Type checks precede every JSONcpp accessor, which would otherwise throw.
        struct Node {
            const Json::Value *value;
            std::string path;
            std::vector<FieldIssue> &issues;
            std::optional<http::HttpBoundaryError> &boundaryError;
            const localization::Context &locale;
            void issue(std::string type, std::string reason) const { issues.push_back({path, std::move(type), std::move(reason)}); }

            bool object() const {
                if (!value) {
                    return false;
                }
                if (value->isObject()) {
                    return true;
                }
                issue("type", locale.text("api_v1.field_object_expected", "Expected an object"));
                return false;
            }

            Node field(std::string_view name, bool required = true) const {
                const auto childPath = path + "/" + escapePointer(name);
                if (!value || !value->isObject()) {
                    return {nullptr, childPath, issues, boundaryError, locale};
                }
                const std::string key(name);
                if (!value->isMember(key)) {
                    if (required) {
                        issues.push_back({childPath, "required", locale.text("api_v1.field_required", "Required field is missing")});
                    }
                    return {nullptr, childPath, issues, boundaryError, locale};
                }
                return {&(*value)[key], childPath, issues, boundaryError, locale};
            }

            Node element(Json::ArrayIndex i) const { return {&(*value)[i], path + "/" + std::to_string(i), issues, boundaryError, locale}; }

            std::string string() const {
                if (!value) {
                    return {};
                }
                if (!value->isString()) {
                    issue("type", locale.text("api_v1.field_string_expected", "Expected a string"));
                    return {};
                }
                return value->asString();
            }

            bool boolean() const {
                if (!value) {
                    return false;
                }
                if (!value->isBool()) {
                    issue("type", locale.text("api_v1.field_boolean_expected", "Expected a boolean"));
                    return false;
                }
                return value->asBool();
            }

            double number(std::optional<double> minimum = {}, bool exclusive = false, std::optional<double> maximum = {}) const {
                if (!value) {
                    return 0;
                }
                if (!value->isNumeric()) {
                    issue("type", locale.text("api_v1.field_number_expected", "Expected a number"));
                    return 0;
                }
                const auto result = value->asDouble();
                if (!std::isfinite(result)) {
                    issue("finite", locale.text("api_v1.field_finite_number_expected", "Expected a finite number"));
                } else if (minimum && (exclusive ? result <= *minimum : result < *minimum)) {
                    issue(exclusive ? "exclusiveMinimum" : "minimum", locale.text("api_v1.field_number_below_range", "Number is below the allowed range"));
                } else if (maximum && result > *maximum) {
                    issue("maximum", locale.text("api_v1.field_number_above_range", "Number exceeds the allowed range"));
                }
                return result;
            }

            std::uint64_t unsignedInteger(std::optional<std::uint64_t> maximum = {}) const {
                if (!value) {
                    return 0;
                }
                if (!value->isNumeric() || !std::isfinite(value->asDouble()) || std::trunc(value->asDouble()) != value->asDouble()) {
                    issue("type", locale.text("api_v1.field_integer_expected", "Expected an integer"));
                    return 0;
                }
                if (!value->isUInt64()) {
                    issue("minimum", locale.text("api_v1.field_unsigned_integer_expected", "Expected a nonnegative, representable integer"));
                    return 0;
                }
                const auto result = value->asUInt64();
                if (maximum && result > *maximum) {
                    issue("maximum", locale.text("api_v1.field_integer_above_range", "Integer exceeds the allowed range"));
                }
                return result;
            }

            std::uint32_t positiveUint32() const {
                if (!value) {
                    return 0;
                }
                if (value->isBool() || !value->isNumeric() || !std::isfinite(value->asDouble()) || std::trunc(value->asDouble()) != value->asDouble()) {
                    issue("type", locale.text("api_v1.field_integer_expected", "Expected an integer"));
                    return 0;
                }
                if (!value->isUInt64()) {
                    issue("exclusiveMinimum", locale.text("api_v1.field_positive_integer_expected", "Expected a positive integer"));
                    return 0;
                }
                const auto result = value->asUInt64();
                if (result == 0) {
                    issue("exclusiveMinimum", locale.text("api_v1.field_positive_integer_expected", "Expected a positive integer"));
                    return 0;
                }
                if (result > std::numeric_limits<std::uint32_t>::max()) {
                    issue("maximum", locale.text("api_v1.field_integer_above_range", "Integer exceeds the allowed range"));
                    return 0;
                }
                return static_cast<std::uint32_t>(result);
            }

            std::optional<std::int64_t> nullableInteger() const {
                if (!value || value->isNull()) {
                    return {};
                }
                if (!value->isInt64()) {
                    issue("type", locale.text("api_v1.field_nullable_integer_expected", "Expected an integer or null within int64 range"));
                    return {};
                }
                return value->asInt64();
            }

            bool array(std::size_t minimum = 0) const {
                if (!value) {
                    return false;
                }
                if (!value->isArray()) {
                    issue("type", locale.text("api_v1.field_array_expected", "Expected an array"));
                    return false;
                }
                if (value->size() < minimum) {
                    issue("minItems", locale.text("api_v1.field_array_too_short", "Array contains too few items"));
                }
                return true;
            }

            std::optional<Json::Value> optionalJson() const {
                if (!value) {
                    return std::nullopt;
                }
                return *value;
            }
        };

        template <class T, class Read>
        std::vector<T> array(const Node &node, Read read, std::size_t minimum = 0) {
            std::vector<T> result;
            if (node.array(minimum)) {
                result.reserve(node.value->size());
                for (Json::ArrayIndex i = 0; i < node.value->size(); ++i) {
                    result.push_back(read(node.element(i)));
                }
            }
            return result;
        }

        dto::Singer singer(const Node &n) {
            dto::Singer result;
            if (n.object()) {
                result.id = n.field("id").string();
                result.extra = n.field("extra", false).optionalJson();
            }
            return result;
        }

        dto::SingleSingerContext singleContext(const Node &n) {
            dto::SingleSingerContext result;
            if (n.object()) {
                result.arch = n.field("arch").string();
                result.archExtra = n.field("archExtra", false).optionalJson();
                result.singer = singer(n.field("singer"));
            }
            return result;
        }

        dto::MultiSingerContext multiContext(const Node &n) {
            dto::MultiSingerContext result;
            if (n.object()) {
                result.arch = n.field("arch").string();
                result.archExtra = n.field("archExtra", false).optionalJson();
                result.singers = array<dto::Singer>(n.field("singers"), singer, 1);
            }
            return result;
        }

        dto::NotePosition position(const Node &n) {
            dto::NotePosition result;
            if (n.object()) {
                result.gap = n.field("gap").number(0);
                result.duration = n.field("duration").number(0);
            }
            return result;
        }

        template <class Phone>
        Phone phone(const Node &n) {
            Phone result;
            if (n.object()) {
                result.token = n.field("token").string();
                result.onset = n.field("onset").boolean();
                result.language = n.field("language").string();
                if constexpr (std::same_as<Phone, dto::ParameterInputPhoneme>) {
                    result.start = n.field("start").number();
                }
            }
            return result;
        }

        template <class Phone>
        dto::Note<Phone> note(const Node &n) {
            dto::Note<Phone> result;
            if (n.object()) {
                result.position = position(n.field("position"));
                result.cent = static_cast<std::uint32_t>(n.field("cent").unsignedInteger(12800));
                result.pronunciation = n.field("pronunciation").string();
                result.language = n.field("language").string();
                result.phonemes = array<Phone>(n.field("phonemes"), phone<Phone>);
                const auto kind = n.field("kind");
                const auto text = kind.string();
                if (text == "slur") {
                    result.kind = dto::NoteKind::Slur;
                } else if (kind.value && kind.value->isString() && text != "normal") {
                    kind.issue("enum", kind.locale.text("api_v1.field_note_kind_expected", "Expected normal or slur"));
                }
            }
            return result;
        }

        dto::MixInput mixInput(const Node &n) {
            dto::MixInput result;
            if (n.object()) {
                result.weights = array<std::vector<double>>(n.field("weights"), [](const Node &row) { return array<double>(row, [](const Node &v) { return v.number(0, false, 1); }); });
                result.sampleRate = n.field("sampleRate").number(0, true);
            }
            return result;
        }

        template <class Phone, class Input>
        void piece(const Node &n, Input &result) {
            if (!n.object()) {
                return;
            }
            result.pieceDuration = n.field("pieceDuration").number(0);
            result.notes = array<dto::Note<Phone>>(n.field("notes"), note<Phone>);
            result.mix = mixInput(n.field("mix"));
        }

        dto::ParameterRetake retake(const Node &n) {
            dto::ParameterRetake result;
            if (n.object()) {
                result.position = n.field("position").unsignedInteger();
                result.length = n.field("length").unsignedInteger();
            }
            return result;
        }

        template <class Parameter>
        Parameter parameter(const Node &n) {
            Parameter result;
            if (n.object()) {
                result.sampleRate = n.field("sampleRate").number(0, true);
                const auto values = n.field("values", std::same_as<Parameter, dto::Parameter>);
                if constexpr (std::same_as<Parameter, dto::Parameter>) {
                    result.values = array<double>(values, [](const Node &v) { return v.number(0, false, 1); });
                    const auto r = n.field("retake", false);
                    if (r.value) {
                        result.retake = retake(r);
                    }
                } else if (values.value) {
                    result.values = array<double>(values, [](const Node &v) { return v.number(0, false, 1); });
                }
            }
            return result;
        }

        template <class Parameter>
        std::map<std::string, Parameter> parameters(const Node &n) {
            std::map<std::string, Parameter> result;
            if (n.object()) {
                for (const auto &key : n.value->getMemberNames()) {
                    result.emplace(key, parameter<Parameter>(n.field(key)));
                }
            }
            return result;
        }

        dto::AudioOutputPreferences audioOutputPreferences(const Node &n) {
            dto::AudioOutputPreferences result;
            if (!n.object()) {
                return result;
            }
            const auto formats = n.field("acceptableFormats", false);
            if (formats.value) {
                result.acceptableFormats = array<std::string>(formats, [](const Node &item) {
                    auto text = item.string();
                    if (item.value && item.value->isString() && !media::isValidMediaTypePattern(text)) {
                        item.issue("format", item.locale.text("api_v1.field_mime_type_expected", "Expected a valid MIME type or media range"));
                    }
                    return text;
                });
            }
            const auto schemes = n.field("acceptableSchemes", false);
            if (schemes.value) {
                result.acceptableSchemes = array<std::string>(schemes, [](const Node &item) {
                    auto text = item.string();
                    if (item.value && item.value->isString() && !media::isValidSchemePattern(text)) {
                        item.issue("format", item.locale.text("api_v1.field_scheme_expected", "Expected a valid URI scheme or *"));
                    }
                    return text;
                });
            }
            const auto sampleRates = n.field("acceptableSampleRates", false);
            if (sampleRates.value) {
                result.acceptableSampleRates = array<std::uint32_t>(sampleRates, [](const Node &item) { return item.positiveUint32(); });
            }
            const auto channelCounts = n.field("acceptableChannelCounts", false);
            if (channelCounts.value) {
                result.acceptableChannelCounts = array<std::uint32_t>(channelCounts, [](const Node &item) { return item.positiveUint32(); });
            }
            return result;
        }

        template <class Request>
        void outputAudio(const Node &n, Request &result) {
            const auto prefs = n.field("outputAudio", false);
            if (prefs.value) {
                result.outputAudio = audioOutputPreferences(prefs);
            }
        }

        void extractionRequest(const Node &n, dto::ExtractionRequest &result) {
            result.extractor = n.field("extractor").string();
            const auto input = n.field("input");
            if (input.object()) {
                const auto url = input.field("audioUrl");
                result.input.audioUrl = url.string();
                if (url.value && url.value->isString()) {
                    auto checked = http::validateUri(result.input.audioUrl, n.locale);
                    if (!checked) {
                        if (const auto *invalid = checked.error().get_if<http::UriSyntaxError>()) {
                            url.issue("format", invalid->message());
                        } else if (const auto *boundary = checked.error().get_if<http::HttpBoundaryError>()) {
                            url.boundaryError = *boundary;
                        }
                    }
                }
            }
        }

        template <class T, class Read>
        std::expected<T, DtoErrors> decode(const Json::Value &json, const localization::Context &locale, Read read) {
            std::vector<FieldIssue> issues;
            std::optional<http::HttpBoundaryError> boundaryError;
            Node root{&json, "", issues, boundaryError, locale};
            T result{};
            if (root.object()) {
                read(root, result);
            }

            if (boundaryError) {
                return fail<DtoErrors>(std::move(*boundaryError));
            }
            if (!issues.empty()) {
                return fail<DtoErrors>(ValidationError(std::move(issues)));
            }

            return result;
        }
    }

    template <>
    std::expected<dto::EnvTagRequest, DtoErrors> fromJson<dto::EnvTagRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::EnvTagRequest>(json, locale, [](const Node &n, auto &r) { r.context = multiContext(n.field("context")); });
    }

    template <>
    std::expected<dto::PronunciationRequest, DtoErrors> fromJson<dto::PronunciationRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::PronunciationRequest>(json, locale, [](const Node &n, auto &r) {
            r.context = singleContext(n.field("context"));
            const auto input = n.field("input");
            if (input.object()) {
                r.input.notes = array<dto::Lyric>(input.field("notes"), [](const Node &v) {
                    dto::Lyric result;
                    if (v.object()) {
                        result.lyric = v.field("lyric").string();
                        result.language = v.field("language").string();
                    }
                    return result;
                });
            }
        });
    }

    template <>
    std::expected<dto::PhonemeRequest, DtoErrors> fromJson<dto::PhonemeRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::PhonemeRequest>(json, locale, [](const Node &n, auto &r) {
            r.context = singleContext(n.field("context"));
            const auto input = n.field("input");
            if (input.object()) {
                r.input.notes = array<dto::PronunciationNote>(input.field("notes"), [](const Node &v) {
                    dto::PronunciationNote result;
                    if (v.object()) {
                        result.pronunciation = v.field("pronunciation").string();
                        result.language = v.field("language").string();
                        result.syllableSliceStart = v.field("syllableSliceStart", false).nullableInteger();
                        result.syllableSliceEnd = v.field("syllableSliceEnd", false).nullableInteger();
                    }
                    return result;
                });
            }
        });
    }

    template <>
    std::expected<dto::DurationRequest, DtoErrors> fromJson<dto::DurationRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::DurationRequest>(json, locale, [](const Node &n, auto &r) {
            r.context = multiContext(n.field("context"));
            piece<dto::DurationInputPhoneme>(n.field("input"), r.input);
        });
    }

    template <>
    std::expected<dto::ParameterRequest, DtoErrors> fromJson<dto::ParameterRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::ParameterRequest>(json, locale, [](const Node &n, auto &r) {
            r.context = multiContext(n.field("context"));
            const auto input = n.field("input");
            piece<dto::ParameterInputPhoneme>(input, r.input);
            if (input.value && input.value->isObject()) {
                r.input.parameters = parameters<dto::Parameter>(input.field("parameters"));
            }
        });
    }

    template <>
    std::expected<dto::AudioRequest, DtoErrors> fromJson<dto::AudioRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::AudioRequest>(json, locale, [](const Node &n, auto &r) {
            r.context = multiContext(n.field("context"));
            const auto input = n.field("input");
            piece<dto::ParameterInputPhoneme>(input, r.input);
            if (input.value && input.value->isObject()) {
                r.input.parameters = parameters<dto::AudioParameter>(input.field("parameters"));
            }
            outputAudio(n, r);
        });
    }

    template <>
    std::expected<dto::ExtractionRequest, DtoErrors> fromJson<dto::ExtractionRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::ExtractionRequest>(json, locale, extractionRequest);
    }

    template <>
    std::expected<dto::SeparationExtractionRequest, DtoErrors> fromJson<dto::SeparationExtractionRequest>(const Json::Value &json, const localization::Context &locale) {
        return decode<dto::SeparationExtractionRequest>(json, locale, [](const Node &n, auto &r) {
            extractionRequest(n, r);
            outputAudio(n, r);
        });
    }

    namespace {
        std::vector<std::string> queryValues(const drogon::HttpRequest &request, std::string_view name) {
            std::vector<std::string> result;
            // In-memory requests can have parameters set without a query string.
            if (request.query().empty()) {
                const auto &parameters = request.getParameters();
                const auto found = parameters.find(std::string(name));
                if (found != parameters.end()) {
                    result.push_back(found->second);
                }
                return result;
            }

            for (const auto part : stdc::str::split(request.query(), "&")) {
                if (part.empty()) {
                    continue;
                }
                const auto equals = part.find('=');
                if (drogon::utils::urlDecode(part.substr(0, equals)) == name) {
                    result.push_back(equals == std::string_view::npos ? std::string{} : drogon::utils::urlDecode(part.substr(equals + 1)));
                }
            }

            return result;
        }

        std::string readRequiredQueryParam(const drogon::HttpRequest &request, std::string_view name, const localization::Context &locale, std::vector<FieldIssue> &issues) {
            const auto values = queryValues(request, name);
            const auto pointer = "/" + escapePointer(name);
            if (values.empty()) {
                issues.push_back({pointer, "required", locale.text("api_v1.query_param_required", "Required query parameter is missing")});
                return {};
            }
            if (values.back().empty()) {
                issues.push_back({pointer, "minLength", locale.text("api_v1.field_string_empty", "Expected a nonempty string")});
                return {};
            }
            return values.back();
        }

        std::optional<std::string> readOptionalQueryParam(const drogon::HttpRequest &request, std::string_view name, const localization::Context &locale, std::vector<FieldIssue> &issues) {
            const auto values = queryValues(request, name);
            if (values.empty()) {
                return std::nullopt;
            }
            if (values.back().empty()) {
                issues.push_back({"/" + escapePointer(name), "minLength", locale.text("api_v1.field_string_empty", "Expected a nonempty string")});
                return std::nullopt;
            }
            return values.back();
        }

        void parsePositiveUint32(std::string_view raw, std::string pointer, std::vector<FieldIssue> &issues, std::vector<std::uint32_t> &output, const localization::Context &locale) {
            const auto trimmed = stdc::str::trim(raw, " \t");
            if (trimmed.empty()) {
                issues.push_back({std::move(pointer), "type", locale.text("api_v1.field_integer_expected", "Expected an integer")});
                return;
            }

            std::int64_t value = 0;
            const auto [end, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), value);
            if (ec == std::errc{} && end == trimmed.data() + trimmed.size()) {
                if (value <= 0) {
                    issues.push_back({std::move(pointer), "exclusiveMinimum", locale.text("api_v1.field_positive_integer_expected", "Expected a positive integer")});
                    return;
                }
                if (value > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max())) {
                    issues.push_back({std::move(pointer), "maximum", locale.text("api_v1.field_integer_above_range", "Integer exceeds the allowed range")});
                    return;
                }
                output.push_back(static_cast<std::uint32_t>(value));
                return;
            }
            if (ec == std::errc::result_out_of_range && end == trimmed.data() + trimmed.size()) {
                if (trimmed.front() == '-') {
                    issues.push_back({std::move(pointer), "exclusiveMinimum", locale.text("api_v1.field_positive_integer_expected", "Expected a positive integer")});
                } else {
                    issues.push_back({std::move(pointer), "maximum", locale.text("api_v1.field_integer_above_range", "Integer exceeds the allowed range")});
                }
                return;
            }

            issues.push_back({std::move(pointer), "type", locale.text("api_v1.field_integer_expected", "Expected an integer")});
        }

        void readMediaQuery(const drogon::HttpRequest &request, bool includeAudioParams, const localization::Context &locale, dto::MediaQuery &result, std::vector<FieldIssue> &issues) {
            const auto formats = queryValues(request, "acceptableFormats");
            for (std::size_t i = 0; i < formats.size(); ++i) {
                const auto item = std::string(stdc::str::trim(formats[i], " \t"));
                result.acceptableFormats.push_back(item);
                if (!media::isValidMediaTypePattern(item)) {
                    issues.push_back({"/acceptableFormats/" + std::to_string(i), "format", locale.text("api_v1.field_mime_type_expected", "Expected a valid MIME type or media range")});
                }
            }

            const auto schemes = queryValues(request, "acceptableSchemes");
            for (std::size_t i = 0; i < schemes.size(); ++i) {
                const auto item = std::string(stdc::str::trim(schemes[i], " \t"));
                result.acceptableSchemes.push_back(item);
                if (!media::isValidSchemePattern(item)) {
                    issues.push_back({"/acceptableSchemes/" + std::to_string(i), "format", locale.text("api_v1.field_scheme_expected", "Expected a valid URI scheme or *")});
                }
            }

            if (includeAudioParams) {
                const auto rates = queryValues(request, "acceptableSampleRates");
                for (std::size_t i = 0; i < rates.size(); ++i) {
                    parsePositiveUint32(rates[i], "/acceptableSampleRates/" + std::to_string(i), issues, result.acceptableSampleRates, locale);
                }

                const auto channels = queryValues(request, "acceptableChannelCounts");
                for (std::size_t i = 0; i < channels.size(); ++i) {
                    parsePositiveUint32(channels[i], "/acceptableChannelCounts/" + std::to_string(i), issues, result.acceptableChannelCounts, locale);
                }
            }
        }
    }

    std::expected<std::string, DtoErrors> requiredQueryParam(const drogon::HttpRequest &request, std::string_view name, const localization::Context &locale) {
        std::vector<FieldIssue> issues;
        auto value = readRequiredQueryParam(request, name, locale, issues);
        if (!issues.empty()) {
            return fail<DtoErrors>(ValidationError(std::move(issues)));
        }
        return value;
    }

    std::expected<std::pair<std::string, std::string>, DtoErrors> requiredQueryParams(const drogon::HttpRequest &request, std::string_view first, std::string_view second, const localization::Context &locale) {
        std::vector<FieldIssue> issues;
        auto firstValue = readRequiredQueryParam(request, first, locale, issues);
        auto secondValue = readRequiredQueryParam(request, second, locale, issues);
        if (!issues.empty()) {
            return fail<DtoErrors>(ValidationError(std::move(issues)));
        }
        return std::make_pair(std::move(firstValue), std::move(secondValue));
    }

    std::expected<dto::SingersQuery, DtoErrors> singersQuery(const drogon::HttpRequest &request, const localization::Context &locale) {
        std::vector<FieldIssue> issues;
        dto::SingersQuery result;
        result.arch = readOptionalQueryParam(request, "arch", locale, issues);
        result.group = readOptionalQueryParam(request, "group", locale, issues);
        if (result.group && !result.arch && queryValues(request, "arch").empty()) {
            issues.push_back({"/arch", "required", locale.text("api_v1.query_arch_required_for_group", "Query parameter arch is required when group is specified")});
        }
        if (!issues.empty()) {
            return fail<DtoErrors>(ValidationError(std::move(issues)));
        }
        return result;
    }

    std::expected<dto::MediaQuery, DtoErrors> mediaQuery(const drogon::HttpRequest &request, const localization::Context &locale, bool includeAudioParams) {
        dto::MediaQuery result;
        std::vector<FieldIssue> issues;
        readMediaQuery(request, includeAudioParams, locale, result, issues);
        if (!issues.empty()) {
            return fail<DtoErrors>(ValidationError(std::move(issues)));
        }
        return result;
    }

    std::expected<dto::SingerMediaParams, DtoErrors> singerMediaQuery(const drogon::HttpRequest &request, const localization::Context &locale, bool includeAudioParams) {
        dto::SingerMediaParams result;
        std::vector<FieldIssue> issues;
        result.arch = readRequiredQueryParam(request, "arch", locale, issues);
        result.id = readRequiredQueryParam(request, "id", locale, issues);
        readMediaQuery(request, includeAudioParams, locale, result.media, issues);
        if (!issues.empty()) {
            return fail<DtoErrors>(ValidationError(std::move(issues)));
        }
        return result;
    }

}
