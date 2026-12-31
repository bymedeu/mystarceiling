#include "bench/gpu_kernels.hh"

#include "appearance_trial_private.hh"
#include "bench/gpu_lighting.hh"

#include <glad/gl.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace msc::bench
{
    namespace
    {
        std::size_t multiply(std::size_t a, std::size_t b)
        {
            if (b && a > std::numeric_limits<std::size_t>::max() / b)
                throw std::runtime_error("GPU kernel allocation size overflow");
            return a * b;
        }

        GLsizeiptr gl_bytes(std::size_t scalars)
        {
            const auto bytes = multiply(scalars, sizeof(float));
            if (bytes > static_cast<std::size_t>(
                            std::numeric_limits<GLsizeiptr>::max()))
                throw std::runtime_error(
                    "GPU kernel buffer exceeds GLsizeiptr");
            return static_cast<GLsizeiptr>(bytes);
        }

        void require_gl()
        {
            if (glGetError() != GL_NO_ERROR)
                throw std::runtime_error("GPU kernel OpenGL operation failed");
        }

        void uniform(GLuint program, const char* name, double value)
        {
            glUniform1f(glGetUniformLocation(program, name),
                        static_cast<float>(value));
        }

        bool valid_settings(GpuKernel kernel, render::TrialSettings settings)
        {
            // Zero light is a benchmark correctness boundary; the public
            // viewer brightness range remains unchanged.
            if (lighting_kernel(kernel) && settings.brightness == 0)
                settings.brightness = .01;
            return render::valid_trial_settings(settings);
        }
    } // namespace

    std::size_t planned_kernel_bytes(std::size_t count)
    {
        if (count >
            static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
            throw std::runtime_error("GPU kernel count exceeds GLsizei");
        const auto output = multiply(count, 4 * 6);
        (void)gl_bytes(output);
        const auto per_star = sizeof(render::TrialStar) +
            render::trial::instance_stride() + 2 * 4 * 6 * sizeof(float);
        const auto fixture_and_feedback = multiply(count, per_star);
        constexpr std::size_t attachment = 1280 * 720 * 4 * sizeof(float);
        constexpr auto reference = sizeof(std::optional<LightingReference>);
        if (fixture_and_feedback >
            std::numeric_limits<std::size_t>::max() - attachment - reference)
            throw std::runtime_error("GPU kernel allocation size overflow");
        // Image readback coexists with its RGBA32F attachment. The larger
        // vertex bound reserves 24 floats/star each for feedback and readback;
        // new lighting needs at most 3 each. Add the bounded owning reference
        // explicitly, including its disengaged storage in legacy KernelWork.
        return std::max(fixture_and_feedback + attachment + reference,
                        2 * attachment + reference);
    }

    KernelWork::Feedback::~Feedback()
    {
        glDeleteBuffers(1, &buffer);
    }

    KernelWork::KernelWork(GpuKernel kernel,
                           std::span<const render::TrialStar> stars,
                           const render::TrialSettings& settings) :
        kernel_{kernel}, settings_{settings}
    {
        const auto descriptor = kernel_descriptor(kernel);
        if (!valid_settings(kernel, settings) ||
            (vertex_kernel(kernel) && stars.empty()))
            throw std::runtime_error("Invalid GPU kernel workload");
        (void)planned_kernel_bytes(stars.size());
        evaluations_ = vertex_kernel(kernel)
            ? multiply(stars.size(), descriptor.evaluations_per_star)
            : multiply(static_cast<std::size_t>(settings.width),
                       static_cast<std::size_t>(settings.height));
        scalar_count_ = multiply(evaluations_, descriptor.output_components);
        vertices_per_star_ =
            static_cast<GLsizei>(descriptor.evaluations_per_star);
        if (lighting_kernel(kernel))
            lighting_reference_.emplace(kernel, stars, settings);
        initialize(stars);
    }

    void KernelWork::initialize(std::span<const render::TrialStar> stars)
    {
        const auto vertex = kernel_vertex_source(kernel_);
        const auto fragment = kernel_fragment_source(kernel_);
        auto initialization_settings = settings_;
        if (lighting_kernel(kernel_) && initialization_settings.brightness == 0)
            initialization_settings.brightness = .01;
        const auto initialized = render::trial::initialize(
            resources_, stars, initialization_settings, vertex.c_str(),
            fragment.c_str());
        if (!initialized)
            throw std::runtime_error(initialized.error());
        const auto resized = render::trial::resize(resources_, settings_.width,
                                                   settings_.height);
        if (!resized)
            throw std::runtime_error(resized.error());
        if (vertex_kernel(kernel_))
            prepare_feedback();
        uniforms();
        require_gl();
    }

    void KernelWork::prepare_feedback()
    {
        const auto varyings = kernel_descriptor(kernel_).feedback_varyings;
        glTransformFeedbackVaryings(resources_.stars,
                                    static_cast<GLsizei>(varyings.size()),
                                    varyings.data(), GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(resources_.stars);
        GLint linked{};
        glGetProgramiv(resources_.stars, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            std::array<char, 4096> log{};
            glGetProgramInfoLog(resources_.stars,
                                static_cast<GLsizei>(log.size()), nullptr,
                                log.data());
            throw std::runtime_error(std::string{"GPU kernel feedback link: "} +
                                     log.data());
        }
        glGenBuffers(1, &feedback_.buffer);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, feedback_.buffer);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, gl_bytes(scalar_count_),
                     nullptr, GL_STREAM_READ);
    }

    void KernelWork::uniforms() const
    {
        const auto program = resources_.stars;
        glUseProgram(program);
        render::trial::initialize_rays(program, settings_);
        glUniform2f(glGetUniformLocation(program, "framebuffer_size"),
                    static_cast<float>(settings_.width),
                    static_cast<float>(settings_.height));
        uniform(program, "support_radius", kernel_support(settings_));
        uniform(program, "brightness", settings_.brightness);
        uniform(program, "limiting_magnitude", settings_.limiting_magnitude);
        uniform(program, "core_width", settings_.core_width);
        uniform(program, "halo_width", settings_.halo_width);
        uniform(program, "halo_fraction", settings_.halo_fraction);
        uniform(program, "ray_fraction", settings_.ray_fraction);
        uniform(program, "ray_length", settings_.ray_length);
        uniform(program, "ray_width", settings_.ray_width);
        uniform(program, "strength", settings_.twinkle.strength);
        uniform(program, "zenith_fraction", settings_.twinkle.zenith_fraction);
        uniform(program, "colour_delay", settings_.twinkle.colour_delay);
        const auto frame = core::appearance::scintillation_frame(
            gpu_kernel_time_seconds, gpu_kernel_exposure_seconds);
        glUniform3fv(glGetUniformLocation(program, "bands"),
                     static_cast<GLsizei>(frame.size()), frame.front().data());
    }

    void KernelWork::dispatch() const
    {
        glUseProgram(resources_.stars);
        glBindVertexArray(resources_.vao);
        if (vertex_kernel(kernel_))
        {
            glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, feedback_.buffer);
            glEnable(GL_RASTERIZER_DISCARD);
            glBeginTransformFeedback(GL_POINTS);
            glDrawArraysInstanced(GL_POINTS, 0, vertices_per_star_,
                                  resources_.count);
            glEndTransformFeedback();
            glDisable(GL_RASTERIZER_DISCARD);
        }
        else
        {
            glBindFramebuffer(GL_FRAMEBUFFER, resources_.framebuffer);
            glViewport(0, 0, settings_.width, settings_.height);
            glDisable(GL_BLEND);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }

    std::size_t KernelWork::evaluations() const noexcept
    {
        return evaluations_;
    }

    std::vector<float> KernelWork::readback() const
    {
        std::vector<float> output(scalar_count_);
        if (vertex_kernel(kernel_))
        {
            glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, feedback_.buffer);
            glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0,
                               gl_bytes(scalar_count_), output.data());
        }
        else
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, resources_.framebuffer);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glReadPixels(0, 0, settings_.width, settings_.height, GL_RGBA,
                         GL_FLOAT, output.data());
        }
        require_gl();
        return output;
    }

    std::array<KernelRay, 24> KernelWork::ray_inputs() const
    {
        std::array<KernelRay, 24> rays{};
        if (kernel_ != GpuKernel::rays)
            return rays;
        for (std::size_t i = 0; i < rays.size(); ++i)
        {
            const auto name = "rays[" + std::to_string(i) + ']';
            glGetUniformfv(resources_.stars,
                           glGetUniformLocation(resources_.stars, name.c_str()),
                           rays[i].data());
        }
        require_gl();
        return rays;
    }

    void KernelWork::validate(std::span<const render::TrialStar> stars) const
    {
        const auto output = readback();
        if (lighting_reference_)
            return lighting_reference_->validate(output);
        const auto rays = ray_inputs();
        validate_kernel_output(kernel_, stars, settings_, output, rays);
    }
} // namespace msc::bench
