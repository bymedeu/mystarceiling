#include "opengl_test_context.hh"

#include "appearance_trial_benchmark.hh"
#include "appearance_trial_private.hh"

#include <glad/gl.h>
#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>

#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/render/appearance_trial.hh>

using msc::render::TrialStar;
using msc::render::test::OpenGlContext;
namespace trial = msc::render::trial;
using msc::render::test::display_pixel;
using msc::render::test::DisplayPixel;
using msc::render::test::expect_display_transfer;
using msc::render::test::Pixels;
using msc::render::test::SourcePixel;

namespace
{
    using msc::core::astronomy::LinearRgb8;

    double rgb_ratio_error_bound(double expected)
    {
        // At saturation=1 and unit twinkle, RGB8 normalization and the
        // brightness, flux and fragment-profile products give four roundings
        // per channel. Flat colour has no interpolation arithmetic. Common
        // scalar values cancel, including native pow/profile approximation.
        constexpr auto epsilon = std::numeric_limits<float>::epsilon();
        constexpr auto delta = 4 * epsilon / (1 - 4 * epsilon);
        constexpr auto channel_error = 2 * delta / (1 - delta);
        // Both the measured and byte-reference ratios use double division.
        constexpr auto double_epsilon = std::numeric_limits<double>::epsilon();
        constexpr auto division_error =
            2 * double_epsilon / (1 - double_epsilon);
        return std::abs(expected) *
            (channel_error + division_error + channel_error * division_error);
    }

    void expect_rgb_proportions(const SourcePixel& source, LinearRgb8 colour)
    {
        ASSERT_GT(source[0], 0.0F);
        ASSERT_GT(colour.red, 0);
        const std::array channels{colour.red, colour.green, colour.blue};
        for (std::size_t channel = 0; channel < source.size(); ++channel)
        {
            const auto expected = double(channels[channel]) / colour.red;
            EXPECT_NEAR(double(source[channel]) / source[0], expected,
                        rgb_ratio_error_bound(expected))
                << "linear RGB8 channel=" << channel;
        }
    }

    double luminance(const SourcePixel& light)
    {
        return 0.2126 * light[0] + 0.7152 * light[1] + 0.0722 * light[2];
    }

    void expect_fade(OpenGlContext& context, LinearRgb8 colour)
    {
        TrialStar star{{0, 0, 1}, 1, colour, {81, 9}};
        ASSERT_NO_FATAL_FAILURE(context.initialize_scene(std::array{star}));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto bright = context.source_pixel(32, 32);
        ASSERT_NO_FATAL_FAILURE(expect_rgb_proportions(bright, colour));
        // Independent samples of the selected smooth transition, including
        // both endpoints and the faint region beyond the transition.
        constexpr std::array saturation{1.0, 0.84375, 0.5, 0.15625, 0.0, 0.0};
        for (std::size_t index = 0; index < saturation.size(); ++index)
        {
            star.magnitude = double(index + 1);
            SCOPED_TRACE(testing::Message() << "magnitude=" << star.magnitude);
            ASSERT_NO_FATAL_FAILURE(context.initialize_scene(std::array{star}));
            ASSERT_NO_FATAL_FAILURE(context.draw());
            const auto light = context.source_pixel(32, 32);
            const auto gain = std::pow(10.0, -0.4 * double(index));
            const auto expected_luminance = luminance(bright) * gain;
            const auto tolerance = 5e-6 * expected_luminance;
            EXPECT_NEAR(luminance(light), expected_luminance, tolerance);
            for (std::size_t channel = 0; channel < 2; ++channel)
                EXPECT_NEAR(light[channel] - light[channel + 1],
                            (bright[channel] - bright[channel + 1]) * gain *
                                saturation[index],
                            tolerance);
            expect_display_transfer(light, display_pixel(32, 32));
        }
    }

