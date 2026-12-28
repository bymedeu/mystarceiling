#include "bench/gpu_kernels.hh"

#include "gpu_kernels_witness.hh"

#include "appearance_trial_private.hh"
#include "appearance_trial_shaders.hh"
#include "bench/gpu.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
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
#include <string_view>
#include <vector>

namespace
{
    using msc::bench::GpuKernel;
    using msc::bench::KernelWork;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    namespace bench = msc::bench;
    namespace appearance = msc::core::appearance;
    namespace trial = msc::render::trial;

    struct CaptureBuffer
    {
        GLuint id{};
        CaptureBuffer()
        {
            glGenBuffers(1, &id);
        }
        CaptureBuffer(const CaptureBuffer&) = delete;
        CaptureBuffer& operator=(const CaptureBuffer&) = delete;
        ~CaptureBuffer()
        {
            glDeleteBuffers(1, &id);
        }
    };

    void scalar_uniform(GLuint program, const char* name, double value)
    {
        glUniform1f(glGetUniformLocation(program, name),
                    static_cast<float>(value));
    }

    void production_uniforms(GLuint program, const TrialSettings& settings)
    {
        glUseProgram(program);
        glUniform2f(glGetUniformLocation(program, "framebuffer_size"),
                    static_cast<float>(settings.width),
                    static_cast<float>(settings.height));
        scalar_uniform(program, "support_radius",
                       bench::kernel_support(settings));
        scalar_uniform(program, "limiting_magnitude",
                       settings.limiting_magnitude);
        scalar_uniform(program, "brightness", settings.brightness);
        scalar_uniform(program, "strength", settings.twinkle.strength);
        scalar_uniform(program, "zenith_fraction",
                       settings.twinkle.zenith_fraction);
        scalar_uniform(program, "colour_delay", settings.twinkle.colour_delay);
        const auto frame = appearance::scintillation_frame(
            bench::gpu_kernel_time_seconds, bench::gpu_kernel_exposure_seconds);
        glUniform3fv(glGetUniformLocation(program, "bands"),
                     static_cast<GLsizei>(frame.size()), frame.front().data());
    }

    std::string pre_extraction_vertex()
    {
        std::string source{trial::star_vertex};
        const auto helpers = source.find("float magnitude_flux()");
        source.erase(helpers, source.find("void main()", helpers) - helpers);
        constexpr std::string_view call{"star_light=vertex_light();"};
        source.replace(source.find(call), call.size(),
                       "star_light=perceived_colour(catalogue_colour*twinkle())"
                       "*brightness*\n"
                       "        pow(10.0,-0.4*clamp(magnitude,-30.0,30.0));");
        return source;
    }

    std::vector<float> capture_production(std::span<const TrialStar> stars,
                                          const TrialSettings& settings,
                                          const std::string& source)
    {
        trial::Resources resources;
        const auto ready = trial::initialize(
            resources, stars, settings, source.c_str(), trial::star_fragment);
        if (!ready)
            throw std::runtime_error(ready.error());
        const char* varying = "star_light";
        glTransformFeedbackVaryings(resources.stars, 1, &varying,
                                    GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(resources.stars);
        GLint linked{};
        glGetProgramiv(resources.stars, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
            throw std::runtime_error("Production light capture link failed");
        production_uniforms(resources.stars, settings);
        std::vector<float> output(stars.size() * 4 * 3);
        const auto bytes =
            static_cast<GLsizeiptr>(output.size() * sizeof(float));
        CaptureBuffer buffer;
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buffer.id);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, nullptr,
                     GL_STREAM_READ);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer.id);
        glBindVertexArray(resources.vao);
        glEnable(GL_RASTERIZER_DISCARD);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArraysInstanced(GL_POINTS, 0, 4, resources.count);
        glEndTransformFeedback();
        glDisable(GL_RASTERIZER_DISCARD);
        glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, bytes,
                           output.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return output;
    }

    class BenchGpuKernels : public testing::Test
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

    void expect_twinkle(std::span<const TrialStar> stars,
                        const TrialSettings& settings,
                        std::span<const float> output)
    {
        const auto frame = appearance::scintillation_frame(17.125, 1.0 / 30);
        ASSERT_EQ(output.size(), stars.size() * 3);
        for (std::size_t i = 0; i < stars.size(); ++i)
        {
            const auto uploaded_z = static_cast<float>(stars[i].enu.z());
            const auto expected = appearance::sample_twinkle(
                stars[i].animation_key, frame, uploaded_z, settings.twinkle);
            for (std::size_t c = 0; c < 3; ++c)
                EXPECT_NEAR(output[3 * i + c], expected[c], 2e-5);
        }
    }
    void expect_gain_range(std::span<const float> output, double strength)
    {
        for (const auto gain : output)
        {
            EXPECT_GE(gain, .1F - 4 * std::numeric_limits<float>::epsilon());
            EXPECT_LE(gain, 1.9F + 4 * std::numeric_limits<float>::epsilon());
            if (strength == 0)
            {
                EXPECT_EQ(gain, 1.F);
            }
        }
    }
} // namespace

