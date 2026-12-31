#pragma once

#include <ctime>

namespace msc::bench
{
    using StartupClockId = clockid_t;
    inline constexpr StartupClockId startup_wall_clock = CLOCK_MONOTONIC;
    inline constexpr StartupClockId startup_thread_clock =
        CLOCK_THREAD_CPUTIME_ID;
    using StartupClockRead = int (*)(StartupClockId, timespec*);

    // The injected read permits deterministic failure tests; no fallback clock.
    [[nodiscard]] timespec
    startup_clock_read(StartupClockId, StartupClockRead read = ::clock_gettime);
    // Reject malformed/reversed endpoints; zero is allowed only if requested.
    [[nodiscard]] double startup_elapsed(const timespec& begin,
                                         const timespec& end,
                                         bool require_positive);

    struct PackingTiming
    {
        double wall_seconds{};
        double thread_cpu_seconds{};
    };
    [[nodiscard]] PackingTiming packing_timing(const timespec& wall_begin,
                                               const timespec& thread_begin,
                                               const timespec& thread_end,
                                               const timespec& wall_end);

    struct SetupTiming
    {
        double return_seconds{};
        double completed_seconds{};
    };
    [[nodiscard]] SetupTiming setup_timing(const timespec& begin,
                                           const timespec& returned,
                                           const timespec& completed);
} // namespace msc::bench
