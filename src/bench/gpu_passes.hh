#pragma once

#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"

#include <glad/gl.h>

#include <array>
#include <cstddef>
#include <span>

namespace msc::bench
{
    inline constexpr std::size_t pass_query_count = 3 * replay_frames + 2;
    inline constexpr int pass_probe_version = 1;

    struct PassTiming
    {
        double full_seconds{}, star_seconds{}, display_seconds{};
    };

    [[nodiscard]] PassTiming validate_pass_timestamps(std::span<const GLuint64>,
                                                      std::size_t frames);

    // Requires a current context throughout its lifetime, like renderer
    // resources. All queries are recorded before any blocking retrieval; no
    // frame waits. A failed render_frame invalidates its batch: the caller must
    // discard and recreate the timer, keeping the context alive for cleanup.
    class GpuPassTimer
    {
    public:
        GpuPassTimer();
        ~GpuPassTimer();
        GpuPassTimer(const GpuPassTimer&) = delete;
        GpuPassTimer& operator=(const GpuPassTimer&) = delete;
        void begin();
        void render_frame(render::trial::Resources&,
                          const render::trial::State&);
        [[nodiscard]] PassTiming end();

    private:
        void marker();
        std::array<GLuint, pass_query_count> queries_{};
        std::size_t next_{};
    };
} // namespace msc::bench
