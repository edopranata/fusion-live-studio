#pragma once

#include "application/slideshow.h"
#include "gstreamer/page_renderer.h"

#include <QSize>
#include <QThread>

#include <memory>

namespace fusion::slideshow {

// Shows the pictures of a slideshow input (GstInputSource), one after the other, each for its
// time, with the slideshow's transition; on the slideshows' thread, never the UI thread.
// frameReady is emitted there, with frames of the input's size.
//
// Transport, like a credits roll (GstInputSource):
// - textCommand(Start / Pause) plays and pauses; it starts paused on the first picture.
// - textSeek(ms) goes to that position of the whole slideshow, with the transition when it
//   is another picture.
// - pageCommand(Forward / Back / Home): the next, the previous, the first picture.
// rollChanged reports the position (ended once the last picture's time is over without
// loop: it stays on it), pageCountChanged the number of pictures and pageChanged the one
// shown (from 1).
// - With loop the first picture follows the last one (a new order when shuffled).
// - The next picture is read ahead, so changes start on time; a picture that cannot be read
//   shows black, with a problem naming it.
// - updateInput takes changed pictures and options without starting again: the picture
//   shown stays where it still is in the list.
class SlideshowRenderer final : public media::PageRenderer {
    Q_OBJECT

public:
    // thread: the slideshows' thread; must outlive this object. frame: the size of the frames.
    SlideshowRenderer(QThread& thread, const application::InputDefinition& input, QSize frame, int fps = 30,
                      QObject* parent = nullptr);
    ~SlideshowRenderer() override;

    void start() override;
    void stop() override;
    // Reads the pictures again (files changed on disk).
    void reload() override;
    void updateInput(const application::InputDefinition& input) override;
    void interact(QEvent&) override {}
    void pageCommand(inputs::InputSource::PageCommand command) override;
    void textCommand(inputs::InputSource::TextCommand command) override;
    void textSeek(qint64 positionMs) override;

private:
    class Worker;
    struct Shared;

    // Runs on the worker's thread, if there is a worker.
    template <typename Task>
    void post(Task task);

    QThread& m_thread;
    application::InputDefinition m_input;
    QSize m_frame;
    int m_fps;
    std::shared_ptr<Shared> m_shared;
    Worker* m_worker = nullptr; // lives on m_thread while running
};

// Creates SlideshowRenderers; owns the thread on which all slideshows run.
class SlideshowRendererFactory {
public:
    SlideshowRendererFactory();
    ~SlideshowRendererFactory(); // waits for a picture that is being read

    [[nodiscard]] media::PageRendererFactory function();

private:
    QThread m_thread;
};

} // namespace fusion::slideshow
