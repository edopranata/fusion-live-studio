#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <vector>

class QThread;

namespace fusion::browser {

// Receives a browser input's page sound on a thread of its own: page_sound.js sends each
// block of 16-bit stereo at 48 kHz as a binary WebSocket message to the loopback address.
// Console messages, the other way out of a page, are handled on the UI thread, between
// its frames: whenever it is busy (a window minimized, maximized or brought to the front,
// or just drawing at a screen's 144 Hz) the sound waits, and more than 100 ms of waiting is
// heard as a break (user's check 2027-01-01). The page falls back to console messages when
// its site does not allow the connection (Content Security Policy).
//
// A minimal WebSocket server (RFC 6455): the handshake and client frames (binary, ping,
// close), nothing else. It listens on 127.0.0.1 only, on a free port, and accepts only the
// path with its random token, which is written into the page's script and never logged.
// Each connection is one stream (a frame of the page); `deliver` gets its blocks as
// interleaved float stereo, on the server's thread.
class PageSoundServer final {
public:
    using Deliver = std::function<void(const QString& stream, const float* samples, std::size_t frames)>;

    explicit PageSoundServer(Deliver deliver);
    ~PageSoundServer();

    PageSoundServer(const PageSoundServer&) = delete;
    PageSoundServer& operator=(const PageSoundServer&) = delete;

    // The address for page_sound.js (ws://127.0.0.1:<port>/<token>), or empty when the
    // server could not listen (the page then sends its sound as console messages).
    [[nodiscard]] QString url() const { return m_url; }

    // Connections opened since the start (for the log and tests).
    [[nodiscard]] int connectionCount() const;

    // Converts a block of interleaved 16-bit stereo (little endian) to float; empty when
    // the size is not a whole number of stereo frames.
    [[nodiscard]] static std::vector<float> toFloat(const QByteArray& pcm);

private:
    class Worker;
    Worker* m_worker = nullptr; // lives on m_thread
    std::unique_ptr<QThread> m_thread;
    QString m_url;
};

} // namespace fusion::browser
