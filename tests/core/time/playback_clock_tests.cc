#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <mystarceiling/core/time/playback_clock.hh>
#include <stdexcept>

namespace
{
    using msc::core::time::PlaybackClock;
    using msc::core::time::PlaybackInstant;
    using msc::core::time::PlaybackTimePoint;
    using std::chrono_literals::operator""ms;
    using std::chrono_literals::operator""s;
    using std::chrono_literals::operator""us;

    constexpr PlaybackTimePoint start{};
    constexpr PlaybackInstant initial{1s};
    constexpr PlaybackInstant first{-20s};
    constexpr PlaybackInstant last{20s};
} // namespace

TEST(PlaybackClockTest, FormatsPercentagesAsTrimmedMultipliers)
{
    using msc::core::time::format_playback_speed;
    EXPECT_EQ(format_playback_speed(100), "x1");
    EXPECT_EQ(format_playback_speed(376), "x3.76");
    EXPECT_EQ(format_playback_speed(1), "x0.01");
    EXPECT_EQ(format_playback_speed(95.238095), "x0.9524");
    EXPECT_EQ(format_playback_speed(105), "x1.05");
}

TEST(PlaybackClockTest, DefaultsToPausedAtRealTimeSpeed)
{
    PlaybackClock clock{initial, first, last, start};
    EXPECT_TRUE(clock.paused());
    EXPECT_FALSE(clock.reverse());
    EXPECT_EQ(clock.speed(), 100u);
    EXPECT_EQ(clock.sample(start + 5s), initial);

    clock.toggle_pause(start + 6s);
    EXPECT_FALSE(clock.paused());
    EXPECT_EQ(clock.sample(start + 6s), initial);
    EXPECT_EQ(clock.sample(start + 7s), initial + 1s);
    clock.toggle_pause(start + 7500ms);
    EXPECT_TRUE(clock.paused());
    EXPECT_EQ(clock.sample(start + 8s), initial + 1500ms);
}

TEST(PlaybackClockTest, KeepsFractionAtOnePercentAcrossSamplesAndPauses)
{
    PlaybackClock clock{initial, first, last, start, {false, 1}};
    for (auto elapsed = 1ms; elapsed < 50ms; elapsed += 1ms)
        EXPECT_EQ(clock.sample(start + elapsed), initial);

    clock.toggle_pause(start + 50ms);
    EXPECT_EQ(clock.sample(start + 1s), initial);
    clock.toggle_pause(start + 1s);
    EXPECT_EQ(clock.sample(start + 1049999us), initial);
    EXPECT_EQ(clock.sample(start + 1050ms), initial + 1ms);
    EXPECT_EQ(clock.sample(start + 1150ms), initial + 2ms);
}

TEST(PlaybackClockTest, RunsAtTenTimesSpeedAndReversesWithoutJumping)
{
    PlaybackClock clock{initial, first, last, start, {false, 1000}};
    EXPECT_EQ(clock.sample(start + 100ms), initial + 1s);
    clock.toggle_reverse(start + 150ms);
    EXPECT_TRUE(clock.reverse());
    EXPECT_FALSE(clock.paused());
    EXPECT_EQ(clock.speed(), 1000u);
    EXPECT_EQ(clock.sample(start + 150ms), initial + 1500ms);
    EXPECT_EQ(clock.sample(start + 250ms), initial + 500ms);
}

TEST(PlaybackClockTest, RateChangesApplyAfterAdvancingAtTheOldRate)
{
    PlaybackClock clock{initial, first, last, start, {false, 100}};
    clock.faster(start + 1s);
    EXPECT_EQ(clock.sample(start + 1s), initial + 1s);
    EXPECT_EQ(clock.speed(), 200u);
    clock.slower(start + 2s);
    EXPECT_EQ(clock.sample(start + 2s), initial + 3s);
    EXPECT_EQ(clock.speed(), 100u);

    clock.toggle_reverse(start + 3s);
    clock.faster(start + 4s);
    EXPECT_EQ(clock.sample(start + 4s), initial + 3s);
    clock.slower(start + 5s);
    EXPECT_EQ(clock.sample(start + 5s), initial + 1s);
    EXPECT_EQ(clock.sample(start + 6s), initial);
}

