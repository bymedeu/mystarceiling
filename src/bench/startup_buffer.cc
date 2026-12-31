#include "bench/startup_private.hh"

#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/startup.hh"
#include "bench/startup_clock.hh"

#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"

#include <benchmark/state.h>
#include <glad/gl.h>

#include <cstddef>
#include <exception>
#include <span>

namespace msc::bench
{
    namespace
    {
        SetupTiming setup_once(std::span<const render::trial::Instance> packed,
                               bool validate)
        {
            glFinish();
            startup_require_gl();
            SetupTiming timing;
            try
            {
                {
                    render::trial::Resources resources;
                    const auto begin = startup_clock_read(startup_wall_clock);
                    render::trial::upload_instances(resources, packed);
                    const auto returned =
                        startup_clock_read(startup_wall_clock);
                    glFinish();
                    const auto completed =
                        startup_clock_read(startup_wall_clock);
                    timing = setup_timing(begin, returned, completed);
                    startup_require_gl();
                    if (validate)
                        startup_validate_buffer(resources, packed);
                } // Resource destruction precedes cleanup completion.
                glFinish();
                startup_require_gl();
            }
            catch (...)
            {
                glFinish(); // Complete partial-failure deletion in a live
                            // context.
                throw;
            }
            return timing;
        }

        void record_totals(benchmark::State& state, const SetupTiming& total,
                           std::size_t count)
        {
            const auto setups = static_cast<double>(state.iterations());
            state.counters["raw_setups"] = setups;
            state.counters["raw_operations"] = setups;
            state.counters["raw_setup_records"] =
                setups * static_cast<double>(count);
            state.counters["raw_setup_return_total_seconds"] =
                total.return_seconds;
            state.counters["raw_setup_completed_total_seconds"] =
                total.completed_seconds;
            if (setups > 0)
            {
                state.counters["setup_return_seconds_per_setup"] =
                    total.return_seconds / setups;
                state.counters["setup_completed_seconds_per_setup"] =
                    total.completed_seconds / setups;
            }
            state.SetLabel(
                "production fresh VAO/VBO setup in reused context; "
                "return and glFinish-completed host wall intervals overlap; "
                "full validation in one untimed rehearsal; "
                "prepack, drain and completed cleanup outside; "
                "no first draw, residency or transfer-bandwidth claim");
        }

        void run_buffer(benchmark::State& state, Metadata& metadata)
        {
            const auto count = static_cast<std::size_t>(state.range(0));
            (void)planned_startup_bytes(count);
            startup_record_identity(state, count, true);
            OffscreenContext context{1, 1, metadata};
            const auto stars = render_fixture(count);
            const auto packed = render::trial::pack_instances(stars);
            startup_validate_packing(stars, packed);
            // Full content/attribute validation only in the untimed rehearsal.
            (void)setup_once(packed, true);
            SetupTiming total;
            for (auto _ : state)
            {
                const auto timing = setup_once(packed, false);
                state.SetIterationTime(timing.completed_seconds);
                total.return_seconds += timing.return_seconds;
                total.completed_seconds += timing.completed_seconds;
            }
            record_totals(state, total, count);
            metadata["gpu_status"] = "measured";
        }
    } // namespace

    void startup_buffer_case(benchmark::State& state, Metadata& metadata)
    {
        try
        {
            run_buffer(state, metadata);
        }
        catch (const std::exception& error)
        {
            metadata["gpu_status"] =
                "failed_or_unavailable; see case error_message";
            state.SkipWithError(error.what());
        }
    }
} // namespace msc::bench
