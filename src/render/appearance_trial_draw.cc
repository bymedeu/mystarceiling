#include <cstdint>
#include <expected>
#include <glad/gl.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <string>
#include "appearance_trial_playback.hh"
#include "appearance_trial_private.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

namespace msc::render::trial
{
    namespace
    {
        void matrix_uniform(GLint location, const std::array<double, 9>& values)
        {
            std::array<GLfloat, 9> matrix{};
            std::ranges::transform(values, matrix.begin(), [](double value)
                                   { return static_cast<GLfloat>(value); });
            glUniformMatrix3fv(location, 1, GL_FALSE, matrix.data());
        }

        void uniform(GLuint program, const char* name, double value)
        {
            glUniform1f(glGetUniformLocation(program, name),
                        static_cast<float>(value));
        }

        double set_view(const Resources& resources, const State& state)
        {
            if (state.playback == nullptr)
                return state.settings.limiting_magnitude;
            const auto& camera = state.playback->camera();
            matrix_uniform(resources.sky_rotation, state.playback->rotation());
            matrix_uniform(resources.camera_frame, camera.frame());
            const auto base = std::min(
                {6.0, state.settings.limiting_magnitude, resources.faintest});
            const auto limit =
                std::lerp(base, resources.faintest, camera.depth());
            // Display compression changes flux only. Catalogue magnitude
            // still drives admission and the existing colour approximation.
            const auto slope = limit > 8 ? 2 / (limit - 6) : 1;
            glUniform2f(resources.camera_lens,
                        static_cast<float>(camera.focal()),
                        static_cast<float>(slope));
            return limit;
        }

        GLsizei display_count(const Resources& resources, const State& state,
                              float cutoff)
        {
            const auto& first = resources.playback_block_magnitudes;
            // GLSL may flush subnormals to zero during the cutoff comparison.
            if (state.playback == nullptr || first.empty() ||
                !std::isfinite(cutoff) ||
                std::abs(cutoff) < std::numeric_limits<float>::min())
                return resources.count;

            // Only skip instances already rejected by this playback display
            // shader. Retain the full buffer for other uses, including
            // lighting.
            const auto blocks = static_cast<std::size_t>(
                std::ranges::upper_bound(first, cutoff) - first.begin());
            const auto total = static_cast<std::size_t>(resources.count);
            if (blocks > total / magnitude_block_size)
                return resources.count;
            return static_cast<GLsizei>(blocks * magnitude_block_size);
        }

        void set_profile(GLuint program, const TrialSettings& s, float limit)
        {
            uniform(program, "brightness", s.brightness);
            glUniform1f(glGetUniformLocation(program, "limiting_magnitude"),
                        limit);
            uniform(program, "core_width", s.core_width);
            uniform(program, "halo_width", s.halo_width);
            uniform(program, "halo_fraction", s.halo_fraction);
            uniform(program, "ray_fraction", s.ray_fraction);
            uniform(program, "ray_width", s.ray_width);
            uniform(program, "ray_length", s.ray_length);
            const auto sigma = std::max(
                {s.core_width, s.halo_width, s.ray_length, s.ray_width});
            const auto radius =
                s.support_sigma * std::sqrt(sigma * sigma + 1.0 / 12);
            uniform(program, "support_radius", radius);
        }

        void animation(GLuint program, const State& state)
        {
            const auto& settings = state.settings.twinkle;
            const auto frame = core::appearance::scintillation_frame(
                state.clock.seconds(), state.clock.exposure());
            static_assert(sizeof(frame) == frame.size() * 3 * sizeof(float));
            glUniform3fv(glGetUniformLocation(program, "bands"),
                         static_cast<GLsizei>(frame.size()),
                         frame.front().data());
            uniform(program, "strength", settings.strength);
            uniform(program, "zenith_fraction", settings.zenith_fraction);
            uniform(program, "colour_delay", settings.colour_delay);
        }
    } // namespace

    void draw_stars(Resources& resources, const State& state)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glUseProgram(resources.stars);
        glBindVertexArray(resources.vao);
        glUniform2f(glGetUniformLocation(resources.stars, "framebuffer_size"),
                    static_cast<float>(resources.width),
                    static_cast<float>(resources.height));
        const auto cutoff = static_cast<float>(set_view(resources, state));
        set_profile(resources.stars, state.settings, cutoff);
        animation(resources.stars, state);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4,
                              display_count(resources, state, cutoff));
    }

    void display(const Resources& resources)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDisable(GL_BLEND);
        glUseProgram(resources.display);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, resources.texture);
        glUniform1i(glGetUniformLocation(resources.display, "accumulated"), 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    void initialize_rays(GLuint program, const TrialSettings& settings)
    {
        std::array<std::array<float, 4>, 24> rays{};
        const core::appearance::AnimationKey key{0x734f9aU, 0};
        double total{};
        for (int i = 0; i < settings.ray_count; ++i)
        {
            const auto index = static_cast<std::size_t>(i);
            const auto n = core::appearance::hash_noise(
                key, static_cast<std::uint32_t>(i));
            const auto a = 2 * std::numbers::pi *
                (i + .3 * (static_cast<double>(n & 1023U) / 1023 - .5)) /
                settings.ray_count;
            const auto length =
                .4F + .6F * static_cast<float>((n >> 10U) & 1023U) / 1023;
            const auto weight =
                .25F + .75F * static_cast<float>((n >> 20U) & 1023U) / 1023;
            rays[index] = {static_cast<float>(std::cos(a)),
                           static_cast<float>(std::sin(a)), length, weight};
            total += weight;
        }
        for (auto& ray : rays)
            ray[3] /= static_cast<float>(total);
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "ray_count"),
                    settings.ray_count);
        glUniform4fv(glGetUniformLocation(program, "rays"), 24,
                     rays.front().data());
    }

    std::expected<void, std::string> render(Resources& resources,
                                            const State& state)
    {
        setup_frame(resources);
        draw_stars(resources, state);
        display(resources);
        return validate_frame();
    }

    void setup_frame(const Resources& resources)
    {
        glViewport(0, 0, resources.width, resources.height);
    }

    std::expected<void, std::string> validate_frame()
    {
        if (glGetError() != GL_NO_ERROR)
            return std::unexpected{"OpenGL MSC viewer draw failed"};
        return {};
    }
} // namespace msc::render::trial
