#include "bench/gpu_passes.hh"
#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/gpu.hh"

#include <glad/gl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace msc::bench
{
    PassTiming validate_pass_timestamps(std::span<const GLuint64> timestamps,
                                        std::size_t frames)
    {
        if (frames == 0 || frames > replay_frames ||
            timestamps.size() != frames * 3 + 2)
            throw std::runtime_error("GPU pass timestamp count invalid");
        if (!std::ranges::is_sorted(timestamps))
            throw std::runtime_error("GPU timestamps out of order or wrapped");
        const auto elapsed = timestamps.back() - timestamps.front();
        if (elapsed == 0)
            throw std::runtime_error("GPU timer returned zero duration");
        GLuint64 stars{}, display{};
        for (std::size_t frame = 0; frame < frames; ++frame)
        {
            const auto start = 1 + frame * 3;
            stars += timestamps[start + 1] - timestamps[start];
            display += timestamps[start + 2] - timestamps[start + 1];
        }
        return {static_cast<double>(elapsed) * 1e-9,
                static_cast<double>(stars) * 1e-9,
                static_cast<double>(display) * 1e-9};
    }

    GpuPassTimer::GpuPassTimer()
    {
        (void)timestamp_counter_bits();
        allocate_queries(queries_);
    }

    GpuPassTimer::~GpuPassTimer()
    {
        glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
    }

    void GpuPassTimer::marker()
    {
        glQueryCounter(queries_[next_++], GL_TIMESTAMP);
    }

    void GpuPassTimer::begin()
    {
        if (next_ != 0)
            throw std::runtime_error(
                "GPU pass queries reused before retrieval");
        marker();
    }

    void GpuPassTimer::render_frame(render::trial::Resources& resources,
                                    const render::trial::State& state)
    {
        if (next_ == 0 || next_ >= queries_.size() - 1)
            throw std::runtime_error("GPU pass frame count invalid");
        render::trial::setup_frame(resources);
        marker();
        render::trial::draw_stars(resources, state);
        marker();
        render::trial::display(resources);
        marker();
        const auto result = render::trial::validate_frame();
        if (!result)
            throw std::runtime_error(result.error());
    }

    PassTiming GpuPassTimer::end()
    {
        if (next_ != queries_.size() - 1)
            throw std::runtime_error("GPU pass frame count invalid");
        marker();
        glFlush();
        std::array<GLuint64, pass_query_count> timestamps{};
        // Wait for the outer endpoint first; earlier markers are then complete.
        glGetQueryObjectui64v(queries_.back(), GL_QUERY_RESULT,
                              &timestamps.back());
        for (std::size_t i = 0; i < queries_.size() - 1; ++i)
            glGetQueryObjectui64v(queries_[i], GL_QUERY_RESULT, &timestamps[i]);
        next_ = 0;
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("GPU timestamp query failed");
        return validate_pass_timestamps(timestamps, replay_frames);
    }
} // namespace msc::bench
