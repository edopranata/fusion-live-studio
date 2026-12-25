#include "slideshow/slideshow_renderer.h"

#include "slideshow/slide_pictures.h"

#include <QCache>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <mutex>

namespace fusion::slideshow {

using application::Slide;
using application::SlideTransition;
using inputs::InputSource;

namespace {

constexpr int kRepeatMs = 500; // a still picture, like the other still inputs
constexpr int kTickMs = 40;    // checks whether the picture's time is over
constexpr int kReportMs = 250; // position for the transport
constexpr int kKeptPictures = 6;

// A transition of the Random choice.
SlideTransition anyTransition()
{
    static const SlideTransition choices[] = {
        SlideTransition::Fade,     SlideTransition::FadeThroughBlack, SlideTransition::PushLeft,
        SlideTransition::PushRight, SlideTransition::PushUp,          SlideTransition::PushDown,
        SlideTransition::WipeLeft, SlideTransition::WipeRight,        SlideTransition::ZoomIn};
    return choices[QRandomGenerator::global()->bounded(static_cast<int>(std::size(choices)))];
}

} // namespace

// Between the renderer (UI thread) and its worker (slideshows' thread).
struct SlideshowRenderer::Shared {
    std::mutex mutex;                   // held while the worker emits a signal of the owner
    SlideshowRenderer* owner = nullptr; // null once stopped
};

class SlideshowRenderer::Worker : public QObject {
public:
    Worker(std::shared_ptr<Shared> shared, QSize frame, int fps)
        : m_shared(std::move(shared)), m_frame(frame), m_fps(std::clamp(fps, 1, 120))
    {
        m_pictures.setMaxCost(kKeptPictures);
        m_black = QImage(m_frame, QImage::Format_ARGB32);
        m_black.fill(Qt::black);
        m_tick.setInterval(kTickMs);
        connect(&m_tick, &QTimer::timeout, this, [this]() { tick(); });
        m_repeat.setInterval(kRepeatMs);
        connect(&m_repeat, &QTimer::timeout, this, [this]() { send(); });
        m_frameTimer.setInterval(std::max(10, 1000 / m_fps));
        connect(&m_frameTimer, &QTimer::timeout, this, [this]() { transitionStep(); });
    }

    void open(const application::InputDefinition& input)
    {
        configure(input, false);
        notify([](SlideshowRenderer& owner) { emit owner.loaded(); });
        goTo(0, 0, false);
    }

    // keepPlace: a changed slideshow; the picture shown stays if it is still in the list.
    void configure(const application::InputDefinition& input, bool keepPlace)
    {
        const QString shownFile = currentSlide() ? currentSlide()->file : QString();
        m_slides = application::slideshowSlides(input);
        m_transition = application::slideshowTransition(input);
        m_transitionMs = application::slideshowTransitionMs(input);
        m_loop = application::loops(input);
        const bool shuffle = application::slideshowShuffles(input);
        const bool sameCount = m_order.size() == m_slides.size();
        m_shuffle = shuffle;
        if (!keepPlace || !sameCount || shuffle != m_shuffleUsed) {
            newOrder();
        }
        const int count = static_cast<int>(m_slides.size());
        notify([count](SlideshowRenderer& owner) { emit owner.pageCountChanged(count); });
        if (!keepPlace) {
            return;
        }
        int index = std::clamp(m_index, 0, std::max(0, count - 1));
        for (int i = 0; i < static_cast<int>(m_order.size()); ++i) {
            if (m_slides[static_cast<std::size_t>(m_order[static_cast<std::size_t>(i)])].file == shownFile) {
                index = i;
                break;
            }
        }
        const qint64 offset = std::min<qint64>(this->offset(), currentDurationAt(index));
        const bool other = !currentSlideAt(index) || currentSlideAt(index)->file != shownFile;
        goTo(index, offset, other);
    }

