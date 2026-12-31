#include "appearance_trial_private.hh"
#include "bench/owned.hh"
#include "bench/owned_replay_private.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <limits>
#include <stdexcept>

namespace
{
    namespace bench = msc::bench;
}

TEST(BenchOwnedReplay,
     BudgetIncludesCoexistingDecodedInputAndSceneAndRejectsLimits)
{
    constexpr std::size_t count = 1000000;
    const auto minimum = count *
        (sizeof(msc::catalogue::CatalogueStar) +
         sizeof(msc::render::TrialStar));
    EXPECT_GE(bench::planned_owned_bytes(count), minimum);
    EXPECT_GT(bench::planned_owned_bytes(count + 1),
              bench::planned_owned_bytes(count));
    EXPECT_THROW((void)bench::planned_owned_bytes(0), std::runtime_error);
    EXPECT_THROW((void)bench::planned_owned_bytes(
                     std::numeric_limits<std::size_t>::max()),
                 std::runtime_error);
    EXPECT_THROW(
        (void)bench::planned_owned_bytes(
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) + 1),
        std::runtime_error);
}

TEST(BenchOwnedReplay,
     LedgerKeepsLogicalStorageCapacityAndDevicePayloadSeparate)
{
    const bench::OwnedFootprint footprint{100, 103, 37, 100, 41};
    const auto result = bench::owned_footprint_json(footprint, {}, 6832);
    const auto stride = msc::render::trial::instance_stride();
    EXPECT_EQ(result.at("catalogue_live_bytes"),
              100 * sizeof(msc::catalogue::CatalogueStar));
    EXPECT_EQ(result.at("catalogue_reserved_bytes"),
              103 * sizeof(msc::catalogue::CatalogueStar));
    EXPECT_EQ(result.at("catalogue_alignment_bytes"),
              alignof(msc::catalogue::CatalogueStar));
    EXPECT_EQ(result.at("scene_live_bytes"),
              37 * sizeof(msc::render::TrialStar));
    EXPECT_EQ(result.at("scene_reserved_bytes"),
              100 * sizeof(msc::render::TrialStar));
    EXPECT_EQ(result.at("scene_alignment_bytes"),
              alignof(msc::render::TrialStar));
    EXPECT_EQ(result.at("packed_host_reserved_bytes"), 41 * stride);
    EXPECT_EQ(result.at("upload_payload_bytes"), 37 * stride);
    EXPECT_EQ(result.at("attachment_payload_bytes"),
              1280 * 720 * 4 * sizeof(GLfloat));
    EXPECT_EQ(result.at("input_file_bytes"), 6832);
    const auto empty = bench::owned_footprint_json({1, 1, 0, 1, 0}, {}, 100);
    EXPECT_EQ(empty.at("scene_size"), 0);
    EXPECT_EQ(empty.at("scene_reserved_bytes"), sizeof(msc::render::TrialStar));
    EXPECT_EQ(empty.at("upload_payload_bytes"), 0);
}

TEST(BenchOwnedReplay,
     TimingRecordsIndependentOuterIntervalAndExactlySixteenRawFrames)
{
    bench::OwnedTiming timing{.012, .011, .034, .049, {}};
    for (std::size_t i = 0; i < timing.frames.size(); ++i)
        timing.frames[i] = .001 * static_cast<double>(i + 1);
    const auto result = bench::owned_timing_json(timing);
    EXPECT_DOUBLE_EQ(result.at("selection_wall_seconds"), .012);
    EXPECT_DOUBLE_EQ(result.at("selection_cpu_seconds"), .011);
    EXPECT_DOUBLE_EQ(result.at("render_prepare_first_frame_seconds"), .034);
    EXPECT_DOUBLE_EQ(result.at("selection_to_first_frame_seconds"), .049);
    EXPECT_NE(result.at("selection_to_first_frame_seconds").get<double>(),
              .012 + .034);
    EXPECT_EQ(result.at("warm_frame_seconds").size(), 16);
    EXPECT_DOUBLE_EQ(result.at("warm_frame_mean_seconds"), .0085);
    for (std::size_t i = 0; i < 16; ++i)
        EXPECT_DOUBLE_EQ(result.at("warm_frame_seconds")[i], timing.frames[i]);
}

TEST(BenchOwnedReplay,
     EffectiveSettingsContainDefaultsAndFrozenExposureForEveryClock)
{
    const auto result = bench::owned_settings_json({});
    EXPECT_EQ(result.at("width"), 1280);
    EXPECT_EQ(result.at("height"), 720);
    EXPECT_EQ(result.at("ray_count"), 4);
    EXPECT_DOUBLE_EQ(result.at("brightness"), 14);
    EXPECT_DOUBLE_EQ(result.at("twinkle").at("strength"), .12);
    EXPECT_EQ(result.at("warmup_frames"), 16);
    EXPECT_EQ(result.at("timed_frames"), 16);
    EXPECT_EQ(result.at("clocks").size(), 16);
    for (const auto& clock : result.at("clocks"))
        EXPECT_DOUBLE_EQ(clock.at("exposure_seconds"), 1.0 / 30);
    EXPECT_NE(result.at("clocks").front(), result.at("clocks").back());
}

TEST(BenchOwnedReplay, WrongRoleAndUnavailableInputFailBeforeContextCreation)
{
    EXPECT_THROW(
        (void)bench::run_owned_replay({bench::OwnedRole::fixture, 1, "unused"}),
        std::runtime_error);
    EXPECT_THROW(
        (void)bench::run_owned_replay({bench::OwnedRole::timing, 1,
                                       "/nonexistent/msc-owned-fixture.bin"}),
        std::runtime_error);
}
