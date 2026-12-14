#pragma once

#include "output/output_sink.h"
#include "output/remuxer.h"

#include <QPointer>

#include <vector>

namespace fusion::fakes {

// Output sink driven by the test: it stays in a state until the test moves it on.
class FakeOutputSink final : public output::OutputSink {
    Q_OBJECT

public:
    void start(const output::OutputConfig& startConfig) override
    {
        config = startConfig;
        ++starts;
        setState(output::SinkState::Starting);
    }
    void stop() override
    {
        ++stops;
        setState(output::SinkState::Stopping);
    }
    void stopBlocking(int) override
    {
        ++blockingStops;
        if (blockingStopCounter) {
            ++*blockingStopCounter;
        }
        setState(output::SinkState::Stopped);
    }
    [[nodiscard]] output::SinkStats stats() const override { return currentStats; }
    [[nodiscard]] qint64 runningTimeNs() const override { return runningTime; }

    void run() { setState(output::SinkState::Running); }
    void fail(const QString& message) { setState(output::SinkState::Failed, message); }
    void finish() { setState(output::SinkState::Stopped); }
    void openSegment(const QString& path, qint64 startNs) { emit segmentOpened(path, startNs); }

    output::OutputConfig config;
    output::SinkStats currentStats;
    qint64 runningTime = -1;
    int starts = 0;
    int stops = 0;
    int blockingStops = 0;
    int* blockingStopCounter = nullptr; // outlives the sink (owned by the factory)
};

class FakeOutputSinkFactory final : public output::OutputSinkFactory {
public:
    std::unique_ptr<output::OutputSink> create() override
    {
        auto sink = std::make_unique<FakeOutputSink>();
        sink->blockingStopCounter = &blockingStops;
        created.emplace_back(sink.get());
        return sink;
    }

    // Newest sink, or null if it has been deleted.
    [[nodiscard]] FakeOutputSink* last() const
    {
        return created.empty() ? nullptr : created.back().data();
    }

    std::vector<QPointer<FakeOutputSink>> created;
    int blockingStops = 0; // over all sinks, also after they are deleted
};

// Remuxer that records the jobs; the test completes them.
class FakeRemuxer final : public output::Remuxer {
public:
    struct Job {
        QStringList inputs;
        QString output;
        output::Container container;
        QPointer<QObject> context;
        Done done;
    };

    void remux(const QStringList& inputs, const QString& output, output::Container container,
               QObject* context, Done done) override
    {
        jobs.push_back({inputs, output, container, context, std::move(done)});
    }

    // Completes the oldest job.
    void complete(core::Result<void> result = {})
    {
        Job job = std::move(jobs.front());
        jobs.erase(jobs.begin());
        if (job.context) {
            job.done(result);
        }
    }

    std::vector<Job> jobs;
};

} // namespace fusion::fakes
