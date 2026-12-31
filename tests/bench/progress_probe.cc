// A synthetic native runner for PTY acceptance: GPU-shaped names, no GL work.
#include "bench/gpu.hh"
#include "bench/progress.hh"
#include "bench/report.hh"
#include "bench/selection.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>

#include <chrono>
#include <iostream>
#include <sstream>
#include <thread>

int main(int argc, char** argv)
{
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv))
        return 1;
    msc::bench::Progress progress{std::cerr, true};
    benchmark::RegisterBenchmark(
        "gpu/production_render_passes/rays",
        [](benchmark::State& state)
        {
            state.SetLabel("Synthetic PTY acceptance; no GPU work");
            for (auto _ : state)
                std::this_thread::sleep_for(std::chrono::milliseconds{300});
        })
        ->Setup([&progress](const benchmark::State& state)
                { progress.case_started(state); })
        ->Args({4000000, 12})
        ->Args({4000000, 24})
        ->Iterations(1)
        ->Repetitions(2);
    std::ostringstream diagnostics;
    progress.start(msc::bench::selected_case_count(diagnostics));
    msc::bench::Report report;
    report.observe(progress);
    benchmark::RunSpecifiedBenchmarks(&report);
    progress.finish(!report.failed());
    msc::bench::Metadata metadata;
    progress.add_metadata(metadata);
    for (const auto& [key, value] : metadata)
        benchmark::AddCustomContext(key, value);
    std::cout << report.json();
    benchmark::Shutdown();
    return report.failed() ? 1 : 0;
}
