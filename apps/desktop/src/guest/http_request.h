#pragma once

#include <QByteArray>
#include <QHash>

namespace fusion::guest {

// One HTTP/1.1 request as the guest server reads it: no chunked bodies, no keep-alive
// (every response closes the connection).
struct HttpRequest {
    QByteArray method;                    // "GET", "POST"
    QByteArray path;                      // "/guest/abc/offer", without the query
    QByteArray query;                     // "session=x", without "?"
    QHash<QByteArray, QByteArray> headers; // names in lower case
    QByteArray body;
};

enum class ParseState {
    Incomplete, // more bytes are needed
    Complete,
    Invalid,  // not a request this server understands (400)
    TooLarge, // headers or body over the limits (413)
};

struct ParseResult {
    ParseState state = ParseState::Incomplete;
    HttpRequest request; // only with Complete
};

inline constexpr qsizetype kMaxHeaderBytes = 8 * 1024;

// Reads a request from the bytes received so far. A body needs Content-Length.
[[nodiscard]] ParseResult parseHttpRequest(const QByteArray& data, qsizetype maxBodyBytes);

// The value of a key of a query ("a=1&b=2"), percent-decoded; empty if not there.
[[nodiscard]] QByteArray queryValue(const QByteArray& query, const QByteArray& key);

// A whole response that closes the connection.
[[nodiscard]] QByteArray httpResponse(int status, const QByteArray& contentType, const QByteArray& body);

} // namespace fusion::guest
