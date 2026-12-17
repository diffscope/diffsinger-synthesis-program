#include <gtest/gtest.h>

#include <dsspapiv1/RequestCodec.h>
#include <dssphttp/Uri.h>

namespace dssp::tests {

    namespace v1 = api_v1;
    namespace dto = api_v1::dto;

    Json::Value context(bool multi = true) {
        Json::Value result;
        result["arch"] = "future-architecture";
        result["archExtra"] = Json::Value(Json::arrayValue);
        Json::Value singer;
        singer["id"] = "unknown-resource";
        singer["extra"] = 42;
        if (multi) {
            result["singers"] = Json::Value(Json::arrayValue);
            result["singers"].append(singer);
        } else {
            result["singer"] = singer;
        }

        return result;
    }

    Json::Value pieceRequest() {
        Json::Value request;
        request["context"] = context();
        auto &input = request["input"];
        input["pieceDuration"] = 0.0;
        input["notes"] = Json::Value(Json::arrayValue);
        input["mix"]["weights"] = Json::Value(Json::arrayValue);
        input["mix"]["sampleRate"] = 100;
        input["parameters"] = Json::Value(Json::objectValue);
        return request;
    }

    TEST(RequestCodec, ContextExtensionsAreOpaqueOptionalAndSingerOrderIsRetained) {
        Json::Value json;
        json["context"] = context();
        auto second = json["context"]["singers"][0];
        second["id"] = "second";
        second.removeMember("extra");
        json["context"]["singers"].append(second);
        auto result = v1::fromJson<dto::EnvTagRequest>(json);
        ASSERT_TRUE(result);
        ASSERT_TRUE(result->context.archExtra);
        EXPECT_TRUE(result->context.archExtra->isArray());
        ASSERT_TRUE(result->context.singers[0].extra);
        EXPECT_EQ(result->context.singers[0].extra->asInt(), 42);
        EXPECT_EQ(result->context.singers[1].id, "second");
        EXPECT_FALSE(result->context.singers[1].extra);
    }

    TEST(RequestCodec, MissingAndExplicitNullExtensionsAreDistinguishedWhileRequiredFieldsRejectBoth) {
        Json::Value json;
        json["context"] = context();
        json["context"].removeMember("archExtra");
        auto omitted = v1::fromJson<dto::EnvTagRequest>(json);
        ASSERT_TRUE(omitted);
        EXPECT_FALSE(omitted->context.archExtra);
        json["context"]["archExtra"] = Json::Value{};
        auto explicitNull = v1::fromJson<dto::EnvTagRequest>(json);
        ASSERT_TRUE(explicitNull);
        ASSERT_TRUE(explicitNull->context.archExtra);
        EXPECT_TRUE(explicitNull->context.archExtra->isNull());
        json["context"]["singers"] = Json::Value{};
        EXPECT_FALSE(v1::fromJson<dto::EnvTagRequest>(json));

        auto missingMix = pieceRequest();
        missingMix["input"].removeMember("mix");
        auto rejected = v1::fromJson<dto::DurationRequest>(missingMix);
        ASSERT_FALSE(rejected);
        ASSERT_NE(rejected.error().get_if<http::ValidationError>(), nullptr);
        EXPECT_EQ(rejected.error().get_if<http::ValidationError>()->issues()[0].pointer, "/input/mix");
        EXPECT_EQ(rejected.error().get_if<http::ValidationError>()->issues()[0].errorType, "required");
    }

    TEST(RequestCodec, EmptySingerArrayFailsMinItems) {
        Json::Value json;
        json["context"] = context();
        json["context"]["singers"] = Json::Value(Json::arrayValue);
        auto result = v1::fromJson<dto::EnvTagRequest>(json);
        ASSERT_FALSE(result);
        ASSERT_NE(result.error().get_if<http::ValidationError>(), nullptr);
        EXPECT_EQ(result.error().get_if<http::ValidationError>()->issues()[0].errorType, "minItems");
    }

