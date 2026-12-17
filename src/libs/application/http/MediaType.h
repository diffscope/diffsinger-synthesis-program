#ifndef DSSP_HTTP_MEDIATYPE_H
#define DSSP_HTTP_MEDIATYPE_H

#include <expected>
#include <string_view>

#include <dssphttp/HttpErrors.h>

namespace dssp::http {
    // Returns whether text is a valid HTTP application/json Content-Type with optional parameters and whitespace.
    std::expected<bool, HttpBoundaryError> matchesJsonContentType(std::string_view text);
}

#endif // DSSP_HTTP_MEDIATYPE_H
