#include "bench/render_workloads.hh"

#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/workload.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{
    using msc::bench::RenderCondition;
    using msc::core::maths::Vector3;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;

    void expect_attributes(const TrialStar& actual, const TrialStar& expected)
    {
        EXPECT_EQ(actual.magnitude, expected.magnitude);
        EXPECT_EQ(actual.colour, expected.colour);
        EXPECT_EQ(actual.animation_key.low, expected.animation_key.low);
        EXPECT_EQ(actual.animation_key.high, expected.animation_key.high);
        EXPECT_EQ(actual.enu.z(), expected.enu.z());
    }

    void expect_star(const TrialStar& actual, const TrialStar& expected)
    {
        expect_attributes(actual, expected);
        EXPECT_EQ(actual.enu.x(), expected.enu.x());
        EXPECT_EQ(actual.enu.y(), expected.enu.y());
    }

    double norm_squared(const Vector3& v)
    {
        return v.x() * v.x() + v.y() * v.y() + v.z() * v.z();
    }

    void expect_geometry(const TrialStar& actual, const TrialStar& expected)
    {
        // Bounded unit-vector products and trig/hypot allow accumulated double
        // roundoff. No float upload occurs in these fixture transformations.
        constexpr auto tolerance = 32 * std::numeric_limits<double>::epsilon();
        EXPECT_NEAR(norm_squared(actual.enu), norm_squared(expected.enu),
                    tolerance);
        const auto radius = std::hypot(expected.enu.x(), expected.enu.y());
        EXPECT_NEAR(std::hypot(actual.enu.x(), actual.enu.y()), radius,
                    tolerance);
        if (expected.enu.z() > 0)
        {
            const auto before = 360 * radius / expected.enu.z();
            const auto after = 360 *
                std::hypot(actual.enu.x(), actual.enu.y()) / actual.enu.z();
            EXPECT_NEAR(before, after, tolerance * std::max(1.0, before));
        }
    }

    TrialSettings distinct_settings(RenderCondition condition)
    {
        auto settings = msc::bench::render_condition_settings(condition);
        settings.brightness = 21;
        settings.limiting_magnitude = 3.25;
        settings.core_width = .7;
        settings.halo_width = 2;
        settings.halo_fraction = .1;
        settings.ray_fraction = .2;
        settings.ray_length = 3;
        settings.ray_width = .3;
        settings.support_sigma = 5;
        settings.twinkle.strength = .35;
        settings.twinkle.zenith_fraction = .5;
        settings.twinkle.colour_delay = .01;
        settings.picture_mode = true;
        return settings;
    }

    void expect_common_settings(const TrialSettings& settings)
    {
        const TrialSettings reference;
        EXPECT_EQ(settings.brightness, reference.brightness);
        EXPECT_EQ(settings.core_width, reference.core_width);
        EXPECT_EQ(settings.halo_width, reference.halo_width);
        EXPECT_EQ(settings.halo_fraction, reference.halo_fraction);
        EXPECT_EQ(settings.ray_fraction, reference.ray_fraction);
        EXPECT_EQ(settings.ray_length, reference.ray_length);
        EXPECT_EQ(settings.ray_width, reference.ray_width);
        EXPECT_EQ(settings.support_sigma, reference.support_sigma);
        EXPECT_EQ(settings.ray_count, reference.ray_count);
        EXPECT_EQ(settings.picture_mode, reference.picture_mode);
        EXPECT_EQ(settings.twinkle.strength, reference.twinkle.strength);
        EXPECT_EQ(settings.twinkle.zenith_fraction,
                  reference.twinkle.zenith_fraction);
        EXPECT_EQ(settings.twinkle.colour_delay,
                  reference.twinkle.colour_delay);
    }
} // namespace

