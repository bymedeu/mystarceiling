#include "bench/progress.hh"

#include "bench/gpu.hh"

#include <benchmark/reporter.h>
#include <benchmark/state.h>

#include <chrono>
#include <cstddef>
#include <iomanip>
#include <ios>
#include <mutex>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

namespace msc::bench
{
    Progress::Progress(std::ostream& output, bool interactive) :
        output_{output}, interactive_{interactive}
    {}

    void Progress::start(std::size_t selected)
    {
        if (active_ || selected == 0)
            return;
        model_.select(selected);
        active_ = true;
        started_ = Clock::now();
        if (interactive_)
            output_ << "\r\033[2K" << line() << std::flush;
        else
            output_ << "MSC benchmark started: " << line() << '\n'
                    << std::flush;
        if (interactive_)
            worker_ = std::jthread{[this] { refresh(); }};
    }

    Progress::~Progress()
    {
        stop("stopped");
    }

    std::string Progress::elapsed() const
    {
        const auto seconds =
            std::chrono::duration<double>(Clock::now() - started_).count();
        std::ostringstream result;
        result << std::fixed << std::setprecision(1) << seconds << 's';
        return result.str();
    }

    std::string Progress::line(std::string_view status) const
    {
        std::string counter, current;
        {
            const std::lock_guard lock{mutex_};
            counter = model_.counter();
            current = status.empty() ? model_.current() : std::string{status};
            if (status.empty() && !owned_stage_.empty())
                current += " | " + owned_stage_;
        }
        return "MSC " + counter + ' ' + elapsed() + " | " + current;
    }

    void Progress::case_started(const benchmark::State& state)
    {
        auto name = state.name();
        for (std::size_t i = 0; i < state.range_size(); ++i)
            name += '/' + std::to_string(state.range(static_cast<int>(i)));
        if (state.threads() != 1)
            name += "/threads:" + std::to_string(state.threads());
        {
            const std::lock_guard lock{mutex_};
            if (!active_ || stopped_)
                return;
            owned_stage_.clear();
            case_changed_ = model_.start(name) || case_changed_;
        }
        wake_.notify_one();
    }

    void Progress::owned_stage(std::string_view name)
    {
        {
            const std::lock_guard lock{mutex_};
            if (!active_ || stopped_)
                return;
            owned_stage_ = name;
            case_changed_ = true;
        }
        wake_.notify_one();
    }

    void Progress::cases_completed(
        std::span<const benchmark::BenchmarkReporter::Run> runs)
    {
        const std::lock_guard lock{mutex_};
        for (const auto& run : runs)
            if (run.run_type == benchmark::BenchmarkReporter::Run::RT_Iteration)
                model_.complete(run.run_name.str());
    }

    void Progress::refresh()
    {
        std::unique_lock lock{mutex_};
        while (true)
        {
            wake_.wait_for(lock, std::chrono::milliseconds{250},
                           [this] { return stopped_ || case_changed_; });
            if (stopped_)
                return;
            case_changed_ = false;
            lock.unlock();
            const auto text = line();
            output_ << "\r\033[2K" << text << std::flush;
            lock.lock();
        }
    }

    void Progress::stop(const char* status)
    {
        {
            const std::lock_guard lock{mutex_};
            if (!active_ || stopped_)
                return;
            stopped_ = true;
        }
        wake_.notify_all();
        if (worker_.joinable())
            worker_.join();
        if (interactive_)
            output_ << "\r\033[2K";
        if (interactive_)
            output_ << line(status) << '\n' << std::flush;
        else
            output_ << "MSC benchmark " << status << ": " << line(status)
                    << '\n'
                    << std::flush;
    }

    void Progress::finish(bool successful)
    {
        bool complete{};
        {
            const std::lock_guard lock{mutex_};
            complete = successful && model_.done() == model_.total();
        }
        stop(complete ? "completed" : "stopped");
    }

    void Progress::add_metadata(Metadata& metadata) const
    {
        const std::lock_guard lock{mutex_};
        metadata["msc_progress_mode"] =
            interactive_ ? "interactive_timer" : "bounded_messages";
        metadata["msc_progress_live_reporting"] =
            interactive_ && active_ ? "true" : "false";
        metadata["msc_progress_refresh_interval_seconds"] =
            interactive_ && active_ ? "0.25" : "0";
        metadata["msc_case_counter_version"] = "1";
        metadata["msc_case_counter_total"] = std::to_string(model_.total());
        metadata["msc_case_counter_started"] = std::to_string(model_.started());
        metadata["msc_case_counter_done"] = std::to_string(model_.done());
        metadata["msc_case_counter_numbering"] =
            "Persistent ordinal on first distinct Setup (all range arguments "
            "and thread count); may revisit earlier ordinals when interleaved. "
            "Total is native filtered selection; done deduplicates native "
            "iteration identities after all repetitions, including failures; "
            "aggregates ignored. Processed does not mean passed.";
        metadata["msc_progress_scope"] =
            "Monotonic measurement invocation wall time includes setup, "
            "warmup and calibration, not selection. No native repetition/ETA "
            "claim. "
            "Owned stages identify fixture, timing or separate memory replay "
            "without a native position. "
            "Interactive periodic reporting can perturb measurements; bounded "
            "messages have no background thread.";
    }
} // namespace msc::bench