TEST_F(BenchGpuKernels, ExtractedProductionLightMatchesOriginalInlineExpression)
{
    auto stars = bench::kernel_fixture(37);
    stars.push_back(
        {{0, 0, 1}, -100, {255, 0, 128}, {0xffffffffU, 0x80000000U}});
    stars.push_back({{0, 0, 1}, 2, {0, 0, 0}, {1, 2}});
    stars.push_back({{0, 1, 0}, 1, {128, 128, 128}, {3, 4}});
    const auto original = pre_extraction_vertex();
    for (const auto brightness : {0., .01, 14., 1000.})
        for (const auto strength : {0., .12, 1.})
        {
            SCOPED_TRACE(testing::Message() << brightness << ", " << strength);
            settings.brightness = brightness;
            settings.twinkle = {strength, .25, .0015};
            const auto before = capture_production(stars, settings, original);
            const auto after =
                capture_production(stars, settings, trial::star_vertex);
            ASSERT_EQ(before.size(), after.size());
            // Same native pow/twinkle expressions: allow float dot/mix/product
            // rounding across extraction, scaled to light (zero stays exact).
            for (std::size_t i = 0; i < before.size(); ++i)
                EXPECT_NEAR(after[i], before[i],
                            64 * std::numeric_limits<float>::epsilon() *
                                std::abs(before[i]));
        }
}