    TEST(RequestCodec, ParameterValuesAreRequiredInNormalizedRangeWhileAudioValuesCanBeOmitted) {
        auto json = pieceRequest();
        json["input"]["parameters"]["pitch"]["sampleRate"] = 100;
        EXPECT_TRUE(v1::fromJson<dto::AudioRequest>(json));
        auto missing = v1::fromJson<dto::ParameterRequest>(json);
        ASSERT_FALSE(missing);
        ASSERT_NE(missing.error().get_if<http::ValidationError>(), nullptr);
        EXPECT_EQ(missing.error().get_if<http::ValidationError>()->issues()[0].pointer, "/input/parameters/pitch/values");
        json["input"]["parameters"]["pitch"]["values"] = Json::Value(Json::arrayValue);
        EXPECT_TRUE(v1::fromJson<dto::ParameterRequest>(json));
        json["input"]["parameters"]["pitch"]["values"].append(1.5);
        auto outOfRange = v1::fromJson<dto::ParameterRequest>(json);
        ASSERT_FALSE(outOfRange);
        ASSERT_NE(outOfRange.error().get_if<http::ValidationError>(), nullptr);
        EXPECT_EQ(outOfRange.error().get_if<http::ValidationError>()->issues()[0].pointer, "/input/parameters/pitch/values/0");
        EXPECT_EQ(outOfRange.error().get_if<http::ValidationError>()->issues()[0].errorType, "maximum");
        json["input"]["parameters"]["pitch"]["values"] = Json::Value{};
        EXPECT_FALSE(v1::fromJson<dto::AudioRequest>(json));
    }

    TEST(RequestCodec, PointerEscapesMapKeysAndAggregatesFailures) {
        auto json = pieceRequest();
        json["input"]["parameters"]["a~/b"]["sampleRate"] = 0;
        auto result = v1::fromJson<dto::ParameterRequest>(json);
        ASSERT_FALSE(result);
        const auto error = result.error().get_if<http::ValidationError>();
        ASSERT_NE(error, nullptr);
        ASSERT_EQ(error->issues().size(), 2U);
        EXPECT_EQ(error->issues()[0].pointer, "/input/parameters/a~0~1b/sampleRate");
        EXPECT_EQ(error->issues()[1].errorType, "required");
    }

    TEST(RequestCodec, ServiceRulesAreNotEvaluatedByControllerValidation) {
        auto json = pieceRequest();
        Json::Value note;
        note["position"]["gap"] = 10;
        note["position"]["duration"] = 10;
        note["cent"] = 12800;
        note["pronunciation"] = "";
        note["language"] = "not-a-model-language";
        note["phonemes"] = Json::Value(Json::arrayValue);
        note["kind"] = "slur";
        json["input"]["notes"].append(note);
        Json::Value row(Json::arrayValue);
        row.append(0.9);
        row.append(0.9);
        json["input"]["mix"]["weights"].append(row);
        auto &parameter = json["input"]["parameters"]["undefined-parameter"];
        parameter["sampleRate"] = 100;
        parameter["values"] = Json::Value(Json::arrayValue);
        parameter["values"].append(0.5);
        parameter["retake"]["position"] = 10000;
        parameter["retake"]["length"] = 10000;
        EXPECT_TRUE(v1::fromJson<dto::DurationRequest>(json));
        // Timed phonemes are empty, so this also has a valid Parameter DTO.
        EXPECT_TRUE(v1::fromJson<dto::ParameterRequest>(json));
        json["input"]["notes"][0]["cent"] = 12801;
        EXPECT_FALSE(v1::fromJson<dto::DurationRequest>(json));
    }

    TEST(RequestCodec, SliceEndpointsAreNullableAndNegativeIntegersAreAllowed) {
        Json::Value json;
        json["context"] = context(false);
        Json::Value note;
        note["pronunciation"] = "hello";
        note["language"] = "eng";
        note["syllableSliceStart"] = -20;
        note["syllableSliceEnd"] = Json::Value{};
        json["input"]["notes"] = Json::Value(Json::arrayValue);
        json["input"]["notes"].append(note);
        EXPECT_TRUE(v1::fromJson<dto::PhonemeRequest>(json));
        json["input"]["notes"][0]["syllableSliceStart"] = 0.5;
        EXPECT_FALSE(v1::fromJson<dto::PhonemeRequest>(json));
    }

