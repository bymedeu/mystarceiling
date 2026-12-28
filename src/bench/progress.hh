#pragma once

#include "bench/gpu.hh"
#include "bench/progress_model.hh"

#include <benchmark/reporter.h>
#include <benchmark/state.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <iosfwd>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>

namespace msc::bench
{
    // Setup/report callbacks run outside timed loops. Only the interactive
    // worker writes until stop() joins it; no mutex is held across stream I/O.
    class Progress
    {
    public:
        Progress(std::ostream&, bool interactive);
        ~Progress();
        Progress(const Progress&) = delete;
        Progress& operator=(const Progress&) = delete;
        void start(std::size_t selected);
        void owned_stage(std::string_view);
        void case_started(const benchmark::State&);
        void
            cases_completed(std::span<const benchmark::BenchmarkReporter::Run>);
        void finish(bool successful = true);
        void add_metadata(Metadata&) const;

    private:
        using Clock = std::chrono::steady_clock;
        void refresh();
        void stop(const char* status);
        [[nodiscard]] std::string elapsed() const;
        [[nodiscard]] std::string line(std::string_view status = {}) const;

        std::ostream& output_;
        bool interactive_;
        Clock::time_point started_{};
        mutable std::mutex mutex_;
        std::condition_variable wake_;
        ProgressModel model_;
        std::string owned_stage_;
        bool case_changed_{};
        bool active_{};
        bool stopped_{};
        std::jthread worker_;
    };
} // namespace msc::bench
