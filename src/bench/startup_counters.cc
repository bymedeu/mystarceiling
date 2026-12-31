#include "bench/startup_private.hh"

#include "bench/startup_clock.hh"

#include "appearance_trial_instances.hh"

#include <benchmark/state.h>
#include <glad/gl.h>

#include <cstddef>

namespace msc::bench
{
    namespace
    {
        void layout_identity(benchmark::State& state)
        {
            using render::trial::Instance;
            state.counters["startup_instance_layout_version"] = 1;
            state.counters["startup_instance_stride_bytes"] = sizeof(Instance);
            state.counters["startup_instance_alignment_bytes"] =
                alignof(Instance);
            state.counters["startup_enu_offset_bytes"] =
                offsetof(Instance, enu);
            state.counters["startup_magnitude_offset_bytes"] =
                offsetof(Instance, magnitude);
            state.counters["startup_colour_offset_bytes"] =
                offsetof(Instance, colour);
            state.counters["startup_key_offset_bytes"] =
                offsetof(Instance, key);
        }
    } // namespace

    void startup_record_identity(benchmark::State& state, std::size_t count,
                                 bool buffer_setup)
    {
        layout_identity(state);
        state.counters["startup_workload_version"] = 1;
        state.counters["startup_kind"] = buffer_setup ? 2 : 1;
        state.counters["startup_timing_protocol_version"] = 1;
        state.counters["startup_record_count"] = static_cast<double>(count);
        state.counters["startup_payload_bytes"] =
            static_cast<double>(count * sizeof(render::trial::Instance));
        state.counters["startup_wall_clock_id"] = startup_wall_clock;
        state.counters["startup_rehearsals"] = 1;
        state.counters["operations_per_batch"] =
            buffer_setup ? 1 : static_cast<double>(count);
        if (buffer_setup)
        {
            state.counters["startup_gl_usage"] = GL_STATIC_DRAW;
            state.counters["startup_completion_method"] = 1;
            state.counters["startup_queue_drained"] = 1;
            state.counters["startup_fresh_objects"] = 1;
        }
        else
        {
            state.counters["startup_packing_version"] = 1;
            state.counters["startup_thread_clock_id"] = startup_thread_clock;
        }
    }
} // namespace msc::bench