TEST(BenchRenderWorkloads, ThreeStableIdentitiesChangeOnlyApprovedSettings)
{
    const std::array expected{
        std::string_view{"gpu/render_workloads/render_passes/concentrated"},
        std::string_view{"gpu/render_workloads/render_passes/limitingmag2.5"},
        std::string_view{"gpu/render_workloads/render_passes/resolution"}};
    const auto conditions = msc::bench::render_conditions();
    ASSERT_EQ(conditions.size(), 3);
    for (std::size_t i = 0; i < conditions.size(); ++i)
    {
        EXPECT_EQ(static_cast<int>(conditions[i]), i + 1);
        EXPECT_EQ(msc::bench::render_condition_family(conditions[i]),
                  expected[i]);
        const auto settings =
            msc::bench::render_condition_settings(conditions[i]);
        EXPECT_TRUE(msc::render::valid_trial_settings(settings));
        expect_common_settings(settings);
        EXPECT_EQ(settings.limiting_magnitude, i == 1 ? 2.5 : 6);
        EXPECT_EQ(settings.width, i == 2 ? 1920 : 1280);
        EXPECT_EQ(settings.height, i == 2 ? 1080 : 720);
    }
}

TEST(BenchRenderWorkloads,
     DeterministicBaseSeedCountOrderAndPrefixesAreRetained)
{
    const auto base = msc::bench::render_fixture(257);
    for (const auto condition : msc::bench::render_conditions())
    {
        const auto small = msc::bench::render_condition_fixture(257, condition);
        const auto large =
            msc::bench::render_condition_fixture(1024, condition);
        const auto again = msc::bench::render_condition_fixture(257, condition);
        ASSERT_EQ(small.size(), base.size());
        ASSERT_EQ(large.size(), 1024);
        for (std::size_t i = 0; i < small.size(); ++i)
        {
            expect_star(small[i], large[i]);
            expect_star(small[i], again[i]);
            expect_attributes(small[i], base[i]);
            if (condition != RenderCondition::concentrated)
                expect_star(small[i], base[i]);
        }
    }
}

TEST(BenchRenderWorkloads, ConcentrationPreservesGeometryEligibilityAndTwinkle)
{
    const auto base = msc::bench::render_fixture(4096);
    const auto changed = msc::bench::render_condition_fixture(
        4096, RenderCondition::concentrated);
    const TrialSettings settings;
    const auto frame =
        msc::core::appearance::scintillation_frame(101, 1.0 / 30);
    std::size_t moved{};
    for (std::size_t i = 0; i < base.size(); ++i)
    {
        expect_attributes(changed[i], base[i]);
        expect_geometry(changed[i], base[i]);
        EXPECT_EQ(msc::core::appearance::sample_twinkle(
                      changed[i].animation_key, frame, changed[i].enu.z()),
                  msc::core::appearance::sample_twinkle(
                      base[i].animation_key, frame, base[i].enu.z()));
        moved += changed[i].enu.x() != base[i].enu.x();
    }
    EXPECT_GT(moved, 0);
    EXPECT_LT(moved, base.size());
    const auto before = msc::bench::scene_counts(base, settings);
    const auto after = msc::bench::scene_counts(changed, settings);
    EXPECT_EQ(before.submitted, after.submitted);
    EXPECT_EQ(before.above_horizon, after.above_horizon);
    EXPECT_EQ(before.magnitude_eligible, after.magnitude_eligible);
    EXPECT_EQ(before.geometric_candidates, after.geometric_candidates);
}

TEST(BenchRenderWorkloads, ConcentrationIncludesBoundaryAndIgnoresMagnitude)
{
    std::vector<TrialStar> stars{{{0, -.5, 1}, 8, {11, 22, 33}, {44, 55}},
                                 {{0, -std::nextafter(.5, 1.0), 1}, -1, {}, {}},
                                 {{0, -.1, 0}, 0, {}, {}},
                                 {{0, -.1, -1}, 0, {}, {}},
                                 {{0, 0, 1}, 0, {}, {}}};
    const auto original = stars;
    msc::bench::apply_render_condition(stars, RenderCondition::concentrated,
                                       {});
    const auto angle = 3 * std::numbers::pi / 64; // 270 degrees / 32.
    EXPECT_NEAR(stars[0].enu.x(), .5 * std::cos(angle),
                4 * std::numeric_limits<double>::epsilon());
    EXPECT_NEAR(stars[0].enu.y(), .5 * std::sin(angle),
                4 * std::numeric_limits<double>::epsilon());
    expect_attributes(stars[0], original[0]);
    for (std::size_t i = 1; i < stars.size(); ++i)
        expect_star(stars[i], original[i]);
}