    TEST(RequestCodec, UriValidationDoesNotValidateMediaOrSelectSchemes) {
        for (const auto url : {"https://example.com/audio", "file:///tmp/input.wav", "data:audio/flac;base64,broken"}) {
            Json::Value json;
            json["extractor"] = "missing-model";
            json["input"]["audioUrl"] = url;
            EXPECT_TRUE(v1::fromJson<dto::ExtractionRequest>(json));
        }

        for (const auto url : {"relative/path", "http://[invalid]/", "https://example.com/%XY", "data:hello world"}) {
            EXPECT_FALSE(http::validateUri(url));
        }

        EXPECT_TRUE(http::validateUri("https://[::1]:13711/a%20b?x=1#fragment"));
        EXPECT_TRUE(http::validateUri("urn:dssp:resource"));
    }

    TEST(RequestCodec, UriValidationPreservesEscapesWithoutDecodingOrNormalizingThePayload) {
        for (const auto url : {"https://example.com/a%2Fb%252Fc?source=%23fragment&token=%25%2B#part%2Fone", "data:audio/wav;base64,YQ%2B%2F%3D%3D", "data:application/octet-stream,%00%25%2B%2F%3F%23"}) {
            SCOPED_TRACE(url);
            Json::Value json;
            json["extractor"] = "missing-model";
            json["input"]["audioUrl"] = url;
            const auto decoded = v1::fromJson<dto::ExtractionRequest>(json);
            ASSERT_TRUE(decoded);
            EXPECT_EQ(decoded->input.audioUrl, url);
        }

        for (const auto url : {"https://example.com/%", "https://example.com/%2", "https://example.com/%GG", "data:audio/wav,%2Z"}) {
            SCOPED_TRACE(url);
            EXPECT_FALSE(http::validateUri(url));
        }
    }

    TEST(RequestCodec, OutputAudioPreferencesRetainOrderAndAcceptMediaRangesParametersAndWildcardSchemes) {
        auto json = pieceRequest();
        auto &outputAudio = json["outputAudio"];
        outputAudio["acceptableFormats"] = Json::Value(Json::arrayValue);
        outputAudio["acceptableFormats"].append("Audio/WAV; codecs=3");
        outputAudio["acceptableFormats"].append("audio/*");
        outputAudio["acceptableFormats"].append("*/*");
        outputAudio["acceptableSchemes"] = Json::Value(Json::arrayValue);
        outputAudio["acceptableSchemes"].append("data");
        outputAudio["acceptableSchemes"].append("*");
        outputAudio["acceptableSampleRates"] = Json::Value(Json::arrayValue);
        outputAudio["acceptableSampleRates"].append(44100);
        outputAudio["acceptableChannelCounts"] = Json::Value(Json::arrayValue);
        outputAudio["acceptableChannelCounts"].append(1);

        auto result = v1::fromJson<dto::AudioRequest>(json);
        ASSERT_TRUE(result);
        ASSERT_TRUE(result->outputAudio);
        ASSERT_TRUE(result->outputAudio->acceptableFormats);
        EXPECT_EQ(*result->outputAudio->acceptableFormats, (std::vector<std::string>{"Audio/WAV; codecs=3", "audio/*", "*/*"}));
        ASSERT_TRUE(result->outputAudio->acceptableSchemes);
        EXPECT_EQ(*result->outputAudio->acceptableSchemes, (std::vector<std::string>{"data", "*"}));
        ASSERT_TRUE(result->outputAudio->acceptableSampleRates);
        EXPECT_EQ(*result->outputAudio->acceptableSampleRates, (std::vector<std::uint32_t>{44100}));
        ASSERT_TRUE(result->outputAudio->acceptableChannelCounts);
        EXPECT_EQ(*result->outputAudio->acceptableChannelCounts, (std::vector<std::uint32_t>{1}));

        for (const auto invalid : {"wav", "*/wav", "audio/wav; codecs"}) {
            SCOPED_TRACE(invalid);
            json["outputAudio"]["acceptableFormats"][0] = invalid;
            auto rejected = v1::fromJson<dto::AudioRequest>(json);
            ASSERT_FALSE(rejected);
            const auto error = rejected.error().get_if<http::ValidationError>();
            ASSERT_NE(error, nullptr);
            ASSERT_EQ(error->issues().size(), 1U);
            EXPECT_EQ(error->issues()[0].pointer, "/outputAudio/acceptableFormats/0");
            EXPECT_EQ(error->issues()[0].errorType, "format");
        }

        json["outputAudio"]["acceptableFormats"][0] = "audio/wav";
        json["outputAudio"]["acceptableSampleRates"][0] = 0;
        auto zeroRate = v1::fromJson<dto::AudioRequest>(json);
        ASSERT_FALSE(zeroRate);
        const auto rateError = zeroRate.error().get_if<http::ValidationError>();
        ASSERT_NE(rateError, nullptr);
        EXPECT_EQ(rateError->issues()[0].pointer, "/outputAudio/acceptableSampleRates/0");
        EXPECT_EQ(rateError->issues()[0].errorType, "exclusiveMinimum");
    }

