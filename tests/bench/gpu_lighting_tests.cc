#include "bench/gpu_lighting.hh"

#include "bench/gpu_kernels.hh"

#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

namespace
{
    using msc::bench::GpuKernel;
    using msc::bench::LightingReference;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    namespace appearance = msc::core::appearance;

    std::array<double, 3>
    ideal_colour(GpuKernel kind, const TrialStar& star,
                 const TrialSettings& settings,
                 const appearance::ScintillationFrame& frame)
    {
        const double mag =
            static_cast<float>(std::clamp(star.magnitude, -30., 31.));
        const auto t = std::clamp((mag - 1) / 4, 0., 1.);
        const auto grey_fraction = t * t * (3 - 2 * t);
        const auto packed_z = static_cast<float>(star.enu.z());
        const auto gain = kind == GpuKernel::vertex_light
            ? appearance::sample_twinkle(star.animation_key, frame, packed_z,
                                         settings.twinkle)
            : std::array{1., 1., 1.};
        std::array<double, 3> light{
            static_cast<float>(star.colour.red / 255.) * gain[0],
            static_cast<float>(star.colour.green / 255.) * gain[1],
            static_cast<float>(star.colour.blue / 255.) * gain[2]};
        const auto grey =
            .2126 * light[0] + .7152 * light[1] + .0722 * light[2];
        std::ranges::transform(
            light, light.begin(), [grey_fraction, grey](double channel)
            { return (1 - grey_fraction) * channel + grey_fraction * grey; });
        return light;
    }

    std::vector<float> ideal_output(GpuKernel kind,
                                    std::span<const TrialStar> stars,
                                    const TrialSettings& settings)
    {
        std::vector<float> output;
        const auto frame = appearance::scintillation_frame(17.125, 1.0 / 30);
        for (const auto& star : stars)
        {
            const double mag =
                static_cast<float>(std::clamp(star.magnitude, -30., 31.));
            const auto flux = std::pow(10., -.4 * std::clamp(mag, -30., 30.));
            if (kind == GpuKernel::magnitude_to_flux)
            {
                output.push_back(static_cast<float>(flux));
                continue;
            }
            const auto light = ideal_colour(kind, star, settings, frame);
            const auto scale = kind == GpuKernel::vertex_light
                ? settings.brightness * flux
                : 1;
            std::ranges::transform(
                light, std::back_inserter(output), [scale](double channel)
                { return static_cast<float>(channel * scale); });
        }
        return output;
    }

    std::vector<TrialStar> boundaries()
    {
        std::vector<TrialStar> stars;
        for (const auto mag : {-100., -30., 1., 5., 30., 31., 100.})
            stars.push_back(
                {{0, .8, -.6}, mag, {255, 128, 1}, {3, 0x80000000U}});
        stars.push_back({{0, 0, 1}, 3, {}, {0, 0}});
        stars.push_back(
            {{0, 1, 0}, 3, {128, 128, 128}, {0xffffffffU, 0xffffffffU}});
        return stars;
    }
} // namespace

TEST(BenchLightingReference, PackedScalarClampHasNoAbsoluteFloorAtFaintLimit)
{
    const auto stars = boundaries();
    const TrialSettings settings;
    const LightingReference reference{GpuKernel::magnitude_to_flux, stars,
                                      settings};
    auto output = ideal_output(GpuKernel::magnitude_to_flux, stars, settings);
    EXPECT_EQ(reference.sample_count(), stars.size());
    EXPECT_NO_THROW(reference.validate(output));
    EXPECT_EQ(output[0], output[1]);
    EXPECT_EQ(output[4], output[5]);
    EXPECT_EQ(output[5], output[6]);
    EXPECT_GT(output[4], 0);
    output[4] = 0;
    EXPECT_THROW(reference.validate(output), std::runtime_error);
    output = ideal_output(GpuKernel::magnitude_to_flux, stars, settings);
    output[4] *= 1.01F;
    EXPECT_THROW(reference.validate(output), std::runtime_error);
}

TEST(BenchLightingReference, ColourAndComposedLightUsePackedLinearRgb)
{
    auto stars = boundaries();
    for (const auto colour : {msc::core::astronomy::LinearRgb8{255, 0, 0},
                              msc::core::astronomy::LinearRgb8{0, 255, 0},
                              msc::core::astronomy::LinearRgb8{0, 0, 255}})
        stars.push_back({{0, 1, 0}, 3, colour, {19, 0xabcdef12U}});
    TrialSettings settings;
    settings.twinkle.strength = 0;
    for (const auto kind :
         {GpuKernel::perceived_colour, GpuKernel::vertex_light})
    {
        const LightingReference reference{kind, stars, settings};
        auto output = ideal_output(kind, stars, settings);
        EXPECT_NO_THROW(reference.validate(output));
        for (std::size_t channel = 0; channel < 3; ++channel)
        {
            auto corrupt = output;
            corrupt[3 * (stars.size() - 1) + channel] *= 1.01F;
            EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
        }
    }
}

