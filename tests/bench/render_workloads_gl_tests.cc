#include "bench/render_workloads.hh"

#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/gpu.hh"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    namespace bench = msc::bench;
    namespace trial = msc::render::trial;
    using bench::RenderCondition;
    using msc::core::maths::Vector3;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    using SourcePixel = std::array<float, 4>;
    using DisplayPixel = std::array<std::uint8_t, 4>;

    std::expected<std::unique_ptr<bench::OffscreenContext>, std::string>
    open_context(int width, int height)
    {
        try
        {
            bench::Metadata metadata;
            return std::make_unique<bench::OffscreenContext>(width, height,
                                                             metadata);
        }
        catch (const std::runtime_error& error)
        {
            const std::string message{error.what()};
            // Skip provider/capability absence only. Allocation and GL identity
            // errors after context creation must remain test failures.
            if (message.starts_with("GPU unavailable:") ||
                message.starts_with("GPU unsupported:"))
                return std::unexpected{message};
            throw;
        }
    }

    void render_scene(std::optional<trial::Resources>& resources,
                      std::span<const TrialStar> stars,
                      const TrialSettings& settings)
    {
        resources.reset();
        auto& target = resources.emplace();
        const auto initialized = trial::initialize(target, stars, settings);
        ASSERT_TRUE(initialized) << initialized.error();
        const auto resized =
            trial::resize(target, settings.width, settings.height);
        ASSERT_TRUE(resized) << resized.error();
        const auto drawn = trial::render(
            target, trial::State{settings, bench::replay_clocks()[0]});
        ASSERT_TRUE(drawn) << drawn.error();
    }

    struct Patch
    {
        std::vector<SourcePixel> source;
        std::vector<DisplayPixel> display;
    };

    Patch read_patch(const trial::Resources& resources, int x, int y, int width,
                     int height)
    {
        const auto count = static_cast<std::size_t>(width * height);
        Patch result{std::vector<SourcePixel>(count),
                     std::vector<DisplayPixel>(count)};
        glBindFramebuffer(GL_READ_FRAMEBUFFER, resources.framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(x, y, width, height, GL_RGBA, GL_FLOAT,
                     result.source.data());
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_FRONT);
        glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                     result.display.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return result;
    }

    void expect_finite_nonempty(const Patch& patch)
    {
        bool nonempty{};
        for (const auto& pixel : patch.source)
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                ASSERT_TRUE(std::isfinite(pixel[channel]));
                EXPECT_GE(pixel[channel], 0);
                nonempty = nonempty || pixel[channel] > 0;
            }
        EXPECT_TRUE(nonempty);
    }

    void expect_same_image(const Patch& actual, const Patch& expected)
    {
        ASSERT_EQ(actual.source.size(), expected.source.size());
        // Independent expected records upload identical float attributes in
        // identical order. Same-provider production rendering is deterministic,
        // as in BenchGpuPasses; no cross-driver image hash is required.
        EXPECT_EQ(actual.source, expected.source);
        EXPECT_EQ(actual.display, expected.display);
        expect_finite_nonempty(actual);
    }

    void expect_display_transfer(const Patch& patch)
    {
        ASSERT_EQ(patch.source.size(), patch.display.size());
        for (std::size_t i = 0; i < patch.source.size(); ++i)
        {
            const auto& source = patch.source[i];
            const auto denominator =
                1.0 + std::max({source[0], source[1], source[2]});
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                const auto linear = source[channel] / denominator;
                const auto srgb = linear <= .0031308
                    ? 12.92 * linear
                    : 1.055 * std::pow(linear, 1.0 / 2.4) - .055;
                // Same two-LSB bound as render/opengl_test_context.cc: one for
                // framebuffer rounding/dither, one for float transfer/readback.
                EXPECT_NEAR(patch.display[i][channel], 255 * srgb, 2.0);
            }
            EXPECT_EQ(patch.display[i][3], 255);
        }
    }

    void expect_attachment(const trial::Resources& resources, int width,
                           int height)
    {
        EXPECT_EQ(resources.width, width);
        EXPECT_EQ(resources.height, height);
        GLint actual_width{}, actual_height{}, format{};
        glBindTexture(GL_TEXTURE_2D, resources.texture);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH,
                                 &actual_width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT,
                                 &actual_height);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT,
                                 &format);
        EXPECT_EQ(actual_width, width);
        EXPECT_EQ(actual_height, height);
        EXPECT_EQ(format, GL_RGBA32F);
        glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
        EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER),
                  GL_FRAMEBUFFER_COMPLETE);
        std::array<GLint, 4> viewport{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        EXPECT_EQ(viewport, (std::array<GLint, 4>{0, 0, width, height}));
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }

    void expect_empty(const trial::Resources& resources, int x, int y)
    {
        const auto pixel = read_patch(resources, x, y, 1, 1);
        EXPECT_EQ(pixel.source.front(), (SourcePixel{0, 0, 0, 0}));
        EXPECT_EQ(pixel.display.front(), (DisplayPixel{0, 0, 0, 255}));
    }

    std::array<TrialStar, 8> concentration_input()
    {
        // Deliberately non-unit vectors also detect forbidden renormalization.
        return {TrialStar{{.3, 0, .8}, 0, {255, 96, 32}, {1, 2}},
                TrialStar{{0, .3, .8}, 1, {32, 255, 96}, {3, 4}},
                TrialStar{{-.3, 0, .8}, 2, {96, 32, 255}, {5, 6}},
                TrialStar{{0, -.3, .8}, 2.5, {255, 255, 255}, {7, 8}},
                TrialStar{{0, .4, .8}, 1, {255, 128, 64}, {9, 10}},
                TrialStar{{0, .401, .8}, 0, {64, 128, 255}, {11, 12}},
                TrialStar{{0, .3, -.8}, -1, {255, 255, 255}, {13, 14}},
                TrialStar{{-.2, 0, .8}, 7, {255, 255, 255}, {15, 16}}};
    }

    std::array<TrialStar, 8> concentration_expected()
    {
        auto expected = concentration_input();
        // Known axis angles map to 0, pi/64, pi/32, 3*pi/64. This oracle
        // neither calls atan2 nor repeats production's selection algorithm.
        const auto pi = std::numbers::pi;
        expected[1].enu =
            Vector3{.3 * std::cos(pi / 64), .3 * std::sin(pi / 64), .8};
        expected[2].enu =
            Vector3{.3 * std::cos(pi / 32), .3 * std::sin(pi / 32), .8};
        expected[3].enu =
            Vector3{.3 * std::cos(3 * pi / 64), .3 * std::sin(3 * pi / 64), .8};
        // r/z=1/2 is included; r/z>.5 and z<0 stay exactly unchanged.
        expected[4].enu =
            Vector3{.4 * std::cos(pi / 64), .4 * std::sin(pi / 64), .8};
        // Selection is independent of magnitude, even when GLSL rejects it.
        expected[7].enu =
            Vector3{.2 * std::cos(pi / 32), .2 * std::sin(pi / 32), .8};
        return expected;
    }

    void expect_records(std::span<const TrialStar> actual,
                        std::span<const TrialStar> expected)
    {
        ASSERT_EQ(actual.size(), expected.size());
        // Existing coordinate-reference allowance: 128 double eps for bounded
        // trig/products. Also require identical uploaded float coordinates.
        constexpr auto tolerance = 128 * std::numeric_limits<double>::epsilon();
        for (std::size_t i = 0; i < actual.size(); ++i)
        {
            SCOPED_TRACE(i);
            const std::array a{actual[i].enu.x(), actual[i].enu.y()};
            const std::array e{expected[i].enu.x(), expected[i].enu.y()};
            for (std::size_t axis = 0; axis < a.size(); ++axis)
            {
                EXPECT_NEAR(a[axis], e[axis], tolerance);
                EXPECT_EQ(static_cast<float>(a[axis]),
                          static_cast<float>(e[axis]));
            }
            EXPECT_DOUBLE_EQ(actual[i].enu.z(), expected[i].enu.z());
            EXPECT_DOUBLE_EQ(actual[i].magnitude, expected[i].magnitude);
            EXPECT_EQ(actual[i].colour, expected[i].colour);
            EXPECT_EQ(actual[i].animation_key.low,
                      expected[i].animation_key.low);
            EXPECT_EQ(actual[i].animation_key.high,
                      expected[i].animation_key.high);
        }
    }

    void expect_same_pixel_profile(const Patch& actual, const Patch& reference)
    {
        ASSERT_EQ(actual.display.size(), reference.display.size());
        expect_finite_nonempty(actual);
        expect_display_transfer(actual);
        for (std::size_t i = 0; i < actual.display.size(); ++i)
            for (std::size_t channel = 0; channel < 3; ++channel)
                // Same pixel offsets must keep the same encoded profile. The
                // existing two-LSB transfer bound accommodates quantization
                // and float raster/transfer differences between attachments.
                EXPECT_NEAR(actual.display[i][channel],
                            reference.display[i][channel], 2.0)
                    << "pixel=" << i << " channel=" << channel;
    }
} // namespace