TEST(BenchRenderWorkloads, ConcentratedEligibleFootprintsStayInsideViewport)
{
    const auto stars = msc::bench::render_condition_fixture(
        4096, RenderCondition::concentrated);
    const TrialSettings settings;
    // Same production support formula, including pixel variance; verify margin
    // against viewport bounds independently of centre-density tile counts.
    const auto support = settings.support_sigma *
        std::sqrt(settings.ray_length * settings.ray_length + 1.0 / 12);
    std::size_t checked{};
    for (const auto& star : stars)
    {
        const auto r = std::hypot(star.enu.x(), star.enu.y());
        if (star.enu.z() <= 0 || r > .5 * star.enu.z())
            continue;
        const auto x = settings.height * star.enu.x() / (2 * star.enu.z());
        const auto y = settings.height * star.enu.y() / (2 * star.enu.z());
        EXPECT_LE(std::abs(x) + support, settings.width / 2.0);
        EXPECT_LE(std::abs(y) + support, settings.height / 2.0);
        EXPECT_GE(std::atan2(star.enu.y(), star.enu.x()), 0);
        EXPECT_LE(std::atan2(star.enu.y(), star.enu.x()),
                  std::numbers::pi / 16);
        ++checked;
    }
    EXPECT_GT(checked, 0);
}

TEST(BenchRenderWorkloads, MagnitudeCutoffIsInclusiveAndStillSubmitsAllRecords)
{
    const std::array<TrialStar, 5> stars{
        {{{0, 0, 1}, 2.5, {}, {}},
         {{0, 0, 1}, std::nextafter(2.5, 3.0), {}, {}},
         {{0, 0, 1}, -1, {}, {}},
         {{0, 0, -1}, 2, {}, {}},
         {{1, 0, .001}, 2, {}, {}}}};
    const auto settings = msc::bench::render_condition_settings(
        RenderCondition::limiting_magnitude);
    const auto counts = msc::bench::scene_counts(stars, settings);
    const auto density = msc::bench::centre_density(stars, settings);
    EXPECT_EQ(counts.submitted, 5);
    EXPECT_EQ(counts.above_horizon, 4);
    EXPECT_EQ(counts.magnitude_eligible, 4);
    EXPECT_EQ(counts.geometric_candidates, 2);
    EXPECT_EQ(density.joint_eligible, 3);
    EXPECT_EQ(density.counted_centres, 2);
    EXPECT_EQ(density.peak_occupancy, 2);
}

TEST(BenchRenderWorkloads,
     ResolutionChangesProjectionAndBinsWithoutChangingStars)
{
    const std::array<TrialStar, 1> stars{{{{.1, 0, 1}, 0, {}, {}}}};
    const auto low = msc::bench::centre_density(stars, {});
    const auto high = msc::bench::centre_density(
        stars,
        msc::bench::render_condition_settings(RenderCondition::resolution));
    EXPECT_EQ(low.tile_columns, 32);
    EXPECT_EQ(low.tile_rows, 18);
    EXPECT_EQ(high.tile_columns, 48);
    EXPECT_EQ(high.tile_rows, 27);
    EXPECT_EQ(low.joint_eligible, high.joint_eligible);
    EXPECT_EQ(low.counted_centres, high.counted_centres);
    EXPECT_EQ(high.peak_occupancy, 1);
}

