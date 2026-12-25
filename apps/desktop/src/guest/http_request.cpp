#include "guest/http_request.h"

#include <QList>
#include <QUrl>

namespace fusion::guest {

namespace {

QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 409:
        return "Conflict";
    case 413:
        return "Content Too Large";
    case 503:
        return "Service Unavailable";
    default:
        return "Error";
    }
}

} // namespace

ParseResult parseHttpRequest(const QByteArray& data, qsizetype maxBodyBytes)
{
    const qsizetype headerEnd = data.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        return {data.size() > kMaxHeaderBytes ? ParseState::TooLarge : ParseState::Incomplete, {}};
    }
    if (headerEnd > kMaxHeaderBytes) {
        return {ParseState::TooLarge, {}};
    }
    const QList<QByteArray> lines = data.left(headerEnd).split('\n');
    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
    if (requestLine.size() != 3 || !requestLine[2].startsWith("HTTP/1.") || !requestLine[1].startsWith('/')) {
        return {ParseState::Invalid, {}};
    }
    HttpRequest request;
    request.method = requestLine[0];
    const QByteArray& target = requestLine[1];
    const qsizetype question = target.indexOf('?');
    request.path = question < 0 ? target : target.left(question);
    request.query = question < 0 ? QByteArray() : target.mid(question + 1);
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        if (line.isEmpty()) {
            continue;
        }
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            return {ParseState::Invalid, {}};
        }
        request.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    if (request.headers.contains("transfer-encoding")) {
        return {ParseState::Invalid, {}}; // chunked bodies are not needed by the guest page
    }
    qsizetype length = 0;
    if (const auto value = request.headers.value("content-length"); !value.isEmpty()) {
        bool ok = false;
        length = value.toLongLong(&ok);
        if (!ok || length < 0) {
            return {ParseState::Invalid, {}};
        }
    }
    if (length > maxBodyBytes) {
        return {ParseState::TooLarge, {}};
    }
    const qsizetype bodyStart = headerEnd + 4;
    if (data.size() - bodyStart < length) {
        return {ParseState::Incomplete, {}};
    }
    request.body = data.mid(bodyStart, length);
    return {ParseState::Complete, std::move(request)};
}

QByteArray queryValue(const QByteArray& query, const QByteArray& key)
{
    for (const QByteArray& pair : query.split('&')) {
        const qsizetype equals = pair.indexOf('=');
        if (equals > 0 && pair.left(equals) == key) {
            QByteArray value = pair.mid(equals + 1);
            value.replace('+', ' ');
            return QByteArray::fromPercentEncoding(value);
        }
    }
    return {};
}

QByteArray httpResponse(int status, const QByteArray& contentType, const QByteArray& body)
{
    QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\n";
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "X-Content-Type-Options: nosniff\r\n";
    response += "Referrer-Policy: no-referrer\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;
    return response;
}

} // namespace fusion::guest