    void play()
    {
        if (m_order.empty() || m_playing) {
            return;
        }
        if (m_ended) {
            if (m_shuffle) {
                newOrder();
            }
            goTo(0, 0, true);
        }
        m_playing = true;
        m_clock.restart();
        m_tick.start();
        report();
    }

    void pause()
    {
        if (!m_playing) {
            return;
        }
        m_offsetBase = offset();
        m_playing = false;
        m_tick.stop();
        report();
    }

    void seek(qint64 positionMs)
    {
        if (m_order.empty()) {
            return;
        }
        const application::SlidePosition position = application::slideAt(m_slides, m_order, positionMs);
        if (position.index != m_index) {
            goTo(position.index, position.offsetMs, true);
            return;
        }
        m_ended = false;
        m_offsetBase = position.offsetMs;
        m_clock.restart();
        report();
    }

    void step(int delta)
    {
        const int count = static_cast<int>(m_order.size());
        if (count == 0) {
            return;
        }
        int next = m_index + delta;
        if (next < 0) {
            next = m_loop ? count - 1 : 0;
        } else if (next >= count) {
            next = m_loop ? 0 : count - 1;
        }
        goTo(next, 0, next != m_index);
    }

    void reload()
    {
        m_pictures.clear();
        m_unreadable.clear();
        goTo(m_index, offset(), false);
    }

private:
    const Slide* currentSlideAt(int index) const
    {
        if (index < 0 || index >= static_cast<int>(m_order.size())) {
            return nullptr;
        }
        const int slide = m_order[static_cast<std::size_t>(index)];
        return slide >= 0 && slide < static_cast<int>(m_slides.size()) ? &m_slides[static_cast<std::size_t>(slide)]
                                                                         : nullptr;
    }
    const Slide* currentSlide() const { return currentSlideAt(m_index); }
    int currentDurationAt(int index) const
    {
        const Slide* slide = currentSlideAt(index);
        return slide ? slide->durationMs : 0;
    }

    qint64 offset() const { return m_offsetBase + (m_playing ? m_clock.elapsed() : 0); }

    // A new order for a round: a shuffled one does not start with the picture just shown.
    void newOrder()
    {
        const int last = currentSlide() ? m_order[static_cast<std::size_t>(m_index)] : -1;
        m_shuffleUsed = m_shuffle;
        m_order = application::slideOrder(static_cast<int>(m_slides.size()), m_shuffle,
                                          QRandomGenerator::global()->generate());
        if (m_shuffle && m_order.size() > 1 && m_order.front() == last) {
            std::swap(m_order[0], m_order[1]);
        }
    }

    void tick()
    {
        if (!m_playing || m_order.empty()) {
            return;
        }
        const qint64 duration = currentDurationAt(m_index);
        const qint64 now = offset();
        if (now >= duration) {
            advance(now - duration);
        }
        if (m_reportClock.elapsed() >= kReportMs) {
            report();
        }
    }

    // The picture's time is over (by `late` ms).
    void advance(qint64 late)
    {
        const int count = static_cast<int>(m_order.size());
        if (m_index + 1 < count) {
            goTo(m_index + 1, late, true);
            return;
        }
        if (m_loop) {
            newOrder();
            goTo(0, late, true);
            return;
        }
        m_offsetBase = currentDurationAt(m_index);
        m_playing = false;
        m_ended = true;
        m_tick.stop();
        report();
    }