TEST(PlaybackClockTest, ReversalAndRateChangesPreserveTheSameFraction)
{
    PlaybackClock clock{initial, first, last, start, {false, 1}};
    clock.faster(start + 80ms); // +0.8 ms
    clock.toggle_reverse(start + 100ms); // +1.2 ms
    EXPECT_EQ(clock.sample(start + 110ms), initial + 1ms);
    EXPECT_EQ(clock.sample(start + 111ms), initial);
    clock.toggle_reverse(start + 120ms); // +0.8 ms
    EXPECT_EQ(clock.sample(start + 130ms), initial + 1ms);
}

TEST(PlaybackClockTest, PictureModeHoldsAndReleasesARunningClock)
{
    PlaybackClock clock{initial, first, last, start, {false, 1}};
    clock.set_picture_mode(true, start + 50ms);
    EXPECT_TRUE(clock.paused());
    EXPECT_EQ(clock.sample(start + 1s), initial);
    clock.set_picture_mode(false, start + 2s);
    EXPECT_FALSE(clock.paused());
    EXPECT_EQ(clock.sample(start + 2049ms), initial);
    EXPECT_EQ(clock.sample(start + 2050ms), initial + 1ms);
}

TEST(PlaybackClockTest, PictureModeKeepsManualPauseIndependent)
{
    PlaybackClock clock{initial, first, last, start};
    clock.set_picture_mode(true, start + 1s);
    clock.set_picture_mode(false, start + 2s);
    EXPECT_TRUE(clock.paused());
    clock.set_picture_mode(true, start + 3s);
    clock.toggle_pause(start + 4s);
    clock.faster(start + 5s);
    clock.toggle_reverse(start + 6s);
    EXPECT_TRUE(clock.paused());
    EXPECT_EQ(clock.sample(start + 7s), initial);
    clock.set_picture_mode(false, start + 8s);
    EXPECT_FALSE(clock.paused());
    EXPECT_EQ(clock.sample(start + 9s), initial - 2s);
}

TEST(PlaybackClockTest, WholePercentSpeedIsPositiveAndSaturates)
{
    PlaybackClock minimum{initial, first, last, start, {true, 0}};
    EXPECT_EQ(minimum.speed(), 1u);
    minimum.slower(start);
    EXPECT_EQ(minimum.speed(), 1u);
    minimum.faster(start);
    EXPECT_EQ(minimum.speed(), 2u);

    constexpr auto max_speed = std::numeric_limits<std::uint32_t>::max();
    PlaybackClock maximum{
        initial, first, last, start, {true, max_speed / 2 + 1}};
    maximum.faster(start);
    EXPECT_EQ(maximum.speed(), max_speed);
    maximum.faster(start);
    EXPECT_EQ(maximum.speed(), max_speed);
    maximum.slower(start);
    EXPECT_EQ(maximum.speed(), max_speed / 2);
}

TEST(PlaybackClockTest, ExactAndOvershotBoundsHoldUntilReversedAndUnpaused)
{
    PlaybackClock clock{
        initial, initial - 1s, initial + 1s, start, {false, 100}};
    EXPECT_EQ(clock.sample(start + 1s), initial + 1s);
    EXPECT_TRUE(clock.paused());
    clock.toggle_pause(start + 2s);
    EXPECT_TRUE(clock.paused());
    clock.toggle_reverse(start + 2s);
    EXPECT_TRUE(clock.paused());
    EXPECT_EQ(clock.sample(start + 3s), initial + 1s);
    clock.toggle_pause(start + 4s);
    EXPECT_EQ(clock.sample(start + 5s), initial);
    EXPECT_EQ(clock.sample(start + 7s), initial - 1s);
    EXPECT_TRUE(clock.paused());
    clock.toggle_pause(start + 8s);
    EXPECT_TRUE(clock.paused());
    clock.toggle_reverse(start + 8s);
    clock.toggle_pause(start + 9s);
    EXPECT_EQ(clock.sample(start + 9500ms), initial - 500ms);
}

TEST(PlaybackClockTest, ReverseKeepsRunningUntilTheExactLowerBound)
{
    PlaybackClock clock{initial, initial - 1ms, last, start, {false, 1}};
    clock.toggle_reverse(start);
    EXPECT_EQ(clock.sample(start + 1ms), initial - 1ms);
    EXPECT_FALSE(clock.paused());
    EXPECT_EQ(clock.sample(start + 100ms), initial - 1ms);
    EXPECT_TRUE(clock.paused());
}