    void expect_eight_bit_colour()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        for (const auto channel : {GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE,
                                   GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE,
                                   GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE})
        {
            GLint bits{};
            glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_FRONT_LEFT,
                                                  channel, &bits);
            EXPECT_GE(bits, 8);
        }
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }

    void expect_freeze_and_resume(OpenGlContext& context,
                                  const Pixels& animated)
    {
        ASSERT_NO_FATAL_FAILURE(context.toggle_picture());
        ASSERT_TRUE(context.state.settings.picture_mode);
        const auto frozen_time = context.state.clock.seconds();
        const auto frozen_exposure = context.state.clock.exposure();
        for (const auto elapsed : {1.0 / 30, 10.0, 100.0})
        {
            context.state.clock.advance(elapsed);
            ASSERT_NO_FATAL_FAILURE(context.draw());
            EXPECT_EQ(context.pixels(), animated);
            EXPECT_DOUBLE_EQ(context.state.clock.seconds(), frozen_time);
            EXPECT_DOUBLE_EQ(context.state.clock.exposure(), frozen_exposure);
        }
        ASSERT_NO_FATAL_FAILURE(context.toggle_picture());
        ASSERT_FALSE(context.state.settings.picture_mode);
        context.state.clock.advance(1.0 / 30);
        ASSERT_NO_FATAL_FAILURE(context.draw());
        EXPECT_DOUBLE_EQ(context.state.clock.seconds(), frozen_time + 1.0 / 30);
        EXPECT_NE(context.pixels(), animated);
    }

    void expect_resized_attachment(const trial::Resources& resources)
    {
        EXPECT_EQ(resources.width, 80);
        EXPECT_EQ(resources.height, 72);
        GLint width{}, height{}, format{};
        glBindTexture(GL_TEXTURE_2D, resources.texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT,
                                 &format);
        EXPECT_EQ(width, 80);
        EXPECT_EQ(height, 72);
        EXPECT_EQ(format, GL_RGBA32F);
        std::array<GLint, 4> viewport{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        EXPECT_EQ(viewport, (std::array<GLint, 4>{0, 0, 80, 72}));
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }
} // namespace

TEST(OpenGlRegression, RgbProportionsRejectOneByteColourCorruption)
{
    ASSERT_NO_FATAL_FAILURE(expect_rgb_proportions((SourcePixel{8, 32, 255}),
                                                   (LinearRgb8{8, 32, 255})));
    EXPECT_NONFATAL_FAILURE(expect_rgb_proportions((SourcePixel{8, 32, 254}),
                                                   (LinearRgb8{8, 32, 255})),
                            "linear RGB8 channel=2");
}

TEST(OpenGlRegression, FloatLightAddsBeforeOneToneMapAndSrgbEncoding)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    context.state.settings.twinkle.strength = 0;
    expect_eight_bit_colour();
    for (const auto colour : {LinearRgb8{255, 255, 255},
                              LinearRgb8{255, 128, 32}, LinearRgb8{255, 96, 1}})
    {
        SCOPED_TRACE(testing::Message()
                     << "RGB8=" << int(colour.red) << ',' << int(colour.green)
                     << ',' << int(colour.blue));
        const TrialStar star{{0, 0, 1}, 1, colour, {81, 9}};
        ASSERT_NO_FATAL_FAILURE(context.initialize_scene(std::array{star}));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto single = context.source_pixel(32, 32);
        ASSERT_NO_FATAL_FAILURE(expect_rgb_proportions(single, colour));
        expect_display_transfer(single, display_pixel(32, 32));
        ASSERT_NO_FATAL_FAILURE(
            context.initialize_scene(std::array{star, star}));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto doubled = context.source_pixel(32, 32);
        for (std::size_t channel = 0; channel < single.size(); ++channel)
            EXPECT_NEAR(doubled[channel], 2.0 * single[channel],
                        4 * std::numeric_limits<float>::epsilon() *
                            single[channel])
                << "additive channel=" << channel;
        expect_display_transfer(doubled, display_pixel(32, 32));
        EXPECT_EQ(glIsEnabled(GL_FRAMEBUFFER_SRGB), GL_FALSE);
    }
}

TEST(OpenGlRegression, ThirtyHzAnimationFreezesAndResumesThroughSpaceControl)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const std::array stars{
        TrialStar{{0, 0, 1}, 1, {255, 180, 96}, {81, 9}},
        TrialStar{{0.6, 0, 0.8}, 2, {96, 180, 255}, {1, 0x80000000U}},
        TrialStar{{-0.48, 0.36, 0.8}, 3, {255, 255, 255}, {1234, 1}}};
    for (const int rays : {4, 12, 24})
    {
        context.state.settings.ray_count = rays;
        ASSERT_NO_FATAL_FAILURE(context.initialize_scene(stars));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto initial = context.pixels();
        // Deterministic 30 Hz increments; no sleep or performance measurement.
        for (int frame = 0; frame < 6; ++frame)
        {
            context.state.clock.advance(1.0 / 30);
            ASSERT_NO_FATAL_FAILURE(context.draw());
        }
        const auto animated = context.pixels();
        EXPECT_NE(initial, animated);
        ASSERT_NO_FATAL_FAILURE(expect_freeze_and_resume(context, animated));
    }
}

