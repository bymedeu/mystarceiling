#include "bench/startup_private.hh"

#include "bench/fixtures.hh"
#include "bench/startup.hh"
#include "bench/startup_clock.hh"

#include "appearance_trial_instances.hh"

#include <benchmark/state.h>
#include <benchmark/utils.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <cstddef>
#include <exception>
#include <span>

namespace msc::bench
{
    namespace
    {
        PackingTiming pack_once(std::span<const render::TrialStar> stars)
        {
            const auto wall_begin = startup_clock_read(startup_wall_clock);
            const auto thread_begin = startup_clock_read(startup_thread_clock);
            const auto packed = render::trial::pack_instances(stars);
            benchmark::DoNotOptimize(packed.data());
            benchmark::ClobberMemory();
            const auto thread_end = startup_clock_read(startup_thread_clock);
            const auto wall_end = startup_clock_read(startup_wall_clock);
            const auto timing =
                packing_timing(wall_begin, thread_begin, thread_end, wall_end);
            return timing; // Vector destruction follows both scoped endpoints.
        }

        void record_totals(benchmark::State& state, const PackingTiming& total,
                           std::size_t count)
        {
            const auto operations = static_cast<double>(state.iterations()) *
                static_cast<double>(count);
            state.counters["raw_operations"] = operations;
            state.counters["raw_packing_wall_total_seconds"] =
                total.wall_seconds;
            state.counters["raw_packing_thread_cpu_total_seconds"] =
                total.thread_cpu_seconds;
            if (operations > 0)
            {
                state.counters["cpu_seconds_per_operation"] =
                    total.thread_cpu_seconds / operations;
                state.counters["elapsed_seconds_per_operation"] =
                    total.wall_seconds / operations;
            }
            state.SetLabel(
                "allocating production pack; protocol v1: wall-start, "
                "thread-start, pack, barriers, thread-end, wall-end; "
                "full validation in one untimed rehearsal; free outside scoped "
                "intervals; native CPU is harness CPU");
        }
    } // namespace

    void startup_packing_case(benchmark::State& state)
    {
        try
        {
            const auto count = static_cast<std::size_t>(state.range(0));
            (void)planned_startup_bytes(count);
            startup_record_identity(state, count, false);
            const auto stars = render_fixture(count);
            {
                const auto rehearsal = render::trial::pack_instances(stars);
                startup_validate_packing(stars, rehearsal);
            }
            PackingTiming total;
            for (auto _ : state)
            {
                const auto timing = pack_once(stars);
                state.SetIterationTime(timing.wall_seconds);
                total.wall_seconds += timing.wall_seconds;
                total.thread_cpu_seconds += timing.thread_cpu_seconds;
            }
            record_totals(state, total, count);
        }
        catch (const std::exception& error)
        {
            state.SkipWithError(error.what());
        }
    }
} // namespace msc::bench