TEST(PlaybackClockTest, ExtremeElapsedTimesAndSpeedsHoldAtBothBounds)
{
    constexpr auto max_speed = std::numeric_limits<std::uint32_t>::max();
    PlaybackClock clock{initial,
                        PlaybackInstant::min(),
                        PlaybackInstant::max(),
                        PlaybackTimePoint::min(),
                        {false, max_speed}};
    EXPECT_EQ(clock.sample(PlaybackTimePoint{}), PlaybackInstant::max());
    EXPECT_TRUE(clock.paused());
    clock.toggle_reverse(PlaybackTimePoint{});
    clock.toggle_pause(PlaybackTimePoint{});
    EXPECT_EQ(clock.sample(PlaybackTimePoint::max()), PlaybackInstant::min());
    EXPECT_TRUE(clock.paused());
}

TEST(PlaybackClockTest, InitialInstantIsBoundedAndIntervalMustBeOrdered)
{
    PlaybackClock below{first - 1ms, first, last, start};
    EXPECT_EQ(below.sample(start), first);
    PlaybackClock above{last + 1ms, first, last, start, {false, 100}};
    EXPECT_EQ(above.sample(start), last);
    EXPECT_TRUE(above.paused());
    PlaybackClock single{initial, initial, initial, start, {false, 100}};
    EXPECT_EQ(single.sample(start + 1s), initial);
    EXPECT_TRUE(single.paused());
    EXPECT_THROW((PlaybackClock{initial, last, first, start}),
                 std::invalid_argument);
}

TEST(PlaybackClockTest, ProgressiveTapsPreservePrecisionAtMinimumRate)
{
    using msc::core::time::RateHold;
    PlaybackClock clock{initial, first, last, start, {false, 1}};
    clock.tap_rate(RateHold::Slower, start);
    EXPECT_DOUBLE_EQ(clock.rate(), 1);
    clock.tap_rate(RateHold::Faster, start + 80ms);
    EXPECT_DOUBLE_EQ(clock.rate(), 1.05);
    EXPECT_EQ(clock.sample(start + 99ms), initial);
    EXPECT_EQ(clock.sample(start + 100ms), initial + 1ms);
    clock.toggle_reverse(start + 100ms);
    EXPECT_EQ(clock.sample(start + 102ms), initial);
    clock.tap_rate(RateHold::Slower, start + 102ms);
    EXPECT_DOUBLE_EQ(clock.rate(), 1);
}

TEST(PlaybackClockTest, ProgressiveHoldIntegratesAcrossCadencesAndReversal)
{
    using msc::core::time::RateHold;
    for (const auto direction : {RateHold::Faster, RateHold::Slower})
    {
        PlaybackClock fine{initial, first, last, start, {false, 100}};
        PlaybackClock coarse = fine;
        for (auto* clock : {&fine, &coarse})
        {
            clock->tap_rate(direction, start);
            clock->hold_rate(direction, start);
        }
        for (auto t = 7ms; t < 921ms; t += 7ms)
            fine.sample(start + t);
        fine.toggle_reverse(start + 921ms);
        coarse.toggle_reverse(start + 921ms);
        for (auto t = 953ms; t < 1679ms; t += 32ms)
            fine.sample(start + t);
        fine.hold_rate(RateHold::None, start + 1679ms);
        coarse.hold_rate(RateHold::None, start + 1679ms);
        EXPECT_DOUBLE_EQ(fine.rate(), coarse.rate());
        // Accumulation rounds to 1e-8 ms per interval. Any difference can
        // only shift the displayed instant across a whole-ms boundary.
        auto delta = fine.sample(start + 2s) - coarse.sample(start + 2s);
        EXPECT_LE(std::chrono::abs(delta), 1ms);
    }
}

TEST(PlaybackClockTest, ProgressiveHoldHasGraceAnalyticRampAndBound)
{
    using msc::core::time::RateHold;
    PlaybackClock clock{initial, first, last, start, {false, 100}};
    clock.tap_rate(RateHold::Faster, start);
    clock.hold_rate(RateHold::Faster, start);
    EXPECT_EQ(clock.sample(start + 150ms), initial + 157ms);
    EXPECT_DOUBLE_EQ(clock.rate(), 105);
    EXPECT_EQ(clock.sample(start + 1150ms), initial + 1557ms);
    EXPECT_DOUBLE_EQ(clock.rate(), 210);
    clock.hold_rate(RateHold::Slower, start + 1150ms);
    EXPECT_EQ(clock.sample(start + 1'000'000s), last);
    EXPECT_TRUE(clock.paused());
    EXPECT_DOUBLE_EQ(clock.rate(), 1);
}
