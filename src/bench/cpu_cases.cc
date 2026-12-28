#include "bench/cases.hh"
#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/owned.hh"
#include "bench/progress.hh"
#include "bench/startup.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <benchmark/types.h>
#include <benchmark/utils.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/coordinates/icrs_to_enu.hh>
#include <mystarceiling/core/maths/vector3.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <vector>

namespace msc::bench
{
    void register_gpu_cases(Metadata&, const Workload&, Progress*,
                            OwnedRecords*);

    namespace
    {
        void convert(const std::vector<CoordinateInput>& inputs,
                     std::vector<core::maths::Vector3>& outputs)
        {
            for (std::size_t i = 0; i < inputs.size(); ++i)
                outputs[i] = core::coordinates::icrs_to_enu(inputs[i].direction,
                                                            inputs[i].observer,
                                                            inputs[i].sidereal);
            benchmark::DoNotOptimize(outputs.data());
            benchmark::ClobberMemory();
        }

        void coordinates(benchmark::State& state)
        {
            try
            {
                const auto count = static_cast<std::size_t>(state.range(0));
                const auto inputs = coordinate_fixture(count);
                std::vector<core::maths::Vector3> outputs(count, {0, 0, 0});
                convert(inputs, outputs);
                validate_coordinates(inputs, outputs);
                for (auto _ : state)
                    convert(inputs, outputs);
                validate_coordinates(inputs, outputs);
                state.counters["operations_per_batch"] =
                    static_cast<double>(count);
                state.counters["raw_operations"] =
                    static_cast<double>(state.iterations()) *
                    static_cast<double>(count);
                state.SetItemsProcessed(state.iterations() *
                                        static_cast<std::int64_t>(count));
                state.SetLabel("CPU; batch time; generated fixture; "
                               "reference/unit norm checked outside timing");
            }
            catch (const std::exception& error)
            {
                state.SkipWithError(error.what());
            }
        }

        using Frames = std::array<core::appearance::ScintillationFrame,
                                  scintillation_batch>;

        void
        prepare_frames(const std::array<double, scintillation_batch>& times,
                       double exposure, Frames& outputs)
        {
            for (std::size_t i = 0; i < times.size(); ++i)
                outputs[i] =
                    core::appearance::scintillation_frame(times[i], exposure);
            benchmark::DoNotOptimize(outputs.data());
            benchmark::ClobberMemory();
        }

        bool invalid_band(const std::array<float, 3>& band)
        {
            return !std::isfinite(band[0]) || !std::isfinite(band[1]) ||
                !std::isfinite(band[2]) || band[0] < 0 || band[0] >= 1 ||
                band[2] <= 0;
        }

        void validate_frames(const Frames& frames)
        {
            const auto invalid = std::ranges::any_of(
                frames, [](const auto& frame)
                { return std::ranges::any_of(frame, invalid_band); });
            if (invalid)
                throw std::runtime_error(
                    "Scintillation frame invariant failed");
        }

        void scintillation(benchmark::State& state)
        {
            const auto exposure = 1.0 / static_cast<double>(state.range(0));
            const auto times = scintillation_times();
            Frames frames{};
            prepare_frames(times, exposure, frames);
            for (auto _ : state)
                prepare_frames(times, exposure, frames);
            try
            {
                validate_frames(frames);
                state.counters["exposure_seconds"] = exposure;
                state.counters["operations_per_batch"] = scintillation_batch;
                state.counters["raw_operations"] =
                    static_cast<double>(state.iterations()) *
                    scintillation_batch;
                state.SetItemsProcessed(
                    state.iterations() *
                    static_cast<std::int64_t>(scintillation_batch));
                state.SetLabel("CPU; 256 shared once-per-frame preparations, "
                               "not per-star; lazy spectrum warmed");
            }
            catch (const std::exception& error)
            {
                state.SkipWithError(error.what());
            }
        }
    } // namespace

    void register_cases(Metadata& metadata, const Workload& workload,
                        Progress* progress, OwnedRecords* records)
    {
        benchmark::RegisterBenchmark("cpu/icrs_to_enu", coordinates)
            ->Setup(
                [progress](const benchmark::State& state)
                {
                    if (progress)
                        progress->case_started(state);
                })
            ->Arg(coordinate_batch_count(workload))
            ->Unit(benchmark::kMillisecond);
        benchmark::RegisterBenchmark("cpu/scintillation_frame", scintillation)
            ->Setup(
                [progress](const benchmark::State& state)
                {
                    if (progress)
                        progress->case_started(state);
                })
            ->Arg(30)
            ->Arg(60)
            ->Unit(benchmark::kMicrosecond);
        register_gpu_cases(metadata, workload, progress, records);
        register_startup_cases(metadata, workload, progress);
    }
    void register_cases(Metadata& metadata, Progress* progress)
    {
        register_cases(metadata, default_workload(), progress);
    }
} // namespace msc::bench