    TEST(RequestCodec, QueryParametersSupportExplodedArraysAndAudioConstraints) {
        auto request = drogon::HttpRequest::newHttpRequest();
        request->setQueryParameter("acceptableFormats", "Audio/x-wav; codecs=1");
        request->setQueryParameter("acceptableFormats", "application/vnd.example+json");
        request->setQueryParameter("acceptableSchemes", "data");
        request->setQueryParameter("acceptableSchemes", "*");
        request->setQueryParameter("acceptableSampleRates", "44100");
        request->setQueryParameter("acceptableSampleRates", "48000");
        request->setQueryParameter("acceptableChannelCounts", "1");
        request->setQueryParameter("acceptableChannelCounts", "2");
        auto result = v1::mediaQuery(*request, {}, true);
        ASSERT_TRUE(result);
        EXPECT_EQ(result->acceptableFormats, (std::vector<std::string>{"Audio/x-wav; codecs=1", "application/vnd.example+json"}));
        EXPECT_EQ(result->acceptableSchemes, (std::vector<std::string>{"data", "*"}));
        EXPECT_EQ(result->acceptableSampleRates, (std::vector<std::uint32_t>{44100, 48000}));
        EXPECT_EQ(result->acceptableChannelCounts, (std::vector<std::uint32_t>{1, 2}));

        request = drogon::HttpRequest::newHttpRequest();
        request->setQueryParameter("acceptableFormats", "audio/wav,audio/flac");
        request->setQueryParameter("acceptableSampleRates", "0");
        auto rejected = v1::mediaQuery(*request, {}, true);
        ASSERT_FALSE(rejected);
        const auto error = rejected.error().get_if<http::ValidationError>();
        ASSERT_NE(error, nullptr);
        ASSERT_EQ(error->issues().size(), 2U);
        EXPECT_EQ(error->issues()[0].pointer, "/acceptableFormats/0");
        EXPECT_EQ(error->issues()[0].errorType, "format");
        EXPECT_EQ(error->issues()[1].pointer, "/acceptableSampleRates/0");
        EXPECT_EQ(error->issues()[1].errorType, "exclusiveMinimum");

        request = drogon::HttpRequest::newHttpRequest();
        request->setQueryParameter("group", "g1");
        auto groupWithoutArch = v1::singersQuery(*request);
        ASSERT_FALSE(groupWithoutArch);
        const auto groupError = groupWithoutArch.error().get_if<http::ValidationError>();
        ASSERT_NE(groupError, nullptr);
        EXPECT_EQ(groupError->issues()[0].pointer, "/arch");
        EXPECT_EQ(groupError->issues()[0].errorType, "required");
    }