TEST(BenchRenderWorkloadsGL, ConcentrationMatchesIndependentAxisAngleImage)
{
    const auto settings =
        bench::render_condition_settings(RenderCondition::concentrated);
    auto context = open_context(settings.width, settings.height);
    if (!context)
        GTEST_SKIP() << context.error();
    auto transformed = concentration_input();
    bench::apply_render_condition(transformed, RenderCondition::concentrated,
                                  settings);
    const auto expected = concentration_expected();
    ASSERT_NO_FATAL_FAILURE(expect_records(transformed, expected));
    std::optional<trial::Resources> resources;
    ASSERT_NO_FATAL_FAILURE(render_scene(resources, transformed, settings));
    ASSERT_NO_FATAL_FAILURE(expect_attachment(*resources, 1280, 720));
    const auto actual = read_patch(*resources, 760, 350, 80, 48);
    ASSERT_NO_FATAL_FAILURE(expect_display_transfer(actual));
    ASSERT_NO_FATAL_FAILURE(render_scene(resources, expected, settings));
    expect_same_image(actual, read_patch(*resources, 760, 350, 80, 48));
    ASSERT_NO_FATAL_FAILURE(
        render_scene(resources, concentration_input(), settings));
    EXPECT_NE(actual.source, read_patch(*resources, 760, 350, 80, 48).source);
    expect_empty(*resources, 0, 0);
}

