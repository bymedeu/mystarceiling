#include "cli/view_output.hh"

#include <array>
#include <chrono>
#include <cstddef>
#include <gtest/gtest.h>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
    using msc::cli::ViewOutput;
    using msc::core::time::PlaybackTimePoint;
    using msc::render::PlaybackStatus;
    using std::chrono::milliseconds;
    using std::chrono::sys_days;
    using std::chrono::year;

    constexpr PlaybackTimePoint start{};
    constexpr PlaybackStatus initial{sys_days{year{2026} / 12 / 27}, false, 100,
                                     false, false};
    constexpr std::string_view full =
        "2026-12-27 00:00:00.000 UTC | running | speed: x1 forward | az 0.00° "
        "el 90.00° FOV 90.00°";
} // namespace

TEST(ViewOutput, InteractiveUpdatesOnlyAfterThrottleAndFinishesWithNewline)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 120u; }};
    output.report(initial, {}, start);
    auto later = initial;
    later.displayed += milliseconds{375};
    output.report(later, {}, start + milliseconds{249});
    EXPECT_EQ(
        stream.str(),
        "2026-12-27 00:00:00.000 UTC | running | speed: x1 forward | az 0.00° "
        "el 90.00° FOV 90.00°");
    output.report(later, {}, start + milliseconds{250});
    output.report(later, {}, start + milliseconds{700});
    output.finish();
    output.finish();
    EXPECT_EQ(
        stream.str(),
        "2026-12-27 00:00:00.000 UTC | running | speed: x1 forward | az 0.00° "
        "el 90.00° FOV 90.00°"
        "\r2026-12-27 00:00:00.375 UTC | running | speed: x1 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00°\n");
}

TEST(ViewOutput, InteractiveGroupsConsecutiveControlsAndKeepsLatestOnRefresh)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 120u; }};
    auto status = initial;
    for (auto speed : {200u, 400u, 800u})
    {
        status.speed = speed;
        output.report(status, {'Q', "faster"}, start);
    }
    status.displayed += milliseconds{2000};
    output.report(status, {}, start + milliseconds{250});
    status.speed = 400;
    output.report(status, {'J', "slower"}, start + milliseconds{260});
    status.speed = 800;
    output.report(status, {'Q', "faster"}, start + milliseconds{270});
    output.finish();
    EXPECT_EQ(
        stream.str(),
        "2026-12-27 00:00:00.000 UTC | running | speed: x2 forward | az 0.00° "
        "el 90.00° FOV 90.00° | Q faster"
        "\r2026-12-27 00:00:00.000 UTC | running | speed: x4 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00° | Q faster (x2)"
        "\r2026-12-27 00:00:00.000 UTC | running | speed: x8 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00° | Q faster (x3)"
        "\r2026-12-27 00:00:02.000 UTC | running | speed: x8 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00° | Q faster (x3)"
        "\r2026-12-27 00:00:02.000 UTC | running | speed: x4 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00° | J slower     "
        "\r2026-12-27 00:00:02.000 UTC | running | speed: x8 forward | az "
        "0.00° "
        "el 90.00° FOV 90.00° | Q faster\n");
}

TEST(ViewOutput, RedirectedOutputOnlyPrintsExplicitControls)
{
    std::ostringstream stream;
    ViewOutput output{stream};
    output.report(initial, {}, start);
    auto status = initial;
    status.paused = true;
    status.picture = true;
    status.reverse = true;
    output.report(status, {' ', "picture"}, start);
    output.report(status, {' ', "picture"}, start + milliseconds{100});
    output.report(status, {}, start + milliseconds{500});
    status.speed = 376;
    output.report(status, {0x1b, "close"}, start + milliseconds{600});
    output.finish();
    EXPECT_EQ(
        stream.str(),
        "2026-12-27 00:00:00.000 UTC | picture | paused | speed: x1 reverse | "
        "az 0.00° el 90.00° FOV 90.00° | "
        "Space picture\n"
        "2026-12-27 00:00:00.000 UTC | picture | paused | speed: x1 "
        "reverse | az 0.00° el 90.00° FOV 90.00° | Space picture\n"
        "2026-12-27 00:00:00.000 UTC | picture | paused | speed: x3.76 reverse "
        "| "
        "az 0.00° el 90.00° FOV 90.00° | "
        "Escape close\n");
}

