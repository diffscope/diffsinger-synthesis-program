#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <dssphttp/MediaType.h>
#include <dsspmedia/Negotiation.h>

namespace dssp::tests {
    TEST(MediaType, PatternsAcceptConcreteTypesWildcardsParametersAndSchemes) {
        for (const auto text : {"audio/wav", "Audio/X-WAV", "application/vnd.example+json", "font/woff2", "audio/*", "*/*", "audio/wav; codecs=3", "audio/wav; codecs=\"3\"", "audio/wav; codecs=3; rate=44100"}) {
            SCOPED_TRACE(text);
            EXPECT_TRUE(media::isValidMediaTypePattern(text));
        }

        EXPECT_TRUE(media::isValidMediaTypePattern(std::string(127, 'a') + "/" + std::string(127, 'b')));
        EXPECT_FALSE(media::isValidMediaTypePattern("audio/" + std::string(128, 'b')));

        for (const auto text : {"", "audio", "audio/", "/wav", "*/wav", "audio/wav,audio/flac", " audio/wav", "audio/wav ", "audio /wav", "audio/wav/extra", "audio/wav\n", "audio/\xC3\xA9", "audio/wav; codecs", "audio/wav; =3", "audio/wav; codecs=\"unterminated"}) {
            SCOPED_TRACE(text);
            EXPECT_FALSE(media::isValidMediaTypePattern(text));
        }
        EXPECT_FALSE(media::isValidMediaTypePattern(std::string("audio/wav\0ignored", 17)));

        for (const auto scheme : {"*", "data", "HTTP", "https", "custom+v1.0-test"}) {
            SCOPED_TRACE(scheme);
            EXPECT_TRUE(media::isValidSchemePattern(scheme));
        }
        for (const auto scheme : {"", "1http", "http:", "data*", "http/1", " data"}) {
            SCOPED_TRACE(scheme);
            EXPECT_FALSE(media::isValidSchemePattern(scheme));
        }
    }

    TEST(MediaType, NegotiationMatchesWildcardsParametersAliasesRatesAndChannels) {
        EXPECT_TRUE(media::mediaTypePatternMatches("*/*", "audio/wav; codecs=3"));
        EXPECT_TRUE(media::mediaTypePatternMatches("audio/*", "audio/wav; codecs=3"));
        EXPECT_TRUE(media::mediaTypePatternMatches("audio/wav", "audio/wav; codecs=3"));
        EXPECT_TRUE(media::mediaTypePatternMatches("audio/wav", "audio/x-wav; codecs=1"));
        EXPECT_TRUE(media::mediaTypePatternMatches("audio/x-wav", "audio/wav; codecs=3"));
        EXPECT_TRUE(media::mediaTypePatternMatches("audio/wav; codecs=3", "audio/wav; codecs=3"));
        EXPECT_TRUE(media::mediaTypePatternMatches("AUDIO/WAV; CODECS=\"3\"", "audio/wav; codecs=3"));
        EXPECT_FALSE(media::mediaTypePatternMatches("audio/wav; codecs=1", "audio/wav; codecs=3"));
        EXPECT_FALSE(media::mediaTypePatternMatches("audio/wav; codecs=3", "audio/wav"));
        EXPECT_FALSE(media::mediaTypePatternMatches("image/*", "audio/wav; codecs=3"));

        EXPECT_TRUE(media::acceptsMediaType({}, "audio/wav; codecs=3"));
        EXPECT_TRUE(media::acceptsMediaType(std::vector<std::string>{"audio/flac", "audio/wav"}, "audio/wav; codecs=3"));
        EXPECT_FALSE(media::acceptsMediaType(std::vector<std::string>{"audio/flac", "audio/wav; codecs=1"}, "audio/wav; codecs=3"));

        EXPECT_TRUE(media::acceptsScheme({}, "data"));
        EXPECT_TRUE(media::acceptsScheme(std::vector<std::string>{"*"}, "data"));
        EXPECT_TRUE(media::acceptsScheme(std::vector<std::string>{"https", "DATA"}, "data"));
        EXPECT_FALSE(media::acceptsScheme(std::vector<std::string>{"https"}, "data"));

        EXPECT_TRUE(media::acceptsSampleRate({}, 44100));
        EXPECT_TRUE(media::acceptsSampleRate(std::vector<std::uint32_t>{48000, 44100}, 44100));
        EXPECT_FALSE(media::acceptsSampleRate(std::vector<std::uint32_t>{48000}, 44100));
        EXPECT_FALSE(media::acceptsSampleRate(std::vector<std::uint32_t>{44100}, 0));

        EXPECT_TRUE(media::acceptsChannelCount({}, 2));
        EXPECT_TRUE(media::acceptsChannelCount(std::vector<std::uint32_t>{1, 2}, 2));
        EXPECT_FALSE(media::acceptsChannelCount(std::vector<std::uint32_t>{1}, 2));
        EXPECT_FALSE(media::acceptsChannelCount(std::vector<std::uint32_t>{2}, 0));
    }

    TEST(MediaType, JsonContentTypeAcceptsHttpParametersAndRejectsMalformedValues) {
        for (const auto text : {"application/json", "Application/JSON; charset=utf-8", "\tapplication/json \t", "application/json; note=\"a,b;c\"", "application/json; note=\"a\\\"b\\\\c\"", "application/json;;"}) {
            SCOPED_TRACE(text);
            const auto result = http::matchesJsonContentType(text);
            ASSERT_TRUE(result);
            EXPECT_TRUE(*result);
        }

        for (const auto text : {"", "text/plain", "application/jsonp", "application/json; charset", "application/json;=x", "application/json; note=\"unclosed", "application/json; note=\"bad\nvalue\"", "application/json\r\n"}) {
            SCOPED_TRACE(text);
            const auto result = http::matchesJsonContentType(text);
            ASSERT_TRUE(result);
            EXPECT_FALSE(*result);
        }
    }
}