    void goTo(int index, qint64 offsetMs, bool animate)
    {
        m_index = std::clamp(index, 0, std::max(0, static_cast<int>(m_order.size()) - 1));
        m_offsetBase = std::max<qint64>(0, offsetMs);
        m_clock.restart();
        m_ended = false;
        const Slide* slide = currentSlide();
        const QImage* picture = slide ? pictureOf(*slide) : nullptr;
        const QString problem = !slide || picture ? QString()
                                                  : SlideshowRenderer::tr("The picture '%1' cannot be shown.")
                                                        .arg(QFileInfo(slide->file).fileName());
        notify([&problem](SlideshowRenderer& owner) { emit owner.problem(problem); });
        const QImage& target = picture ? *picture : m_black;
        const int ms = animate && slide ? application::slideTransitionMs(m_transitionMs, slide->durationMs) : 0;
        if (ms > 0 && !m_shown.isNull()) {
            startTransition(target, ms);
        } else {
            m_frameTimer.stop();
            m_from = m_to = QImage();
            m_shown = target;
            send();
            m_repeat.start();
        }
        const int page = slide ? m_index + 1 : 0;
        notify([page](SlideshowRenderer& owner) { emit owner.pageChanged(page); });
        report();
        // The next picture is read while this one is shown.
        if (const Slide* next = currentSlideAt(m_index + 1 < static_cast<int>(m_order.size()) ? m_index + 1 : 0)) {
            QMetaObject::invokeMethod(this, [this, slide = *next]() { pictureOf(slide); }, Qt::QueuedConnection);
        }
    }

    void startTransition(const QImage& target, int ms)
    {
        m_from = m_shown;
        m_to = target;
        m_transitionType = m_transition == SlideTransition::Random ? anyTransition() : m_transition;
        m_transitionDuration = ms;
        m_transitionClock.start();
        m_repeat.stop();
        m_frameTimer.start();
        transitionStep();
    }

    void transitionStep()
    {
        const double t = std::min(1.0, m_transitionClock.elapsed() / double(std::max(1, m_transitionDuration)));
        if (t >= 1.0) {
            m_frameTimer.stop();
            m_shown = m_to;
            m_from = m_to = QImage();
            send();
            m_repeat.start();
            return;
        }
        m_shown = composeSlides(m_from, m_to, m_transitionType, t);
        send();
    }

    // The picture in the frame, from the ones kept or read now; null if it cannot be read.
    // Kept by file and placement: a picture adjusted in the dialog is drawn again.
    const QImage* pictureOf(const Slide& slide)
    {
        if (m_unreadable.contains(slide.file)) {
            return nullptr;
        }
        const QString key = slide.file + QLatin1Char('\n') +
                            QString::fromUtf8(QJsonDocument(application::placementToJson(slide.placement))
                                                  .toJson(QJsonDocument::Compact));
        if (const QImage* kept = m_pictures.object(key)) {
            return kept;
        }
        QImage picture = slidePicture(slide.file, m_frame, slide.placement);
        if (picture.isNull()) {
            m_unreadable.insert(slide.file);
            return nullptr;
        }
        auto* kept = new QImage(std::move(picture));
        m_pictures.insert(key, kept);
        return kept;
    }

    void report()
    {
        m_reportClock.restart();
        const qint64 total = application::slideshowDurationMs(m_slides, m_order);
        const qint64 position = std::min(total, application::slideStartMs(m_slides, m_order, m_index) +
                                                    std::min<qint64>(offset(), currentDurationAt(m_index)));
        const bool ended = m_ended;
        notify([=](SlideshowRenderer& owner) { emit owner.rollChanged(position, total, ended); });
    }

    void send()
    {
        if (!m_shown.isNull()) {
            notify([this](SlideshowRenderer& owner) { emit owner.frameReady(m_shown); });
        }
    }

    template <typename Emit>
    void notify(Emit emitSignal)
    {
        std::lock_guard lock(m_shared->mutex);
        if (m_shared->owner) {
            emitSignal(*m_shared->owner);
        }
    }