TEST(ViewOutput, FitsEightyColumnsWithGroupedFeedback)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 80u; }};
    auto status = initial;
    status.speed = 376;
    output.report(status, {'Q', "faster"}, start);
    output.report(status, {'Q', "faster"}, start);
    output.finish();
    EXPECT_EQ(stream.str(),
              "2026-12-27 00:00:00.000 UTC | x3.76 | az 0.00° el 90.00° "
              "FOV 90.00° | Q faster\r"
              "00:00:00 UTC | x3.76 | az 0.00° el 90.00° FOV 90.00° | "
              "Q faster (x2)          \n");
}

TEST(ViewOutput, FitsSixtyColumnsWithLiveUtcAndShortGroupedFeedback)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 60u; }};
    auto status = initial;
    output.report(status, {'Q', "faster"}, start);
    output.report(status, {'Q', "faster"}, start);
    status.displayed += milliseconds{1000};
    output.report(status, {}, start + milliseconds{250});
    output.finish();
    EXPECT_EQ(stream.str(),
              "00:00:00 UTC | x1 | az 0.00° el 90.00° FOV 90.00° | Q\r"
              "00:00:00 UTC | x1 | az 0.00° el 90.00° FOV 90.00° | Q (x2)\r"
              "00:00:01 UTC | x1 | az 0.00° el 90.00° FOV 90.00° | Q (x2)\n");
}

TEST(ViewOutput, FitsShrinkingWidthAndRestoresFieldsAfterGrowth)
{
    std::ostringstream stream;
    constexpr std::array<std::size_t, 7> widths{90, 60, 30, 10, 5, 1, 90};
    ViewOutput output{stream, [&widths, index = std::size_t{0}]() mutable
                      { return widths.at(index++); }};
    output.report(initial, {}, start);
    output.report(initial, {}, start + milliseconds{250});
    output.report(initial, {}, start + milliseconds{500});
    output.report(initial, {}, start + milliseconds{750});
    output.report(initial, {}, start + milliseconds{1000});
    output.report(initial, {}, start + milliseconds{1250});
    output.report(initial, {}, start + milliseconds{1500});
    output.finish();
    EXPECT_EQ(stream.str(),
              std::string{full} +
                  "\r00:00:00 UTC | x1 | az 0.00° el 90.00° FOV 90.00°\x1b[K"
                  "\raz 0.00° el 90.00° FOV 90.00°\x1b[K"
                  "\rspeed: x1\x1b[K\rspee\x1b[K\r\x1b[K\r" +
                  std::string{full} + "\x1b[K\n");
}

TEST(ViewOutput, ErasesTrailingCellsWhenFeedbackMakesTheFullRowTooLong)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 90u; }};
    output.report(initial, {}, start);
    output.report(initial, {'Q', "faster"}, start);
    output.finish();
    constexpr std::string_view compact =
        "2026-12-27 00:00:00.000 UTC | x1 | az 0.00° el 90.00° FOV 90.00° | "
        "Q faster";
    EXPECT_EQ(stream.str(),
              std::string{full} + '\r' + std::string{compact} +
                  std::string(89 - (compact.size() - 3), ' ') + '\n');
}

TEST(ViewOutput, KeepsCompleteGroupedFeedbackOnNarrowRows)
{
    std::ostringstream stream;
    ViewOutput output{stream, [] { return 15u; }};
    output.report(initial, {'Q', "faster"}, start);
    output.report(initial, {'Q', "faster"}, start);
    output.finish();
    EXPECT_EQ(stream.str(), "Q faster\rQ faster (x2)\n");
}
