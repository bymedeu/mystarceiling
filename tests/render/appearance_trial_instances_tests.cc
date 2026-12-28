#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"

#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace
{
    namespace trial = msc::render::trial;
    using msc::core::appearance::AnimationKey;
    using msc::core::astronomy::LinearRgb8;
    using msc::render::TrialStar;
    using trial::Instance;

    void expect_fields(const Instance& actual, const Instance& expected)
    {
        EXPECT_EQ(actual.enu, expected.enu);
        EXPECT_EQ(actual.magnitude, expected.magnitude);
        EXPECT_EQ(actual.colour, expected.colour);
        EXPECT_EQ(actual.key.low, expected.key.low);
        EXPECT_EQ(actual.key.high, expected.key.high);
    }
} // namespace

TEST(AppearanceTrialInstances, PreservesEveryFieldAndInputOrder)
{
    const std::array input{
        TrialStar{{.25, -.5, .75}, 4.5, {0, 127, 255}, {0x80000001U, 7}},
        TrialStar{{-.75, .125, -.25}, -2.25, {255, 1, 128}, {9, 0xffffffffU}},
        TrialStar{{.25, -.5, .75}, 0, {3, 5, 11}, {0, 0}}};
    const std::array expected{
        Instance{{.25F, -.5F, .75F}, 4.5F, {0, 127, 255}, {0x80000001U, 7}},
        Instance{
            {-.75F, .125F, -.25F}, -2.25F, {255, 1, 128}, {9, 0xffffffffU}},
        Instance{{.25F, -.5F, .75F}, 0, {3, 5, 11}, {0, 0}}};
    const auto packed = trial::pack_instances(input);
    ASSERT_EQ(packed.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        SCOPED_TRACE(i);
        expect_fields(packed[i], expected[i]);
    }
}

TEST(AppearanceTrialInstances, ClampsMagnitudeAtBothEndpointsBeforeNarrowing)
{
    const std::array magnitudes{-std::numeric_limits<double>::max(),
                                -30.0001,
                                -30.0,
                                -29.75,
                                30.75,
                                31.0,
                                31.0001,
                                std::numeric_limits<double>::max()};
    const std::array expected{-30.F,  -30.F, -30.F, -29.75F,
                              30.75F, 31.F,  31.F,  31.F};
    for (std::size_t i = 0; i < magnitudes.size(); ++i)
    {
        SCOPED_TRACE(i);
        const std::array input{
            TrialStar{{0, 0, 1}, magnitudes[i], {0, 255, 1}, {3, 4}}};
        const auto packed = trial::pack_instances(input);
        ASSERT_EQ(packed.size(), 1);
        EXPECT_EQ(packed.front().magnitude, expected[i]);
        EXPECT_TRUE(std::isfinite(packed.front().magnitude));
    }
}

TEST(AppearanceTrialInstances, NarrowsAcrossFloatRoundingAndSubnormalBoundaries)
{
    static_assert(std::numeric_limits<float>::is_iec559);
    static_assert(std::numeric_limits<float>::digits == 24);
    // Straddle the midpoint between 1 and the next binary32 value without
    // depending on a tie. Literal expected floats are independent of packing.
    const std::array input{TrialStar{{1.0 + 0x1p-25, -1.0 - 0x1p-25, 0x1p-149},
                                     1.0 + 0x1p-24 - 0x1p-26,
                                     {},
                                     {}},
                           TrialStar{{1.0 + 0x1p-23, -1.0 - 0x1p-23, -0x1p-149},
                                     1.0 + 0x1p-24 + 0x1p-26,
                                     {},
                                     {}}};
    const std::array expected{
        Instance{{1.F, -1.F, 0x1p-149F}, 1.F, {}, {}},
        Instance{{0x1.000002p0F, -0x1.000002p0F, -0x1p-149F},
                 0x1.000002p0F,
                 {},
                 {}}};
    const auto packed = trial::pack_instances(input);
    ASSERT_EQ(packed.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
        expect_fields(packed[i], expected[i]);
}

TEST(AppearanceTrialInstances, PreservesSignedZeroAndOwnsIndependentResults)
{
    const std::array input{TrialStar{{-0.0, 0.0, 1}, -0.0, {1, 2, 3}, {4, 5}}};
    auto first = trial::pack_instances(input);
    const auto second = trial::pack_instances(input);
    ASSERT_EQ(first.size(), 1);
    ASSERT_EQ(second.size(), 1);
    EXPECT_TRUE(std::signbit(first.front().enu[0]));
    EXPECT_FALSE(std::signbit(first.front().enu[1]));
    EXPECT_TRUE(std::signbit(first.front().magnitude));
    first.front().colour.red = 255;
    first.front().key.high = 42;
    EXPECT_EQ(second.front().colour.red, 1);
    EXPECT_EQ(second.front().key.high, 5);
    EXPECT_EQ(input.front().colour.red, 1);
    EXPECT_EQ(input.front().animation_key.high, 5);
    EXPECT_TRUE(trial::pack_instances({}).empty());
}

TEST(AppearanceTrialInstances, LayoutSupportsAttributesWithoutComparingPadding)
{
    static_assert(std::is_standard_layout_v<Instance>);
    static_assert(std::is_trivially_copyable_v<Instance>);
    static_assert(
        std::is_same_v<decltype(Instance::enu), std::array<float, 3>>);
    static_assert(std::is_same_v<decltype(Instance::magnitude), float>);
    static_assert(std::is_same_v<decltype(Instance::colour), LinearRgb8>);
    static_assert(std::is_same_v<decltype(Instance::key), AnimationKey>);
    static_assert(sizeof(AnimationKey) == 2 * sizeof(std::uint32_t));
    // Frozen Linux x86_64 instance ABI: RGB occupies bytes 16..18, then a
    // padding byte precedes the two key words. Verify the layout contract,
    // never that padding byte's value or a whole-object byte comparison.
    EXPECT_EQ(offsetof(Instance, enu), 0);
    EXPECT_EQ(offsetof(Instance, magnitude), 12);
    EXPECT_EQ(offsetof(Instance, colour), 16);
    EXPECT_EQ(offsetof(Instance, key), 20);
    EXPECT_EQ(sizeof(Instance), 28);
    EXPECT_EQ(alignof(Instance), 4);
    EXPECT_EQ(offsetof(AnimationKey, low), 0);
    EXPECT_EQ(offsetof(AnimationKey, high), sizeof(std::uint32_t));
    EXPECT_EQ(trial::instance_stride(), sizeof(Instance));
}