TEST(OpenGlRegression, ResizeReallocatesFloatAttachmentAndBoundsOutputViewport)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const TrialStar star{{0, 0, 1}, 1, {255, 128, 32}, {81, 9}};
    ASSERT_NO_FATAL_FAILURE(context.initialize_scene(std::array{star}));
    ASSERT_NO_FATAL_FAILURE(context.draw());
    EXPECT_GT(context.source_pixel(32, 32)[0], 0.0F);
    // NULL/EGL's pbuffer stays 96x80. Exercise production FBO/viewport
    // resizing inside that surface, rather than claiming window-system
    // resize.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const auto resized = trial::resize(*context.resources, 80, 72);
    ASSERT_TRUE(resized) << resized.error();
    ASSERT_NO_FATAL_FAILURE(context.draw());
    expect_resized_attachment(*context.resources);
    EXPECT_EQ(context.pixels().size(), 80U * 72U * 4U);
    EXPECT_GT(context.source_pixel(40, 36)[0], 0.0F);
    EXPECT_GT(display_pixel(40, 36)[0], 0);
    EXPECT_EQ(display_pixel(79, 71), (DisplayPixel{0, 0, 0, 255}));
    EXPECT_EQ(display_pixel(80, 72), (DisplayPixel{255, 0, 255, 255}));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST(OpenGlRegression, MagnitudeCutoffRetainsOffscreenEdgeLight)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    for (const auto variant : {trial::BenchmarkShader::production,
                               trial::BenchmarkShader::twinkle_identity})
    {
        context.state.settings.twinkle.strength =
            variant == trial::BenchmarkShader::production ? 0 : .12;
        const auto source = trial::benchmark_vertex_source(variant);
        // Centre lies beyond the right edge; its expanded quad still
        // contributes.
        constexpr double ratio = 1.04;
        const auto up = 1 / std::sqrt(1 + ratio * ratio);
        TrialStar star{{ratio * up, 0, up}, 6, {255, 255, 255}, {81, 9}};
        ASSERT_NO_FATAL_FAILURE(
            context.initialize_scene(std::array{star}, source.c_str()));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        EXPECT_GT(context.source_pixel(63, 32)[0], 0.0F);
        expect_display_transfer(context.source_pixel(63, 32),
                                display_pixel(63, 32));
        star.magnitude = 6.125;
        ASSERT_NO_FATAL_FAILURE(
            context.initialize_scene(std::array{star}, source.c_str()));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        EXPECT_EQ(context.source_pixel(63, 32), (SourcePixel{0, 0, 0}));
        EXPECT_EQ(display_pixel(63, 32), (DisplayPixel{0, 0, 0, 255}));
        star = {{0, 0, -1}, -3, {255, 255, 255}, {78, 90}};
        ASSERT_NO_FATAL_FAILURE(
            context.initialize_scene(std::array{star}, source.c_str()));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        EXPECT_EQ(context.source_pixel(32, 32), (SourcePixel{0, 0, 0}));
        EXPECT_EQ(display_pixel(32, 32), (DisplayPixel{0, 0, 0, 255}));
    }
}

TEST(OpenGlRegression, FaintColourFadesWithoutChangingLinearLuminance)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    context.state.settings.twinkle.strength = 0;
    for (const auto colour : {LinearRgb8{255, 32, 8}, LinearRgb8{8, 32, 255}})
        ASSERT_NO_FATAL_FAILURE(expect_fade(context, colour));
}

TEST(OpenGlRegression, FaintStarsKeepFlickeringWithoutColourPulses)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const TrialStar star{{0.6, 0, 0.8}, 5.5, {255, 32, 8}, {81, 9}};
    ASSERT_NO_FATAL_FAILURE(context.initialize_scene(std::array{star}));
    ASSERT_NO_FATAL_FAILURE(context.draw());
    const auto initial = context.source_pixel(56, 32);
    ASSERT_GT(initial[0], 0.0F);
    for (int frame = 0; frame < 6; ++frame)
    {
        context.state.clock.advance(1.0 / 30);
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto light = context.source_pixel(56, 32);
        ASSERT_GT(light[0], 0.0F);
        EXPECT_NEAR(light[0], light[1], 5e-6 * light[0]);
        EXPECT_NEAR(light[0], light[2], 5e-6 * light[0]);
    }
    EXPECT_NE(initial, context.source_pixel(56, 32));
}