TEST(BenchLightingReference, ComposedTwinkleAndZeroBrightnessHaveDerivedBounds)
{
    const auto stars = boundaries();
    TrialSettings settings;
    for (const auto brightness : {0., .01, 14., 1000.})
    {
        settings.brightness = brightness;
        const LightingReference reference{GpuKernel::vertex_light, stars,
                                          settings};
        auto output = ideal_output(GpuKernel::vertex_light, stars, settings);
        EXPECT_NO_THROW(reference.validate(output));
        if (brightness == 0)
        {
            EXPECT_EQ(output, std::vector<float>(stars.size() * 3, 0));
            output.back() = std::numeric_limits<float>::denorm_min();
            EXPECT_THROW(reference.validate(output), std::runtime_error);
        }
    }
}

TEST(BenchLightingReference, ScansAllValuesAndOwnsBoundedEndpointSamples)
{
    std::vector<TrialStar> stars(1027, {{0, 0, 1}, 30, {255, 128, 32}, {1, 2}});
    const TrialSettings settings;
    const LightingReference reference{GpuKernel::magnitude_to_flux, stars,
                                      settings};
    EXPECT_EQ(reference.sample_count(), 256);
    auto output = ideal_output(GpuKernel::magnitude_to_flux, stars, settings);
    stars.clear();
    EXPECT_NO_THROW(reference.validate(output));
    for (const auto index : {std::size_t{0}, output.size() - 1})
    {
        auto corrupt = output;
        corrupt[index] *= 1.01F;
        EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
    }
    // Index 1 is unsampled: the full scan still catches nonfinite/sign errors.
    for (const auto invalid :
         {std::numeric_limits<float>::quiet_NaN(),
          std::numeric_limits<float>::infinity(), -1.F, 0.F})
    {
        auto corrupt = output;
        corrupt[1] = invalid;
        EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
    }
}

TEST(BenchLightingReference, ScalarAndRgbRejectWrongShapeAndInvalidSettings)
{
    const auto stars = boundaries();
    TrialSettings settings;
    for (const auto kind :
         {GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
    {
        const LightingReference reference{kind, stars, settings};
        auto output = ideal_output(kind, stars, settings);
        output.pop_back();
        EXPECT_THROW(reference.validate(output), std::runtime_error);
        EXPECT_THROW(reference.validate({}), std::runtime_error);
    }
    EXPECT_THROW(
        (LightingReference{GpuKernel::magnitude_to_flux, {}, settings}),
        std::runtime_error);
    EXPECT_THROW((LightingReference{GpuKernel::twinkle, stars, settings}),
                 std::runtime_error);
    settings.brightness = .001;
    EXPECT_THROW((LightingReference{GpuKernel::vertex_light, stars, settings}),
                 std::runtime_error);
    settings.brightness = -1;
    EXPECT_THROW((LightingReference{GpuKernel::vertex_light, stars, settings}),
                 std::runtime_error);
}

TEST(BenchLightingReference,
     ValidationApiRoutesNewKindsWithoutLegacyAssumptions)
{
    const auto stars = boundaries();
    const TrialSettings settings;
    for (const auto kind :
         {GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
        EXPECT_NO_THROW(msc::bench::validate_kernel_output(
            kind, stars, settings, ideal_output(kind, stars, settings)));
}

TEST(BenchLightingReference,
     FullScanChecksEveryRgbComponentBeyondSampledRecords)
{
    const TrialStar star{{0, 0, 1}, 3, {255, 128, 32}, {1, 2}};
    const std::vector<TrialStar> stars(1027, star);
    const TrialSettings settings;
    for (const auto kind :
         {GpuKernel::perceived_colour, GpuKernel::vertex_light})
    {
        const LightingReference reference{kind, stars, settings};
        const auto one = ideal_output(kind, std::array{star}, settings);
        std::vector<float> output(stars.size() * 3);
        for (std::size_t i = 0; i < stars.size(); ++i)
            std::ranges::copy(
                one, output.begin() + static_cast<std::ptrdiff_t>(i * 3));
        EXPECT_NO_THROW(reference.validate(output));
        for (std::size_t channel = 0; channel < 3; ++channel)
            for (const auto invalid :
                 {std::numeric_limits<float>::quiet_NaN(),
                  std::numeric_limits<float>::infinity(), -1.F})
            {
                auto corrupt = output;
                corrupt[3 + channel] = invalid;
                EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
            }
    }
}
