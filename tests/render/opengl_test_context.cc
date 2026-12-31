#include "opengl_test_context.hh"

#include "appearance_trial_private.hh"
#include "appearance_trial_shaders.hh"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <span>
#include <string>

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

namespace msc::render::test
{
    namespace
    {
        std::string provider_error()
        {
            const char* description{};
            const auto code = glfwGetError(&description);
            return std::to_string(code) + ": " +
                (description != nullptr ? description : "no provider detail");
        }
    } // namespace

    std::expected<void, std::string> OpenGlContext::open()
    {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
        if (glfwInit() != GLFW_TRUE)
            return std::unexpected{"GLFW NULL provider unavailable: " +
                                   provider_error()};
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_ALPHA_BITS, 8);
        // The fixed EGL pbuffer also accommodates the bounded resize test.
        window.handle =
            glfwCreateWindow(96, 80, "MSC GL tests", nullptr, nullptr);
        if (window.handle == nullptr)
            return std::unexpected{"NULL/EGL OpenGL 3.3 unavailable: " +
                                   provider_error()};
        glfwMakeContextCurrent(window.handle);
        if (glfwGetCurrentContext() != window.handle)
            return std::unexpected{"EGL current context unavailable: " +
                                   provider_error()};
        if (gladLoadGL(glfwGetProcAddress) == 0 || !GLAD_GL_VERSION_3_3)
            return std::unexpected{
                "EGL provider lacks OpenGL 3.3 entry points"};
        glReadBuffer(GL_FRONT);
        state.settings.width = 64;
        state.settings.height = 64;
        trial::install_controls(window.handle, state);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return {};
    }

    void OpenGlContext::initialize_scene(std::span<const TrialStar> stars)
    {
        initialize_scene(stars, trial::star_vertex);
    }

    void OpenGlContext::initialize_scene(std::span<const TrialStar> stars,
                                         const char* vertex_source)
    {
        initialize_scene(stars, vertex_source, trial::star_fragment);
    }

    void OpenGlContext::initialize_scene(std::span<const TrialStar> stars,
                                         const char* vertex_source,
                                         const char* fragment_source)
    {
        resources.reset();
        auto& target = resources.emplace();
        const auto initialized = trial::initialize(
            target, stars, state.settings, vertex_source, fragment_source);
        ASSERT_TRUE(initialized) << initialized.error();
        const auto resized =
            trial::resize(target, state.settings.width, state.settings.height);
        ASSERT_TRUE(resized) << resized.error();
    }

    void OpenGlContext::draw()
    {
        const auto rendered = trial::render(*resources, state);
        ASSERT_TRUE(rendered) << rendered.error();
    }

    void OpenGlContext::toggle_picture()
    {
        // Exercise the installed production Space handler without a display or
        // synthesizing platform events. Restore it before invoking it.
        const auto callback = glfwSetKeyCallback(window.handle, nullptr);
        ASSERT_NE(callback, nullptr);
        glfwSetKeyCallback(window.handle, callback);
        callback(window.handle, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
    }

    Pixels OpenGlContext::pixels() const
    {
        const auto size = static_cast<std::size_t>(resources->width) *
            static_cast<std::size_t>(resources->height) * 4;
        Pixels result(size);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadPixels(0, 0, resources->width, resources->height, GL_RGBA,
                     GL_UNSIGNED_BYTE, result.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return result;
    }

    SourcePixel OpenGlContext::source_pixel(int x, int y) const
    {
        SourcePixel result{};
        glBindFramebuffer(GL_READ_FRAMEBUFFER, resources->framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(x, y, 1, 1, GL_RGB, GL_FLOAT, result.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return result;
    }

    std::array<double, 3> reference_light(const TrialStar& star,
                                          const trial::State& state,
                                          bool neutral)
    {
        if (star.enu.z() <= 0 ||
            star.magnitude > state.settings.limiting_magnitude)
            return {};
        const auto frame = core::appearance::scintillation_frame(
            state.clock.seconds(), state.clock.exposure());
        const auto gain = neutral
            ? std::array{1.0, 1.0, 1.0}
            : core::appearance::sample_twinkle(star.animation_key, frame,
                                               star.enu.z(),
                                               state.settings.twinkle);
        std::array light{star.colour.red / 255.0 * gain[0],
                         star.colour.green / 255.0 * gain[1],
                         star.colour.blue / 255.0 * gain[2]};
        const auto t = std::clamp((star.magnitude - 1.0) / 4.0, 0.0, 1.0);
        const auto saturation = 1.0 - t * t * (3.0 - 2.0 * t);
        const auto luminance =
            0.2126 * light[0] + 0.7152 * light[1] + 0.0722 * light[2];
        const auto brightness =
            state.settings.brightness * std::pow(10.0, -0.4 * star.magnitude);
        std::ranges::transform(
            light, light.begin(),
            [brightness, luminance, saturation](double channel)
            {
                return brightness *
                    (luminance + saturation * (channel - luminance));
            });
        return light;
    }

    double encode_srgb(double linear)
    {
        return linear <= 0.0031308
            ? 12.92 * linear
            : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
    }

    void expect_display_transfer(const SourcePixel& source,
                                 const DisplayPixel& display)
    {
        // Documented viewer transfer: L/(1+max(R,G,B)), then the standard
        // piecewise sRGB OETF. The source attachment is linear RGBA32F.
        const auto denominator = 1.0 + *std::ranges::max_element(source);
        for (std::size_t channel = 0; channel < source.size(); ++channel)
        {
            SCOPED_TRACE(testing::Message() << "channel=" << channel);
            const auto expected =
                255 * encode_srgb(source[channel] / denominator);
            // At least 8-bit colour: allow one LSB for framebuffer rounding
            // /dither plus one for float transfer and readback rounding.
            // This is a transfer check, not a cross-driver image hash.
            EXPECT_NEAR(display[channel], expected, 2.0);
        }
        EXPECT_EQ(display[3], 255);
    }

    DisplayPixel display_pixel(int x, int y)
    {
        DisplayPixel result{};
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return result;
    }
} // namespace msc::render::test