TEST(BenchRenderWorkloads, DensityCountsCentresAndUsesHalfOpenViewportAndTiles)
{
    TrialSettings settings;
    settings.width = settings.height = 80;
    const std::array<TrialStar, 9> stars{{{{-1, -1, 1}, 6, {}, {}},
                                          {{0, -1, 1}, 6, {}, {}},
                                          {{0, 0, 1}, 6, {}, {}},
                                          {{1, 0, 1}, 6, {}, {}},
                                          {{0, 1, 1}, 6, {}, {}},
                                          {{-1.01, 0, 1}, 6, {}, {}},
                                          {{0, -1.01, 1}, 6, {}, {}},
                                          {{0, 0, -1}, 0, {}, {}},
                                          {{0, 0, 1}, 7, {}, {}}}};
    const auto density = msc::bench::centre_density(stars, settings);
    EXPECT_EQ(density.joint_eligible, 7);
    EXPECT_EQ(density.counted_centres, 3);
    EXPECT_EQ(density.peak_occupancy,
              1); // Internal boundaries enter upper bins.
    EXPECT_EQ(density.tile_columns, 2);
    EXPECT_EQ(density.tile_rows, 2);
    const auto counts = msc::bench::scene_counts(stars, settings);
    EXPECT_GT(counts.geometric_candidates, density.counted_centres);
}

TEST(BenchRenderWorkloads, DensityRetainsPartialEdgeTilesAndEmptyInputs)
{
    TrialSettings settings;
    settings.width = 81;
    settings.height = 65;
    const std::array<TrialStar, 2> stars{
        {{{80.0 / 65, 64.0 / 65, 1}, 0, {}, {}},
         {{80.0 / 65, 64.0 / 65, 1}, 0, {}, {}}}};
    const auto density = msc::bench::centre_density(stars, settings);
    EXPECT_EQ(density.tile_columns, 3);
    EXPECT_EQ(density.tile_rows, 2);
    EXPECT_EQ(density.counted_centres, 2);
    EXPECT_EQ(density.peak_occupancy, 2);
    const auto empty = msc::bench::centre_density({}, settings);
    EXPECT_EQ(empty.joint_eligible, 0);
    EXPECT_EQ(empty.counted_centres, 0);
    EXPECT_EQ(empty.peak_occupancy, 0);
    EXPECT_EQ(empty.tile_columns, 3);
    EXPECT_EQ(empty.tile_rows, 2);
}

TEST(BenchRenderWorkloads,
     DiagnosticReportsConcentrationWithoutClaimingOverdraw)
{
    const auto base = msc::bench::render_fixture(8192);
    const auto concentrated = msc::bench::render_condition_fixture(
        8192, RenderCondition::concentrated);
    const auto before = msc::bench::centre_density(base, {});
    const auto after = msc::bench::centre_density(concentrated, {});
    EXPECT_EQ(before.joint_eligible, after.joint_eligible);
    EXPECT_EQ(before.counted_centres, after.counted_centres);
    EXPECT_GT(after.peak_occupancy, before.peak_occupancy);
    EXPECT_LE(after.peak_occupancy, after.counted_centres);
    const auto counters = msc::bench::render_condition_counters(
        RenderCondition::concentrated, {}, after);
    EXPECT_EQ(counters.at("joint_eligible_stars"), after.joint_eligible);
    EXPECT_EQ(counters.at("projected_centres_counted"), after.counted_centres);
    EXPECT_EQ(counters.at("projected_centres_peak_tile_occupancy"),
              after.peak_occupancy);
    EXPECT_EQ(counters.at("projected_centres_tile_size_pixels"), 40);
    EXPECT_EQ(counters.at("projected_centres_tile_columns"), 32);
    EXPECT_EQ(counters.at("projected_centres_tile_rows"), 18);
    EXPECT_FALSE(counters.contains("fragments"));
    EXPECT_FALSE(counters.contains("cpu_submission_seconds_per_frame"));
}

