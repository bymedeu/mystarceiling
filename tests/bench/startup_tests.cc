#include "bench/startup.hh"
#include "bench/startup_clock.hh"

#include "appearance_trial_instances.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cerrno>
#include <cstddef>
#include <ctime>
#include <limits>
#include <stdexcept>

namespace
{
    namespace bench = msc::bench;
    using msc::render::TrialStar;
    using msc::render::trial::Instance;

    struct ClockProbe
    {
        bench::StartupClockId requested{};
        timespec endpoint{42, 123456789};
        int calls{};
        int result{};
    };

    ClockProbe probe;

    int read_clock(bench::StartupClockId clock, timespec* endpoint)
    {
        probe.requested = clock;
        ++probe.calls;
        *endpoint = probe.endpoint;
        errno = EIO;
        return probe.result;
    }
} // namespace

TEST(BenchStartup, ClockReadUsesExactlyTheRequestedClockAndNoFallback)
{
    probe = {};
    const auto value =
        bench::startup_clock_read(bench::startup_thread_clock, read_clock);
    EXPECT_EQ(value.tv_sec, 42);
    EXPECT_EQ(value.tv_nsec, 123456789);
    EXPECT_EQ(probe.requested, bench::startup_thread_clock);
    EXPECT_EQ(probe.calls, 1);
    probe.result = -1;
    EXPECT_THROW(
        (void)bench::startup_clock_read(bench::startup_wall_clock, read_clock),
        std::runtime_error);
    EXPECT_EQ(probe.requested, bench::startup_wall_clock);
    EXPECT_EQ(probe.calls, 2);
    EXPECT_THROW(
        (void)bench::startup_clock_read(bench::startup_wall_clock, nullptr),
        std::runtime_error);
    EXPECT_EQ(probe.calls, 2);
}

TEST(BenchStartup, RejectsMalformedClockReadsAndEitherMalformedEndpoint)
{
    const timespec valid{1, 0};
    const std::array invalid{timespec{-1, 0}, timespec{0, -1},
                             timespec{0, 1000000000L}};
    for (const auto endpoint : invalid)
    {
        probe = {};
        probe.endpoint = endpoint;
        EXPECT_THROW((void)bench::startup_clock_read(bench::startup_wall_clock,
                                                     read_clock),
                     std::runtime_error);
        EXPECT_EQ(probe.calls, 1);
        EXPECT_THROW((void)bench::startup_elapsed(endpoint, valid, false),
                     std::runtime_error);
        EXPECT_THROW((void)bench::startup_elapsed(valid, endpoint, false),
                     std::runtime_error);
    }
}

TEST(BenchStartup, ElapsedHandlesBorrowAndRejectsReversedSecondsOrNanoseconds)
{
    EXPECT_DOUBLE_EQ(
        bench::startup_elapsed({4, 875000000}, {6, 125000000}, true), 1.25);
    EXPECT_DOUBLE_EQ(bench::startup_elapsed({4, 7}, {4, 7}, false), 0);
    EXPECT_THROW((void)bench::startup_elapsed({4, 7}, {4, 7}, true),
                 std::runtime_error);
    EXPECT_THROW((void)bench::startup_elapsed({5, 0}, {4, 999999999}, false),
                 std::runtime_error);
    EXPECT_THROW((void)bench::startup_elapsed({4, 8}, {4, 7}, false),
                 std::runtime_error);
}

TEST(BenchStartup, PreservesNanosecondDifferencesAcrossLargeEpochRollover)
{
    const auto epoch = std::numeric_limits<time_t>::max();
    EXPECT_DOUBLE_EQ(bench::startup_elapsed({epoch, 100}, {epoch, 101}, true),
                     1e-9);
    // Nanoseconds are exact integer endpoints. Subtract before conversion;
    // a one-second borrow must not cancel away precision in a 1 ns interval.
    EXPECT_NEAR(
        bench::startup_elapsed({epoch - 1, 999999999}, {epoch, 0}, true), 1e-9,
        1e-24);
}