TEST_F(BenchGpuKernels,
       LightingFeedbackHasScalarOrRgbShapeAndOneEvaluationPerStar)
{
    const auto stars = bench::kernel_fixture(37);
    for (const auto kind :
         {GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
    {
        KernelWork work{kind, stars, settings};
        EXPECT_EQ(work.evaluations(), stars.size());
        EXPECT_EQ(work.evaluations() * bench::gpu_kernel_dispatches, 592);
        work.dispatch();
        auto output = work.readback();
        EXPECT_EQ(output.size(),
                  stars.size() *
                      bench::kernel_descriptor(kind).output_components);
        EXPECT_NO_THROW(work.validate(stars));
        work.dispatch();
        EXPECT_EQ(output, work.readback());
        output.pop_back();
        EXPECT_THROW(
            bench::validate_kernel_output(kind, stars, settings, output),
            std::runtime_error);
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels,
       CombinedLightRestoresBrightnessAfterRelinkAndProgramSwitch)
{
    const std::array stars{TrialStar{{0, 0, 1}, 0, {255, 128, 0}, {1, 2}}};
    settings.twinkle.strength = 0;
    settings.brightness = 2;
    KernelWork first{GpuKernel::vertex_light, stars, settings};
    first.dispatch();
    const auto first_light = first.readback();
    ASSERT_EQ(first_light.size(), 3);
    EXPECT_EQ(first_light[0], 2.F);
    EXPECT_NEAR(first_light[1], 2.F * 128.F / 255.F,
                2 * std::numeric_limits<float>::epsilon());
    EXPECT_EQ(first_light[2], 0.F);
    settings.brightness = 4;
    {
        KernelWork second{GpuKernel::vertex_light, stars, settings};
        second.dispatch();
        const auto second_light = second.readback();
        ASSERT_EQ(second_light.size(), first_light.size());
        for (std::size_t c = 0; c < first_light.size(); ++c)
            EXPECT_EQ(second_light[c], 2 * first_light[c]);
    }
    first.dispatch();
    EXPECT_EQ(first.readback(), first_light);
    EXPECT_NO_THROW(first.validate(stars));
    settings.brightness = 0;
    KernelWork zero{GpuKernel::vertex_light, stars, settings};
    zero.dispatch();
    EXPECT_EQ(zero.readback(), (std::vector<float>(3, 0)));
    EXPECT_NO_THROW(zero.validate(stars));
}

TEST_F(BenchGpuKernels,
       ZeroBrightnessInitializesOnlyPrivateLightingAndKeepsPublicRange)
{
    const auto stars = bench::kernel_fixture(8);
    settings.brightness = 0;
    EXPECT_FALSE(msc::render::valid_trial_settings(settings));
    for (const auto kind :
         {GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
    {
        KernelWork work{kind, stars, settings};
        work.dispatch();
        EXPECT_NO_THROW(work.validate(stars));
        if (kind == GpuKernel::vertex_light)
        {
            EXPECT_EQ(work.readback(), std::vector<float>(stars.size() * 3, 0));
        }
    }
    EXPECT_THROW((KernelWork{GpuKernel::twinkle, stars, settings}),
                 std::runtime_error);
    EXPECT_FALSE(msc::render::valid_trial_settings(settings));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels,
       ProjectionCapturesFourPackedVerticesPerStarAndAllBoundaries)
{
    const auto stars = bench::kernel_fixture(37);
    KernelWork work{GpuKernel::project_visibility, stars, settings};
    EXPECT_EQ(work.evaluations(), 4 * stars.size());
    EXPECT_EQ(work.evaluations() * bench::gpu_kernel_dispatches, 2368);
    work.dispatch();
    auto output = work.readback();
    ASSERT_EQ(output.size(), stars.size() * 24);
    EXPECT_NO_THROW(work.validate(stars));
    for (std::size_t i = 0; i < stars.size(); ++i)
        for (unsigned c = 0; c < 4; ++c)
        {
            const auto p = bench::reference_projection(stars[i], c, settings);
            for (std::size_t k = 0; k < p.size(); ++k)
                EXPECT_NEAR(output[i * 24 + c * 6 + k], p[k],
                            64 * std::numeric_limits<float>::epsilon() *
                                (1 + std::abs(p[k])));
        }
    // Deliberately corrupt a late corner, beyond the former sampled prefix.
    output[33 * 24 + 3 * 6] += 1;
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::project_visibility,
                                               stars, settings, output),
                 std::runtime_error);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels, TwinkleMatchesCpuForKeysElevationsAndColourDelays)
{
    auto stars = bench::kernel_fixture(37);
    stars[32] = {{0, 0, 1}, 0, {}, {0x12345678, 0xabcdef01}};
    stars[33] = {{0, 1, 0}, 0, {}, stars[32].animation_key};
    stars[34] = stars[33];
    stars[34].animation_key.high ^= 0x80000000U;
    for (const auto delay : {0., .0015, .012})
    {
        settings.twinkle.colour_delay = delay;
        KernelWork work{GpuKernel::twinkle, stars, settings};
        EXPECT_EQ(work.evaluations(), stars.size());
        EXPECT_EQ(work.evaluations() * bench::gpu_kernel_dispatches, 592);
        work.dispatch();
        const auto first = work.readback();
        expect_twinkle(stars, settings, first);
        work.dispatch();
        EXPECT_EQ(first, work.readback());
        EXPECT_NE(first[33 * 3 + 1], first[34 * 3 + 1]);
        EXPECT_NE(first[32 * 3 + 1], first[33 * 3 + 1]);
        EXPECT_FLOAT_EQ(first[32 * 3], first[32 * 3 + 2]);
        if (delay == 0)
            EXPECT_FLOAT_EQ(first[33 * 3], first[33 * 3 + 2]);
        else
            EXPECT_NE(first[33 * 3], first[33 * 3 + 2]);
        EXPECT_NO_THROW(work.validate(stars));
    }
}

TEST_F(BenchGpuKernels, FullSceneWitnessesAcrossTwinkleParameterRange)
{
    auto stars = bench::kernel_fixture(37);
    stars.insert(stars.end(), bench::test::twinkle_witnesses.begin(),
                 bench::test::twinkle_witnesses.end());
    // Keep the realistic prefix and append the rare full-scene witnesses.
    // Endpoints include identity and steepest response, zenith and horizon,
    // achromatic and maximum legal chromatic phase delay.
    for (const auto strength : {0., .12, 1.})
        for (const auto zenith : {0., .25, 1.})
            for (const auto delay : {0., .0015, .012, 1.})
            {
                SCOPED_TRACE(testing::Message()
                             << strength << ", " << zenith << ", " << delay);
                settings.twinkle = {strength, zenith, delay};
                KernelWork work{GpuKernel::twinkle, stars, settings};
                work.dispatch();
                auto output = work.readback();
                ASSERT_NO_THROW(bench::validate_kernel_output(
                    GpuKernel::twinkle, stars, settings, output));
                ASSERT_EQ(output.size(), stars.size() * 3);
                expect_gain_range(output, strength);
                // Reject a 1% corruption in each channel of the final witness,
                // even at maximum strength/delay (the largest error envelope).
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    auto corrupt = output;
                    corrupt[output.size() - 3 + channel] += .01F;
                    EXPECT_THROW(
                        bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                      settings, corrupt),
                        std::runtime_error);
                }
            }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels, RelinkRestoresUniformsAndDispatchSelectsItsOwnProgram)
{
    const auto stars = bench::kernel_fixture(8);
    KernelWork projection{GpuKernel::project_visibility, stars, settings};
    settings.twinkle.strength = 0;
    KernelWork identity{GpuKernel::twinkle, stars, settings};
    identity.dispatch();
    EXPECT_EQ(identity.readback(), std::vector<float>(24, 1));
    projection.dispatch();
    EXPECT_NO_THROW(projection.validate(stars));
    settings.twinkle.strength = .12;
    {
        KernelWork other{GpuKernel::twinkle, stars, settings};
        other.dispatch();
        expect_twinkle(stars, settings, other.readback());
    }
    // The previously bound program was just deleted: dispatch must bind
    // identity.
    identity.dispatch();
    EXPECT_EQ(identity.readback(), std::vector<float>(24, 1));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels,
       FragmentKernelsMatchEveryPixelForCoreHaloAndThreeRayCounts)
{
    for (const auto ray_count : {4, 12, 24})
    {
        settings.ray_count = ray_count;
        for (const auto kind : {GpuKernel::core_halo, GpuKernel::rays})
        {
            KernelWork work{kind, {}, settings};
            EXPECT_EQ(work.evaluations(), 4096);
            EXPECT_EQ(work.evaluations() * bench::gpu_kernel_dispatches, 65536);
            work.dispatch();
            auto output = work.readback();
            ASSERT_EQ(output.size(), 4096 * 4);
            EXPECT_NO_THROW(work.validate({}));
            work.dispatch();
            EXPECT_EQ(output, work.readback());
            const auto rays = work.ray_inputs();
            output[4 * 3137] += 1;
            EXPECT_THROW(
                bench::validate_kernel_output(kind, {}, settings, output, rays),
                std::runtime_error);
            output.pop_back();
            EXPECT_THROW(
                bench::validate_kernel_output(kind, {}, settings, output, rays),
                std::runtime_error);
        }
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuKernels, RayUniformsHaveNormalizedDirectionsWeightsAndCount)
{
    for (const auto ray_count : {4, 12, 24})
    {
        settings.ray_count = ray_count;
        KernelWork work{GpuKernel::rays, {}, settings};
        const auto rays = work.ray_inputs();
        double weight{};
        for (int i = 0; i < ray_count; ++i)
        {
            const auto& ray = rays[static_cast<std::size_t>(i)];
            EXPECT_NEAR(std::hypot(ray[0], ray[1]), 1, 2e-7);
            EXPECT_GE(ray[2], .4F);
            EXPECT_LE(ray[2], 1.F);
            EXPECT_GT(ray[3], 0);
            weight += ray[3];
        }
        EXPECT_NEAR(weight, 1, 2e-7);
        for (std::size_t i = static_cast<std::size_t>(ray_count);
             i < rays.size(); ++i)
            EXPECT_EQ(rays[i], (bench::KernelRay{}));
        work.dispatch();
        EXPECT_THROW(bench::validate_kernel_output(GpuKernel::rays, {},
                                                   settings, work.readback()),
                     std::runtime_error);
    }
}