TEST(BenchRenderWorkloadsGL, MagnitudeTwoPointFiveMatchesExplicitRetainedSet)
{
    const auto settings =
        bench::render_condition_settings(RenderCondition::limiting_magnitude);
    ASSERT_DOUBLE_EQ(settings.limiting_magnitude, 2.5);
    auto context = open_context(settings.width, settings.height);
    if (!context)
        GTEST_SKIP() << context.error();
    const std::array stars{
        TrialStar{{-.25, 0, 1}, 1, {255, 128, 64}, {1, 2}},
        TrialStar{{0, 0, 1}, 2.5, {64, 255, 128}, {3, 4}},
        TrialStar{{.25, 0, 1}, 2.5001, {128, 64, 255}, {5, 6}},
        TrialStar{{.5, 0, 1}, 6, {255, 255, 255}, {7, 8}},
        TrialStar{{0, 0, -1}, -1, {255, 255, 255}, {9, 10}}};
    const std::array retained{stars[0], stars[1]};
    std::optional<trial::Resources> resources;
    ASSERT_NO_FATAL_FAILURE(render_scene(resources, stars, settings));
    const auto actual = read_patch(*resources, 536, 352, 304, 16);
    EXPECT_GT(read_patch(*resources, 640, 360, 1, 1).source.front()[1], 0);
    expect_empty(*resources, 730, 360);
    expect_empty(*resources, 820, 360);
    const TrialSettings reference_settings;
    ASSERT_NO_FATAL_FAILURE(
        render_scene(resources, retained, reference_settings));
    expect_same_image(actual, read_patch(*resources, 536, 352, 304, 16));
    ASSERT_NO_FATAL_FAILURE(expect_display_transfer(actual));
    ASSERT_NO_FATAL_FAILURE(render_scene(resources, stars, reference_settings));
    EXPECT_GT(read_patch(*resources, 730, 360, 1, 1).source.front()[0], 0);
    EXPECT_GT(read_patch(*resources, 820, 360, 1, 1).source.front()[0], 0);
}

TEST(BenchRenderWorkloadsGL, FullHdAttachmentsKeepPixelSizedCentralProfile)
{
    const auto settings =
        bench::render_condition_settings(RenderCondition::resolution);
    ASSERT_EQ(settings.width, 1920);
    ASSERT_EQ(settings.height, 1080);
    auto context = open_context(settings.width, settings.height);
    if (!context)
        GTEST_SKIP() << context.error();
    int surface_width{}, surface_height{};
    glfwGetFramebufferSize(glfwGetCurrentContext(), &surface_width,
                           &surface_height);
    ASSERT_EQ(surface_width, 1920);
    ASSERT_EQ(surface_height, 1080);
    const std::array stars{TrialStar{{0, 0, 1}, 0, {255, 128, 64}, {81, 9}}};
    std::optional<trial::Resources> resources;
    ASSERT_NO_FATAL_FAILURE(render_scene(resources, stars, TrialSettings{}));
    const auto reference = read_patch(*resources, 632, 352, 16, 16);
    ASSERT_NO_FATAL_FAILURE(expect_finite_nonempty(reference));
    ASSERT_NO_FATAL_FAILURE(expect_display_transfer(reference));
    // Resize the same uploaded star and production programs, as the condition's
    // only intended change is dimensions. Read 256 pixels, not a 1080p image.
    const auto resized =
        trial::resize(*resources, settings.width, settings.height);
    ASSERT_TRUE(resized) << resized.error();
    const auto drawn = trial::render(
        *resources, trial::State{settings, bench::replay_clocks()[0]});
    ASSERT_TRUE(drawn) << drawn.error();
    ASSERT_NO_FATAL_FAILURE(expect_attachment(*resources, 1920, 1080));
    const auto actual = read_patch(*resources, 952, 532, 16, 16);
    expect_same_pixel_profile(actual, reference);
    EXPECT_GT(read_patch(*resources, 960, 540, 1, 1).source.front()[0], 0);
    expect_empty(*resources, 0, 0);
    expect_empty(*resources, 1919, 1079);
    expect_empty(*resources, 968,
                 540); // Beyond the ~6.11-pixel support radius.
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}