TEST(BenchStartup, PackingKeepsClockDomainsSeparateAndRetainsZeroThreadCpu)
{
    const auto measured = bench::packing_timing(
        {10, 0}, {900, 0}, {900, 125000000}, {10, 500000000});
    EXPECT_DOUBLE_EQ(measured.wall_seconds, .5);
    EXPECT_DOUBLE_EQ(measured.thread_cpu_seconds, .125);
    const auto zero =
        bench::packing_timing({10, 0}, {900, 1}, {900, 1}, {10, 1});
    EXPECT_DOUBLE_EQ(zero.wall_seconds, 1e-9);
    EXPECT_DOUBLE_EQ(zero.thread_cpu_seconds, 0);
    EXPECT_THROW(
        (void)bench::packing_timing({10, 0}, {900, 1}, {900, 0}, {10, 1}),
        std::runtime_error);
    EXPECT_THROW(
        (void)bench::packing_timing({10, 0}, {900, 0}, {900, 1}, {10, 0}),
        std::runtime_error);
}

TEST(BenchStartup, SetupIntervalsOverlapAndAllowZeroReturnButNotZeroCompletion)
{
    const auto measured =
        bench::setup_timing({2, 0}, {2, 250000000}, {2, 750000000});
    EXPECT_DOUBLE_EQ(measured.return_seconds, .25);
    EXPECT_DOUBLE_EQ(measured.completed_seconds, .75);
    const auto zero_return = bench::setup_timing({2, 0}, {2, 0}, {2, 1});
    EXPECT_DOUBLE_EQ(zero_return.return_seconds, 0);
    EXPECT_DOUBLE_EQ(zero_return.completed_seconds, 1e-9);
    const auto same_end = bench::setup_timing({2, 0}, {2, 1}, {2, 1});
    EXPECT_EQ(same_end.return_seconds, same_end.completed_seconds);
    EXPECT_THROW((void)bench::setup_timing({2, 1}, {2, 0}, {2, 2}),
                 std::runtime_error);
    EXPECT_THROW((void)bench::setup_timing({2, 0}, {2, 2}, {2, 1}),
                 std::runtime_error);
    EXPECT_THROW((void)bench::setup_timing({2, 0}, {2, 0}, {2, 0}),
                 std::runtime_error);
}

TEST(BenchStartup, PlanCoversConcurrentInputsOutputsGlPayloadAndBoundedReadback)
{
    constexpr std::size_t count = 64;
    constexpr auto fixture = count * sizeof(TrialStar);
    constexpr auto cpu_output = count * sizeof(Instance);
    constexpr auto gl_payload = count * sizeof(Instance);
    constexpr auto readback = 128 * sizeof(Instance);
    EXPECT_EQ(bench::startup_validation_records, 128);
    EXPECT_EQ(bench::planned_startup_bytes(count),
              fixture + cpu_output + gl_payload + readback);
    EXPECT_EQ(bench::planned_startup_bytes(count + 1) -
                  bench::planned_startup_bytes(count),
              sizeof(TrialStar) + 2 * sizeof(Instance));
    EXPECT_EQ(bench::planned_startup_bytes(1),
              sizeof(TrialStar) + 2 * sizeof(Instance) + readback);
}

TEST(BenchStartup, PlanRejectsEmptyAndOverLimitCountsWithoutAllocating)
{
    const auto maximum =
        static_cast<std::size_t>(std::numeric_limits<GLsizei>::max());
    EXPECT_THROW((void)bench::planned_startup_bytes(0), std::runtime_error);
    EXPECT_THROW((void)bench::planned_startup_bytes(maximum + 1),
                 std::runtime_error);
    EXPECT_THROW((void)bench::planned_startup_bytes(
                     std::numeric_limits<std::size_t>::max()),
                 std::runtime_error);
    // On the supported 64-bit platform the exact GLsizei limit is legal;
    // this exercises planning only, with no huge fixture allocation.
    if constexpr (sizeof(std::size_t) >= 8)
    {
        EXPECT_GT(bench::planned_startup_bytes(maximum),
                  bench::planned_startup_bytes(64));
    }
}
