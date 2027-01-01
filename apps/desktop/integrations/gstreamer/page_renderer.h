#pragma once

#include "application/input_definition.h"
#include "application/project.h"
#include "inputs/input_source.h"

#include <QImage>
#include <QObject>
#include <QRectF>
#include <QSize>

#include <functional>
#include <memory>

namespace fusion::media {

// Renders a web page into frames for a browser input, the page template of a text input, a
// page of a document input, or the pictures of a slideshow.
// The GStreamer side only sees this interface; the implementations live in
// integrations/browser (Qt WebEngine), integrations/document (Qt PDF) and
// integrations/slideshow, so builds without the optional ones still have every other input.
//
// Use from the UI thread. After start(), frameReady delivers the page at the input's frame
// rate as QImage::Format_ARGB32 (straight alpha; BGRA in memory on little-endian machines).
// A page that cannot be loaded emits failed and is loaded again a few seconds later.
class PageRenderer : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    ~PageRenderer() override = default;

    virtual void start() = 0;
    virtual void stop() = 0;
    // Loads the page again (e.g. after the overlay changed on its server).
    virtual void reload() = 0;
    // See inputs::InputSource: event positions are in page pixels.
    virtual void interact(QEvent& event) = 0;
    virtual void pageCommand(inputs::InputSource::PageCommand command) = 0;
    // Changed settings, without loading anything again: the text and its look, or the page of
    // a document.
    virtual void updateInput(const application::InputDefinition& input) = 0;
    virtual void textCommand(inputs::InputSource::TextCommand command) = 0;
    // Credits: moves the roll to this time from its start (at its speed now).
    virtual void textSeek(qint64 positionMs) { Q_UNUSED(positionMs) }

signals:
    // Emitted on a thread of the renderer where it has one: connect directly and only use
    // what stays the same until stop() has returned. stop() waits for a running emission.
    void frameReady(const QImage& frame);
    void loaded();
    void failed(const QString& message);
    // Something in the page does not work (a background file); empty when it does again.
    void problem(const QString& message);
    // Text inputs: where the text's box is, in fractions of the page.
    void contentBoxChanged(const QRectF& box);
    // Credits: where the roll is and how long it takes at its speed now; ended once the
    // last line has left the picture (the roll then stands still).
    void rollChanged(qint64 positionMs, qint64 durationMs, bool ended);
    // Documents and slideshows: number of pages (pictures), after loaded.
    void pageCountChanged(int count);
    // Slideshows: the picture shown, from 1.
    void pageChanged(int page);
    // Browser inputs with the page's sound: interleaved stereo float samples at 48 kHz, on
    // the UI thread.
    void soundReady(const QByteArray& samples);
    // Browser inputs: the arrival jitter the page's sound needs (ms), more than the mix
    // state's. On the UI thread; not emitted where no more is needed.
    void soundJitterChanged(int jitterMs);
};

// Creates a renderer for an input, at a page size (CSS pixels) and frame rate.
using PageRendererFactory = std::function<std::unique_ptr<PageRenderer>(
    const application::InputDefinition& input, QSize pageSize, int fps)>;

} // namespace fusion::media
