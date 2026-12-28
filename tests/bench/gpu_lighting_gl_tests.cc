#include "bench/gpu_lighting.hh"

#include "appearance_trial_private.hh"
#include "bench/gpu.hh"
#include "bench/gpu_kernels.hh"
#include "gpu_kernels_witness.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using msc::bench::GpuKernel;
    using msc::bench::KernelWork;
    using msc::bench::LightingReference;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    namespace bench = msc::bench;
    namespace trial = msc::render::trial;

    class BenchGpuLightingGL : public testing::Test
    {
    protected:
        bench::Metadata metadata;
        std::unique_ptr<bench::OffscreenContext> context;
        TrialSettings settings;
        void SetUp() override
        {
            settings.width = settings.height = 64;
            try
            {
                context =
                    std::make_unique<bench::OffscreenContext>(64, 64, metadata);
            }
            catch (const std::exception& error)
            {
                GTEST_SKIP() << error.what();
            }
        }
    };

    void append_lighting_extremes(std::vector<TrialStar>& stars)
    {
        for (const auto mag : {-100., 31., 100.})
            stars.push_back(
                {{0, 0, -1}, mag, {255, 128, 32}, {0xffffffffU, 0xffffffffU}});
        for (std::size_t n = 0; n < 16; ++n)
            stars.push_back({{0, .8, .6},
                             -29.875 + 59.75 * static_cast<double>(n) / 15,
                             {17, 211, 93},
                             {static_cast<unsigned>(n), 0x12345678U}});
        for (auto witness : bench::test::twinkle_witnesses)
        {
            witness.colour = {255, 128, 32};
            stars.push_back(witness);
        }
    }

    std::vector<TrialStar> curated_lighting()
    {
        using msc::core::astronomy::LinearRgb8;
        constexpr std::array colours{LinearRgb8{},
                                     LinearRgb8{128, 128, 128},
                                     LinearRgb8{255, 0, 0},
                                     LinearRgb8{0, 255, 0},
                                     LinearRgb8{0, 0, 255},
                                     LinearRgb8{255, 128, 1},
                                     LinearRgb8{255, 255, 255}};
        std::vector<TrialStar> stars;
        for (const auto edge : {-30.F, 1.F, 5.F, 30.F})
            for (const auto mag :
                 {std::nextafter(edge, -std::numeric_limits<float>::infinity()),
                  edge,
                  std::nextafter(edge, std::numeric_limits<float>::infinity())})
                for (const auto colour : colours)
                {
                    const auto n = stars.size();
                    const auto z =
                        static_cast<double>(static_cast<int>(n % 3) - 1);
                    stars.push_back({{0, 1 - std::abs(z), z},
                                     mag,
                                     colour,
                                     {static_cast<unsigned>(n), 0x80000000U}});
                }
        append_lighting_extremes(stars);
        return stars;
    }

    std::vector<float> capture(GpuKernel kind, std::span<const TrialStar> stars,
                               const TrialSettings& settings)
    {
        KernelWork work{kind, stars, settings};
        work.dispatch();
        auto output = work.readback();
        EXPECT_NO_THROW(work.validate(stars));
        work.dispatch();
        EXPECT_EQ(output, work.readback());
        EXPECT_NO_THROW(work.validate(stars));
        return output;
    }

    void expect_corruption_rejected(GpuKernel kind,
                                    std::span<const TrialStar> stars,
                                    const TrialSettings& settings,
                                    std::span<const float> output)
    {
        const LightingReference reference{kind, stars, settings};
        for (std::size_t channel = 0;
             channel < (kind == GpuKernel::magnitude_to_flux ? 1U : 3U);
             ++channel)
        {
            auto corrupt = std::vector<float>{output.begin(), output.end()};
            corrupt[corrupt.size() - 1 - channel] *= 16.F;
            EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
            corrupt[corrupt.size() - 1 - channel] =
                std::numeric_limits<float>::quiet_NaN();
            EXPECT_THROW(reference.validate(corrupt), std::runtime_error);
        }
    }

    struct Feedback
    {
        GLuint buffer{};
        Feedback()
        {
            glGenBuffers(1, &buffer);
        }
        Feedback(const Feedback&) = delete;
        Feedback& operator=(const Feedback&) = delete;
        ~Feedback()
        {
            glDeleteBuffers(1, &buffer);
        }
    };

    void
    original_uniforms(GLuint program, const TrialSettings& settings,
                      const msc::core::appearance::ScintillationFrame& frame)
    {
        glUseProgram(program);
        const auto uniform = [program](const char* name, double value)
        {
            glUniform1f(glGetUniformLocation(program, name),
                        static_cast<float>(value));
        };
        uniform("brightness", settings.brightness);
        uniform("strength", settings.twinkle.strength);
        uniform("zenith_fraction", settings.twinkle.zenith_fraction);
        uniform("colour_delay", settings.twinkle.colour_delay);
        glUniform3fv(glGetUniformLocation(program, "bands"),
                     static_cast<GLsizei>(frame.size()), frame.front().data());
    }

    std::string original_expression_source()
    {
        auto source = bench::kernel_vertex_source(GpuKernel::vertex_light);
        const std::string call{"kernel_light=vertex_light();"};
        const auto position = source.find(call);
        if (position == std::string::npos)
            throw std::runtime_error("Combined helper capture call missing");
        // Pre-extraction production expression, retaining left association.
        source.replace(position, call.size(),
                       "kernel_light=perceived_colour(catalogue_colour*twinkle("
                       "))*brightness*"
                       "pow(10.0,-0.4*clamp(magnitude,-30.0,30.0));");
        return source;
    }

    std::vector<float> capture_buffer(const trial::Resources& resources,
                                      const Feedback& feedback,
                                      std::size_t count)
    {
        std::vector<float> result(count * 3);
        const auto bytes =
            static_cast<GLsizeiptr>(result.size() * sizeof(float));
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, feedback.buffer);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, nullptr,
                     GL_STREAM_READ);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, feedback.buffer);
        glBindVertexArray(resources.vao);
        glEnable(GL_RASTERIZER_DISCARD);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArraysInstanced(GL_POINTS, 0, 1, resources.count);
        glEndTransformFeedback();
        glDisable(GL_RASTERIZER_DISCARD);
        glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, bytes,
                           result.data());
        return result;
    }

    std::vector<float> capture_expression(
        std::span<const TrialStar> stars, const TrialSettings& settings,
        const msc::core::appearance::ScintillationFrame& frame, bool original)
    {
        trial::Resources resources;
        Feedback feedback;
        const auto source = original
            ? original_expression_source()
            : bench::kernel_vertex_source(GpuKernel::vertex_light);
        const auto fragment =
            bench::kernel_fragment_source(GpuKernel::vertex_light);
        const auto initialized = trial::initialize(
            resources, stars, settings, source.c_str(), fragment.c_str());
        if (!initialized)
            throw std::runtime_error(initialized.error());
        const char* varying = "kernel_light";
        glTransformFeedbackVaryings(resources.stars, 1, &varying,
                                    GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(resources.stars);
        GLint linked{};
        glGetProgramiv(resources.stars, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
            throw std::runtime_error(
                "Original expression feedback link failed");
        original_uniforms(resources.stars, settings, frame);
        return capture_buffer(resources, feedback, stars.size());
    }
} // namespace

TEST_F(BenchGpuLightingGL, CuratedPackedThresholdsQualifyScalarAndRgbOutputs)
{
    const auto stars = curated_lighting();
    ASSERT_LE(stars.size(), 128);
    for (const auto kind :
         {GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
    {
        SCOPED_TRACE(static_cast<int>(kind));
        const auto output = capture(kind, stars, settings);
        EXPECT_EQ(output.size(),
                  stars.size() *
                      (kind == GpuKernel::magnitude_to_flux ? 1 : 3));
        expect_corruption_rejected(kind, stars, settings, output);
    }
    const auto flux = capture(GpuKernel::magnitude_to_flux, stars, settings);
    EXPECT_GT(flux[85],
              0); // magnitude 31 is packed, then shader-clamped to 30.
    EXPECT_EQ(flux[85], flux[86]);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuLightingGL, ComposedLightQualifiesTwinkleExtremesAndWitnesses)
{
    const auto stars = curated_lighting();
    for (const auto strength : {0., .12, 1.})
        for (const auto zenith : {0., .25, 1.})
            for (const auto delay : {0., .0015, .012, 1.})
            {
                SCOPED_TRACE(testing::Message()
                             << strength << ',' << zenith << ',' << delay);
                settings.twinkle = {strength, zenith, delay};
                const auto output =
                    capture(GpuKernel::vertex_light, stars, settings);
                expect_corruption_rejected(GpuKernel::vertex_light, stars,
                                           settings, output);
            }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuLightingGL,
       BrightnessUniformIsRestoredAfterRelinkAndProgramSwitch)
{
    const auto stars = curated_lighting();
    settings.brightness = 0;
    KernelWork dark{GpuKernel::vertex_light, stars, settings};
    dark.dispatch();
    EXPECT_EQ(dark.readback(), std::vector<float>(stars.size() * 3, 0));
    std::vector<float> unit;
    for (const auto brightness : {1., .01, 14., 1000.})
    {
        settings.brightness = brightness;
        const auto output = capture(GpuKernel::vertex_light, stars, settings);
        if (brightness == 1)
            unit = output;
        for (std::size_t i = 0; i < output.size(); ++i)
            // Two independently rounded products, no unit-sized floor.
            EXPECT_NEAR(output[i], unit[i] * brightness,
                        4 * std::numeric_limits<float>::epsilon() * unit[i] *
                            brightness);
    }
    dark.dispatch();
    EXPECT_EQ(dark.readback(), std::vector<float>(stars.size() * 3, 0));
    EXPECT_NO_THROW(dark.validate(stars));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuLightingGL, ChannelsKeysColourDelayAndHorizonChangeCombinedLight)
{
    std::array stars{
        TrialStar{{0, 1, 0}, 0, {255, 128, 32}, {0x12345678U, 0xabcdef01U}},
        TrialStar{{0, 1, 0}, 0, {255, 128, 32}, {0x12345678U, 0x2bcdef01U}},
        TrialStar{{0, 0, 1}, 0, {255, 128, 32}, {0x12345678U, 0xabcdef01U}}};
    const auto colour = capture(GpuKernel::perceived_colour, stars, settings);
    EXPECT_EQ(colour[0], 1.F);
    EXPECT_FLOAT_EQ(colour[1], 128.F / 255.F);
    EXPECT_FLOAT_EQ(colour[2], 32.F / 255.F);
    auto previous = capture(GpuKernel::vertex_light, stars, settings);
    EXPECT_NE(previous[1], previous[4]);
    EXPECT_NE(previous[1], previous[7]);
    settings.twinkle.colour_delay = 0;
    const auto achromatic = capture(GpuKernel::vertex_light, stars, settings);
    EXPECT_NE(previous[0], achromatic[0]);
    EXPECT_EQ(previous[1], achromatic[1]);
    settings.twinkle.strength = 0;
    const auto neutral = capture(GpuKernel::vertex_light, stars, settings);
    EXPECT_EQ(neutral[0], static_cast<float>(settings.brightness));
    EXPECT_EQ(neutral[0], neutral[3]);
    EXPECT_EQ(neutral[0], neutral[6]);
    stars[0].colour = {0, 255, 0};
    EXPECT_NE(neutral, capture(GpuKernel::vertex_light, stars, settings));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuLightingGL,
       OriginalExpressionAndSharedHelperQualifyIndependently)
{
    const auto stars = curated_lighting();
    for (const auto strength : {0., .12, 1.})
    {
        settings.twinkle.strength = strength;
        const LightingReference reference{GpuKernel::vertex_light, stars,
                                          settings};
        const auto frame =
            msc::core::appearance::scintillation_frame(17.125, 1.0 / 30);
        const auto original = capture_expression(stars, settings, frame, true);
        const auto extracted =
            capture(GpuKernel::vertex_light, stars, settings);
        EXPECT_EQ(original.size(), extracted.size());
        EXPECT_NO_THROW(reference.validate(original));
        EXPECT_NO_THROW(reference.validate(extracted));
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuLightingGL,
       ExposureEndpointsQualifyOriginalAndExtractedExpressions)
{
    const auto stars = curated_lighting();
    for (const auto seconds : {0., 17.125})
        for (const auto exposure : {0., 1.0 / 30, 17.125, 1000.})
        {
            SCOPED_TRACE(testing::Message() << seconds << ',' << exposure);
            const auto frame =
                msc::core::appearance::scintillation_frame(seconds, exposure);
            const LightingReference reference{GpuKernel::vertex_light, stars,
                                              settings, frame};
            for (const auto original : {false, true})
                EXPECT_NO_THROW(reference.validate(
                    capture_expression(stars, settings, frame, original)));
        }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}
