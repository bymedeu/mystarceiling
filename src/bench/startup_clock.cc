#include "bench/startup_clock.hh"

#include <cerrno>
#include <cmath>
#include <ctime>
#include <stdexcept>
#include <string>

namespace msc::bench
{
    namespace
    {
        void valid_endpoint(const timespec& value)
        {
            if (value.tv_sec < 0 || value.tv_nsec < 0 ||
                value.tv_nsec >= 1000000000L)
                throw std::runtime_error("Invalid startup clock endpoint");
        }
    } // namespace

    timespec startup_clock_read(StartupClockId clock, StartupClockRead read)
    {
        if (!read)
            throw std::runtime_error("Startup clock reader is unavailable");
        timespec result{};
        if (read(clock, &result) != 0)
        {
            const auto code = errno;
            throw std::runtime_error(
                "Startup clock_gettime failed: clock=" + std::to_string(clock) +
                " errno=" + std::to_string(code));
        }
        valid_endpoint(result);
        return result;
    }

    double startup_elapsed(const timespec& begin, const timespec& end,
                           bool require_positive)
    {
        valid_endpoint(begin);
        valid_endpoint(end);
        if (end.tv_sec < begin.tv_sec ||
            (end.tv_sec == begin.tv_sec && end.tv_nsec < begin.tv_nsec))
            throw std::runtime_error("Startup clock endpoints reversed");
        auto whole_seconds = end.tv_sec - begin.tv_sec;
        auto nanoseconds = end.tv_nsec - begin.tv_nsec;
        if (nanoseconds < 0)
        {
            --whole_seconds;
            nanoseconds += 1000000000L;
        }
        const auto seconds = static_cast<double>(whole_seconds) +
            static_cast<double>(nanoseconds) * 1e-9;
        if (!std::isfinite(seconds) || (require_positive && seconds <= 0))
            throw std::runtime_error("Invalid startup elapsed duration");
        return seconds;
    }

    PackingTiming packing_timing(const timespec& wall_begin,
                                 const timespec& thread_begin,
                                 const timespec& thread_end,
                                 const timespec& wall_end)
    {
        return {startup_elapsed(wall_begin, wall_end, true),
                startup_elapsed(thread_begin, thread_end, false)};
    }

    SetupTiming setup_timing(const timespec& begin, const timespec& returned,
                             const timespec& completed)
    {
        (void)startup_elapsed(returned, completed, false);
        return {startup_elapsed(begin, returned, false),
                startup_elapsed(begin, completed, true)};
    }
} // namespace msc::bench
