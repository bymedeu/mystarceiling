#include "bench/fixtures.hh"

#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/coordinates/icrs_to_enu.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>

TEST(BenchFixtures, VariedCoordinatesAgreeWithIndependentRotation)
{
    const auto inputs = msc::bench::coordinate_fixture(1024);
    std::vector<msc::core::maths::Vector3> outputs;
    std::ranges::transform(inputs, std::back_inserter(outputs),
                           [](const auto& input)
                           {
                               return msc::core::coordinates::icrs_to_enu(
                                   input.direction, input.observer,
                                   input.sidereal);
                           });
    EXPECT_NO_THROW(msc::bench::validate_coordinates(inputs, outputs));
    outputs[73] = {0, 0, 0};
    EXPECT_THROW(msc::bench::validate_coordinates(inputs, outputs),
                 std::runtime_error);
    outputs[73] = {std::numeric_limits<double>::quiet_NaN(), 0, 1};
    EXPECT_THROW(msc::bench::validate_coordinates(inputs, outputs),
                 std::runtime_error);
    outputs.pop_back();
    EXPECT_THROW(msc::bench::validate_coordinates(inputs, outputs),
                 std::runtime_error);
}

TEST(BenchFixtures, PrefixStableDeterministicSphereWithDistinctCounts)
{
    const auto small = msc::bench::render_fixture(256);
    const auto large = msc::bench::render_fixture(1024);
    for (std::size_t i = 0; i < small.size(); ++i)
    {
        EXPECT_DOUBLE_EQ(small[i].enu.x(), large[i].enu.x());
        EXPECT_DOUBLE_EQ(small[i].magnitude, large[i].magnitude);
        EXPECT_EQ(small[i].animation_key.low, large[i].animation_key.low);
        const auto& v = small[i].enu;
        EXPECT_NEAR(v.x() * v.x() + v.y() * v.y() + v.z() * v.z(), 1,
                    8 * std::numeric_limits<double>::epsilon());
        EXPECT_GE(small[i].magnitude, -1);
        EXPECT_LT(small[i].magnitude, 8);
    }
    const auto counts = msc::bench::scene_counts(large, {});
    EXPECT_EQ(counts.submitted, 1024);
    EXPECT_GT(counts.above_horizon, 0);
    EXPECT_LT(counts.above_horizon, counts.submitted);
    EXPECT_LT(counts.magnitude_eligible, counts.submitted);
    EXPECT_GT(counts.geometric_candidates, 0);
    EXPECT_LT(counts.geometric_candidates, counts.above_horizon);
}

TEST(BenchFixtures, CandidateEstimateRespectsProductionProjectionAndEligibility)
{
    using msc::core::maths::Vector3;
    const std::vector<msc::render::TrialStar> stars{
        {Vector3{0, 0, 1}, 0, {}, {}},
        {Vector3{0, 0, 1}, 7, {}, {}},
        {Vector3{0, 0, -1}, 0, {}, {}},
        {Vector3{1, 0, 0.001}, 0, {}, {}}};
    const auto counts = msc::bench::scene_counts(stars, {});
    EXPECT_EQ(counts.submitted, 4);
    EXPECT_EQ(counts.above_horizon, 3);
    EXPECT_EQ(counts.magnitude_eligible, 3);
    EXPECT_EQ(counts.geometric_candidates, 1);
}

TEST(BenchFixtures, ReplayUsesFixedSimulationExposureIndependentOfExecution)
{
    const auto clocks = msc::bench::replay_clocks();
    const auto again = msc::bench::replay_clocks();
    for (std::size_t i = 0; i < clocks.size(); ++i)
    {
        EXPECT_DOUBLE_EQ(clocks[i].seconds(), again[i].seconds());
        EXPECT_DOUBLE_EQ(clocks[i].exposure(), 1.0 / 30);
        auto frozen = clocks[i];
        frozen.advance(100);
        EXPECT_DOUBLE_EQ(frozen.seconds(), clocks[i].seconds());
    }
    EXPECT_NE(clocks.front().seconds(), clocks.back().seconds());
}

TEST(BenchFixtures, ScintillationTimesAreVariedAndExposureChangesAveraging)
{
    const auto times = msc::bench::scintillation_times();
    EXPECT_EQ(times, msc::bench::scintillation_times());
    EXPECT_NE(times.front(), times.back());
    const auto slow =
        msc::core::appearance::scintillation_frame(times[0], 1.0 / 30);
    const auto fast =
        msc::core::appearance::scintillation_frame(times[0], 1.0 / 60);
    EXPECT_NE(slow, fast);
    for (const auto& band : slow)
    {
        EXPECT_TRUE(std::isfinite(band[1]));
        EXPECT_GE(band[0], 0);
        EXPECT_LT(band[0], 1);
        EXPECT_GT(band[2], 0);
    }
}

TEST(BenchFixtures, RayCountsLeaveSelectionAndGeometricCandidatesUnchanged)
{
    const auto stars = msc::bench::render_fixture(1024);
    const auto baseline = msc::bench::scene_counts(stars, {});
    for (const int rays : {12, 24})
    {
        msc::render::TrialSettings settings;
        settings.ray_count = rays;
        const auto counts = msc::bench::scene_counts(stars, settings);
        EXPECT_EQ(counts.submitted, baseline.submitted);
        EXPECT_EQ(counts.above_horizon, baseline.above_horizon);
        EXPECT_EQ(counts.magnitude_eligible, baseline.magnitude_eligible);
        EXPECT_EQ(counts.geometric_candidates, baseline.geometric_candidates);
    }
}

TEST(BenchFixtures, CoordinateSweepKeepsIdenticalPrefixAndScintillationShape)
{
    const auto small = msc::bench::coordinate_fixture(31);
    const auto large = msc::bench::coordinate_fixture(257);
    for (std::size_t i = 0; i < small.size(); ++i)
    {
        const auto first = msc::bench::reference_enu(small[i]);
        const auto second = msc::bench::reference_enu(large[i]);
        EXPECT_DOUBLE_EQ(first.x(), second.x());
        EXPECT_DOUBLE_EQ(first.y(), second.y());
        EXPECT_DOUBLE_EQ(first.z(), second.z());
    }
    EXPECT_EQ(msc::bench::scintillation_times().size(), 256);
    EXPECT_EQ(msc::core::appearance::scintillation_frame(1, 1.0 / 30).size(),
              24);
}