    std::shared_ptr<Shared> m_shared;
    QSize m_frame;
    int m_fps;
    QImage m_black;
    std::vector<Slide> m_slides;
    std::vector<int> m_order;
    SlideTransition m_transition = SlideTransition::Fade;
    int m_transitionMs = 0;
    bool m_loop = true;
    bool m_shuffle = false;
    bool m_shuffleUsed = false; // the order was made with this
    int m_index = 0;
    qint64 m_offsetBase = 0; // time spent on the picture until m_clock started
    QElapsedTimer m_clock;
    QElapsedTimer m_reportClock;
    bool m_playing = false;
    bool m_ended = false;
    QCache<QString, QImage> m_pictures;
    QSet<QString> m_unreadable;
    QImage m_shown;
    QImage m_from;
    QImage m_to;
    SlideTransition m_transitionType = SlideTransition::Fade;
    int m_transitionDuration = 0;
    QElapsedTimer m_transitionClock;
    // Children, so they move to the slideshows' thread with the worker.
    QTimer m_tick{this};
    QTimer m_repeat{this};
    QTimer m_frameTimer{this};
};

SlideshowRenderer::SlideshowRenderer(QThread& thread, const application::InputDefinition& input, QSize frame, int fps,
                                     QObject* parent)
    : media::PageRenderer(parent), m_thread(thread), m_input(input), m_frame(frame), m_fps(fps),
      m_shared(std::make_shared<Shared>())
{
}

SlideshowRenderer::~SlideshowRenderer()
{
    stop();
}

template <typename Task>
void SlideshowRenderer::post(Task task)
{
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [worker = m_worker, task = std::move(task)]() { task(*worker); },
                                  Qt::QueuedConnection);
    }
}

void SlideshowRenderer::start()
{
    if (m_worker) {
        return;
    }
    {
        std::lock_guard lock(m_shared->mutex);
        m_shared->owner = this;
    }
    m_worker = new Worker(m_shared, m_frame, m_fps);
    m_worker->moveToThread(&m_thread);
    post([input = m_input](Worker& worker) { worker.open(input); });
}

void SlideshowRenderer::stop()
{
    {
        // Waits for a signal being emitted, not for a picture being read.
        std::lock_guard lock(m_shared->mutex);
        m_shared->owner = nullptr;
    }
    if (m_worker) {
        m_worker->deleteLater();
        m_worker = nullptr;
    }
}

void SlideshowRenderer::reload()
{
    post([](Worker& worker) { worker.reload(); });
}

void SlideshowRenderer::updateInput(const application::InputDefinition& input)
{
    m_input = input;
    post([input](Worker& worker) { worker.configure(input, true); });
}

void SlideshowRenderer::pageCommand(InputSource::PageCommand command)
{
    switch (command) {
    case InputSource::PageCommand::Back:
        post([](Worker& worker) { worker.step(-1); });
        break;
    case InputSource::PageCommand::Forward:
        post([](Worker& worker) { worker.step(1); });
        break;
    case InputSource::PageCommand::Home:
        post([](Worker& worker) { worker.seek(0); });
        break;
    }
}

void SlideshowRenderer::textCommand(InputSource::TextCommand command)
{
    switch (command) {
    case InputSource::TextCommand::Start:
        post([](Worker& worker) { worker.play(); });
        break;
    case InputSource::TextCommand::Pause:
        post([](Worker& worker) { worker.pause(); });
        break;
    case InputSource::TextCommand::Reset:
    case InputSource::TextCommand::Show:
    case InputSource::TextCommand::Hide:
        break;
    }
}

void SlideshowRenderer::textSeek(qint64 positionMs)
{
    post([positionMs](Worker& worker) { worker.seek(positionMs); });
}

SlideshowRendererFactory::SlideshowRendererFactory()
{
    m_thread.setObjectName(QStringLiteral("fusion-slideshows"));
    m_thread.start(QThread::LowPriority);
}

SlideshowRendererFactory::~SlideshowRendererFactory()
{
    m_thread.quit();
    m_thread.wait();
}

media::PageRendererFactory SlideshowRendererFactory::function()
{
    return [this](const application::InputDefinition& input, QSize frame, int fps) {
        return std::make_unique<SlideshowRenderer>(m_thread, input, frame, fps);
    };
}

} // namespace fusion::slideshow
