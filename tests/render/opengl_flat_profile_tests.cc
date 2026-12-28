#include "opengl_test_context.hh"

#include "appearance_trial_benchmark.hh"
#include "appearance_trial_private.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <span>

namespace
{
    using msc::render::TrialStar;
    using msc::render::test::display_pixel;
    using msc::render::test::expect_display_transfer;
    using msc::render::test::OpenGlContext;
    using msc::render::test::reference_light;
    using msc::render::test::SourcePixel;
    using msc::render::trial::BenchmarkShader;
    namespace trial = msc::render::trial;

    class OpenGlFlatProfile : public testing::TestWithParam<BenchmarkShader>
    {
    protected:
        void SetUp() override
        {
            const auto available = context.open();
            if (!available)
                GTEST_SKIP() << available.error();
        }
        void initialize(std::span<const TrialStar> stars)
        {
            const auto vertex = trial::benchmark_vertex_source(GetParam());
            ASSERT_NO_FATAL_FAILURE(context.initialize_scene(
                stars, vertex.c_str(),
                trial::benchmark_fragment_source(GetParam())));
            ASSERT_NO_FATAL_FAILURE(context.draw());
        }
        void expect_pixel(const TrialStar& star, int x, int y)
        {
            const auto& s = context.state.settings;
            const auto sigma = std::max(
                {s.core_width, s.halo_width, s.ray_length, s.ray_width});
            const auto radius =
                s.support_sigma * std::sqrt(sigma * sigma + 1.0 / 12);
            const auto density = 1.0 / (4 * radius * radius);
            ASSERT_TRUE(std::isfinite(radius) && radius > 0);
            ASSERT_TRUE(std::isfinite(density) && density > 0);
            const bool neutral =
                GetParam() == BenchmarkShader::flat_profile_twinkle_identity;
            const auto light = reference_light(star, context.state, neutral);
            const auto pixel = context.source_pixel(x, y);
            const auto scale =
                s.brightness * std::pow(10.0, -.4 * star.magnitude);
            for (std::size_t channel = 0; channel < pixel.size(); ++channel)
            {
                // Shared CPU light check bounds float phase/trig error by
                // 2e-5 of unmodulated light; 64 eps cover neutral arithmetic,
                // radius upload and density evaluation. Scale by density.
                const auto tolerance =
                    neutral ? 64 * std::numeric_limits<float>::epsilon() : 2e-5;
                ASSERT_TRUE(std::isfinite(pixel[channel]));
                EXPECT_GT(pixel[channel], 0);
                EXPECT_NEAR(pixel[channel], light[channel] * density,
                            tolerance * scale * density)
                    << channel;
            }
            expect_display_transfer(pixel, display_pixel(x, y));
        }
        OpenGlContext context;
    };
} // namespace

TEST_P(OpenGlFlatProfile,
       InteriorLightTracksColourMagnitudeBrightnessAndSupport)
{
    const std::array stars{
        TrialStar{{0, 0, 1}, -1.25, {255, 128, 32}, {0, 0}},
        TrialStar{{0, 0, 1}, 2, {17, 255, 93}, {1, 0x80000000U}},
        TrialStar{{0, 0, 1}, 5.5, {1, 8, 255}, {0xffffffffU, 0x12345678U}}};
    for (const auto& star : stars)
        for (const auto support : {2.0, 4.0, 6.0})
        {
            SCOPED_TRACE(testing::Message()
                         << "m=" << star.magnitude << " support=" << support);
            context.state.settings.support_sigma = support;
            context.state.settings.brightness = support * 2.5;
            // Make a different width dominate the support calculation too.
            context.state.settings.halo_width = support == 6 ? 3 : 1;
            context.state.clock.advance(1.0 / 30);
            ASSERT_NO_FATAL_FAILURE(initialize(std::array{star}));
            ASSERT_NO_FATAL_FAILURE(expect_pixel(star, 32, 32));
            ASSERT_NO_FATAL_FAILURE(expect_pixel(star, 33, 32));
            EXPECT_EQ(context.source_pixel(0, 0), SourcePixel{});
        }
}

TEST_P(OpenGlFlatProfile,
       FullSquareSupportIncludesCornersAndStopsAtQuadBoundary)
{
    const TrialStar star{{0, 0, 1}, 0, {255, 128, 32}, {81, 9}};
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{star}));
    // Default radius is sqrt(112/3) ~= 6.110 pixels around (32,32).
    // Pixel centres at offsets +/-5.5 lie inside, +/-6.5 lie outside.
    for (const int x : {26, 37})
        for (const int y : {26, 37})
            ASSERT_NO_FATAL_FAILURE(expect_pixel(star, x, y));
    for (const auto xy : {std::array{25, 32}, std::array{38, 32},
                          std::array{32, 25}, std::array{32, 38}})
        EXPECT_EQ(context.source_pixel(xy[0], xy[1]), SourcePixel{});
    GLint format{};
    glBindTexture(GL_TEXTURE_2D, context.resources->texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT,
                             &format);
    EXPECT_EQ(format, GL_RGBA32F);
    EXPECT_EQ(glIsEnabled(GL_FRAMEBUFFER_SRGB), GL_FALSE);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_P(OpenGlFlatProfile, OverlappingStarsAddBeforeDisplayTransfer)
{
    context.state.settings.brightness = 500;
    const TrialStar a{{0, 0, 1}, -.5, {255, 32, 8}, {81, 9}};
    const TrialStar b{{0, 0, 1}, 3, {8, 32, 255}, {123, 456}};
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{a}));
    const auto first = context.source_pixel(32, 32);
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{b}));
    const auto second = context.source_pixel(32, 32);
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{a, b}));
    const auto sum = context.source_pixel(32, 32);
    EXPECT_GT(sum[0], 1); // Verify unclamped HDR accumulation before transfer.
    for (std::size_t channel = 0; channel < sum.size(); ++channel)
        EXPECT_NEAR(sum[channel], first[channel] + second[channel],
                    4 * std::numeric_limits<float>::epsilon() * sum[channel]);
    expect_display_transfer(sum, display_pixel(32, 32));
}

TEST_P(OpenGlFlatProfile,
       CutoffAndHorizonRejectButOffscreenCentreKeepsEdgeLight)
{
    constexpr double ratio = 1.04;
    const auto up = 1 / std::sqrt(1 + ratio * ratio);
    TrialStar star{{ratio * up, 0, up}, 6, {255, 128, 32}, {81, 9}};
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{star}));
    ASSERT_NO_FATAL_FAILURE(expect_pixel(star, 63, 32));
    EXPECT_EQ(context.source_pixel(55, 32), SourcePixel{});
    star.magnitude = 6.125;
    ASSERT_NO_FATAL_FAILURE(initialize(std::array{star}));
    EXPECT_EQ(context.source_pixel(63, 32), SourcePixel{});
    for (const auto up_component : {0.0, -1.0})
    {
        star = {{0, 0, up_component}, -3, {255, 255, 255}, {78, 90}};
        ASSERT_NO_FATAL_FAILURE(initialize(std::array{star}));
        EXPECT_EQ(context.source_pixel(32, 32), SourcePixel{});
        const auto pixels = context.pixels();
        for (std::size_t i = 0; i < pixels.size(); ++i)
            EXPECT_EQ(pixels[i], i % 4 == 3 ? 255 : 0) << i;
    }
}

INSTANTIATE_TEST_SUITE_P(
    BenchExperiments, OpenGlFlatProfile,
    testing::Values(BenchmarkShader::flat_profile,
                    BenchmarkShader::flat_profile_twinkle_identity));