    TEST(RequestCodec, SeparationPreservesOptionalOutputAudioPreferencesAndTheirOrder) {
        Json::Value json;
        json["extractor"] = "separator";
        json["input"]["audioUrl"] = "data:audio/wav;base64,YQ==";
        auto result = v1::fromJson<dto::SeparationExtractionRequest>(json);
        ASSERT_TRUE(result);
        EXPECT_EQ(result->extractor, "separator");
        EXPECT_EQ(result->input.audioUrl, "data:audio/wav;base64,YQ==");
        EXPECT_FALSE(result->outputAudio);

        json["outputAudio"] = Json::Value(Json::objectValue);
        json["outputAudio"]["acceptableFormats"] = Json::Value(Json::arrayValue);
        json["outputAudio"]["acceptableSchemes"] = Json::Value(Json::arrayValue);
        result = v1::fromJson<dto::SeparationExtractionRequest>(json);
        ASSERT_TRUE(result);
        ASSERT_TRUE(result->outputAudio);
        ASSERT_TRUE(result->outputAudio->acceptableFormats);
        EXPECT_TRUE(result->outputAudio->acceptableFormats->empty());
        ASSERT_TRUE(result->outputAudio->acceptableSchemes);
        EXPECT_TRUE(result->outputAudio->acceptableSchemes->empty());

        json["outputAudio"]["acceptableFormats"].append("audio/flac");
        json["outputAudio"]["acceptableFormats"].append("Audio/WAV; codecs=3");
        json["outputAudio"]["acceptableSchemes"].append("https");
        json["outputAudio"]["acceptableSchemes"].append("DATA");
        json["outputAudio"]["acceptableSampleRates"].append(44100);
        json["outputAudio"]["acceptableChannelCounts"].append(2);
        result = v1::fromJson<dto::SeparationExtractionRequest>(json);
        ASSERT_TRUE(result);
        ASSERT_TRUE(result->outputAudio);
        EXPECT_EQ(*result->outputAudio->acceptableFormats, (std::vector<std::string>{"audio/flac", "Audio/WAV; codecs=3"}));
        EXPECT_EQ(*result->outputAudio->acceptableSchemes, (std::vector<std::string>{"https", "DATA"}));
        EXPECT_EQ(*result->outputAudio->acceptableSampleRates, (std::vector<std::uint32_t>{44100}));
        EXPECT_EQ(*result->outputAudio->acceptableChannelCounts, (std::vector<std::uint32_t>{2}));
    }

    TEST(RequestCodec, SeparationRejectsInvalidOutputAudioPreferenceTypesAndPatterns) {
        Json::Value json;
        json["extractor"] = "separator";
        json["input"]["audioUrl"] = "data:audio/wav;base64,YQ==";
        for (const auto invalid : {"wav", "*/wav", "audio/wav; codecs"}) {
            SCOPED_TRACE(invalid);
            json["outputAudio"]["acceptableFormats"] = Json::Value(Json::arrayValue);
            json["outputAudio"]["acceptableFormats"].append(invalid);
            const auto result = v1::fromJson<dto::SeparationExtractionRequest>(json);
            ASSERT_FALSE(result);
            const auto error = result.error().get_if<http::ValidationError>();
            ASSERT_NE(error, nullptr);
            ASSERT_EQ(error->issues().size(), 1U);
            EXPECT_EQ(error->issues()[0].pointer, "/outputAudio/acceptableFormats/0");
            EXPECT_EQ(error->issues()[0].errorType, "format");
        }

        json["outputAudio"].removeMember("acceptableFormats");
        for (const auto field : {"acceptableFormats", "acceptableSchemes", "acceptableSampleRates", "acceptableChannelCounts"}) {
            for (const auto &invalid : {Json::Value{}, Json::Value("audio/wav"), Json::Value(42), Json::Value(Json::objectValue)}) {
                SCOPED_TRACE(field);
                json["outputAudio"][field] = invalid;
                const auto result = v1::fromJson<dto::SeparationExtractionRequest>(json);
                ASSERT_FALSE(result);
                const auto error = result.error().get_if<http::ValidationError>();
                ASSERT_NE(error, nullptr);
                ASSERT_EQ(error->issues().size(), 1U);
                EXPECT_EQ(error->issues()[0].pointer, "/outputAudio/" + std::string(field));
                EXPECT_EQ(error->issues()[0].errorType, "type");
            }
            json["outputAudio"].removeMember(field);
        }
    }

}