TEST(BenchRenderWorkloads,
     ConditionVersionAndCompleteSettingsCountersAreExplicit)
{
    for (const auto condition : msc::bench::render_conditions())
    {
        const auto settings = distinct_settings(condition);
        const auto counters =
            msc::bench::render_condition_counters(condition, settings, {});
        EXPECT_EQ(counters.at("gpu_render_condition"),
                  static_cast<int>(condition));
        EXPECT_EQ(counters.at("gpu_render_workload_version"), 1);
        EXPECT_EQ(counters.at("gpu_render_condition_version"), 1);
        EXPECT_EQ(counters.at("gpu_concentration_transform_version"),
                  condition == RenderCondition::concentrated ? 1 : 0);
        EXPECT_EQ(counters.at("gpu_workload_brightness"), settings.brightness);
        EXPECT_EQ(counters.at("gpu_workload_limiting_magnitude"),
                  settings.limiting_magnitude);
        EXPECT_EQ(counters.at("gpu_workload_core_width"), settings.core_width);
        EXPECT_EQ(counters.at("gpu_workload_halo_width"), settings.halo_width);
        EXPECT_EQ(counters.at("gpu_workload_halo_fraction"),
                  settings.halo_fraction);
        EXPECT_EQ(counters.at("gpu_workload_ray_fraction"),
                  settings.ray_fraction);
        EXPECT_EQ(counters.at("gpu_workload_ray_length"), settings.ray_length);
        EXPECT_EQ(counters.at("gpu_workload_ray_width"), settings.ray_width);
        EXPECT_EQ(counters.at("gpu_workload_support_sigma"),
                  settings.support_sigma);
        EXPECT_EQ(counters.at("gpu_workload_twinkle_strength"),
                  settings.twinkle.strength);
        EXPECT_EQ(counters.at("gpu_workload_twinkle_zenith_fraction"),
                  settings.twinkle.zenith_fraction);
        EXPECT_EQ(counters.at("gpu_workload_twinkle_colour_delay"),
                  settings.twinkle.colour_delay);
        EXPECT_EQ(counters.at("gpu_workload_picture_mode"),
                  settings.picture_mode);
    }
}

TEST(BenchRenderWorkloads, PlanningUsesPeakOfSerialUploadDiagnosticAndReadback)
{
    constexpr std::size_t n = 64;
    const auto settings =
        msc::bench::render_condition_settings(RenderCondition::resolution);
    const auto stars = n * sizeof(TrialStar);
    const auto packed = n * msc::render::trial::instance_stride();
    constexpr auto row = 1920 * 4 * sizeof(GLfloat);
    constexpr auto attachment = row * 1080;
    constexpr auto bins = 48 * 27 * sizeof(std::size_t);
    const auto expected = std::max(
        {stars + bins, stars + 2 * packed, stars + packed + attachment + row});
    EXPECT_EQ(msc::bench::planned_render_workload_bytes(n, settings), expected);
    EXPECT_EQ(msc::bench::planned_workload_bytes(n), expected);
    EXPECT_LT(expected,
              32 * 1024 * 1024); // Legacy tiny explicit CPU invocations.
    EXPECT_GT(expected, msc::bench::planned_render_workload_bytes(n, {}));
}

TEST(BenchRenderWorkloads,
     InvalidSettingsAndOverflowFailBeforeFixtureAllocation)
{
    const auto invalid = static_cast<RenderCondition>(99);
    EXPECT_THROW((void)msc::bench::render_condition_settings(invalid),
                 std::runtime_error);
    EXPECT_THROW((void)msc::bench::render_condition_fixture(
                     std::numeric_limits<std::size_t>::max(),
                     RenderCondition::resolution),
                 std::runtime_error);
    for (const auto n :
         {std::size_t{0},
          static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) + 1,
          std::numeric_limits<std::size_t>::max()})
        EXPECT_THROW((void)msc::bench::planned_render_workload_bytes(n, {}),
                     std::runtime_error);
    for (const auto dimension : {0, -1, std::numeric_limits<int>::max()})
    {
        TrialSettings settings;
        settings.width = dimension;
        EXPECT_THROW(
            (void)msc::bench::planned_render_workload_bytes(1, settings),
            std::runtime_error);
        EXPECT_THROW((void)msc::bench::centre_density({}, settings),
                     std::runtime_error);
        settings = {};
        settings.height = dimension;
        EXPECT_THROW(
            (void)msc::bench::planned_render_workload_bytes(1, settings),
            std::runtime_error);
    }
}
