#include "bench/startup.hh"

#include "bench/gpu.hh"
#include "bench/progress.hh"
#include "bench/startup_private.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <benchmark/types.h>

#include <initializer_list>

namespace msc::bench
{
    namespace
    {
        auto case_setup(Progress* progress)
        {
            return [progress](const benchmark::State& state)
            {
                if (progress)
                    progress->case_started(state);
            };
        }
    } // namespace

    void register_startup_cases(Metadata& metadata, const Workload& workload,
                                Progress* progress)
    {
        auto* packing = benchmark::RegisterBenchmark(
            "cpu/startup/pack_instances", startup_packing_case);
        auto* setup = benchmark::RegisterBenchmark(
            "renderer/startup/instance_buffer_setup",
            [&metadata](benchmark::State& state)
            { startup_buffer_case(state, metadata); });
        for (auto* entry : {packing, setup})
        {
            entry->Setup(case_setup(progress))
                ->UseManualTime()
                ->Unit(benchmark::kMillisecond);
            for (const auto count : workload.counts)
                entry->Arg(count);
        }
    }
} // namespace msc::bench
