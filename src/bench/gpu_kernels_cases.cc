#include "bench/gpu_kernels.hh"

#include "bench/gpu.hh"
#include "bench/gpu_lighting.hh"
#include "bench/progress.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <benchmark/types.h>
#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <string>
#include <vector>

namespace msc::bench
{
    namespace
    {
        void record_identity(benchmark::State& state, GpuKernel kernel,
                             std::size_t stars, int rays)
        {
            state.counters["gpu_kernel_version"] = 1;
            state.counters["gpu_kernel_kind"] = static_cast<int>(kernel);
            state.counters["gpu_kernel_batch_dispatches"] =
                gpu_kernel_dispatches;
            state.counters["width_pixels"] = 1280;
            state.counters["height_pixels"] = 720;
            if (vertex_kernel(kernel))
                state.counters["submitted_stars"] = static_cast<double>(stars);
            if (kernel == GpuKernel::rays)
                state.counters["ray_count"] = rays;
            constexpr std::array identities{"gpu_projection_visibility",
                                            "gpu_twinkle",
                                            "gpu_core_halo",
                                            "gpu_ray_profile",
                                            "gpu_magnitude_to_flux",
                                            "gpu_perceived_colour",
                                            "gpu_vertex_light"};
            state.counters[identities[static_cast<std::size_t>(kernel) - 1]] =
                1;
        }

        void record_lighting_identity(benchmark::State& state, GpuKernel kernel,
                                      std::size_t stars,
                                      const render::TrialSettings& settings)
        {
            if (!lighting_kernel(kernel))
                return;
            state.counters["gpu_light_definition_version"] = 1;
            state.counters["gpu_light_workload_version"] = 1;
            state.counters["gpu_light_measurement_version"] = 1;
            state.counters["gpu_light_validation_version"] = 1;
            state.counters["gpu_light_numerical_profile_version"] = 1;
            state.counters["gpu_light_pow_qualification_version"] = 1;
            state.counters["gpu_light_output_components"] = static_cast<double>(
                kernel_descriptor(kernel).output_components);
            state.counters["gpu_light_reference_samples"] =
                static_cast<double>(std::min(stars, lighting_reference_limit));
            state.counters["gpu_light_full_scan_components"] =
                static_cast<double>(
                    stars * kernel_descriptor(kernel).output_components);
            state.counters["gpu_light_fixture_version"] = 1;
            state.counters["gpu_light_settings_version"] = 1;
            state.counters["gpu_light_frame_version"] = 1;
            state.counters["gpu_light_fixed_time_seconds"] =
                gpu_kernel_time_seconds;
            state.counters["gpu_light_exposure_seconds"] =
                gpu_kernel_exposure_seconds;
            state.counters["gpu_light_brightness"] = settings.brightness;
            state.counters["gpu_light_twinkle_strength"] =
                settings.twinkle.strength;
            state.counters["gpu_light_twinkle_zenith_fraction"] =
                settings.twinkle.zenith_fraction;
            state.counters["gpu_light_twinkle_colour_delay"] =
                settings.twinkle.colour_delay;
        }

        void measure(benchmark::State& state, const KernelWork& work)
        {
            GpuTimer timer;
            double total{};
            for (auto _ : state)
            {
                timer.begin();
                for (std::size_t i = 0; i < gpu_kernel_dispatches; ++i)
                    work.dispatch();
                const auto seconds = timer.end_seconds();
                state.SetIterationTime(seconds);
                total += seconds;
            }
            const auto per_batch = work.evaluations() * gpu_kernel_dispatches;
            const auto operations = static_cast<double>(state.iterations()) *
                static_cast<double>(per_batch);
            state.counters["gpu_kernel_evaluations_per_batch"] =
                static_cast<double>(per_batch);
            state.counters["operations_per_batch"] =
                static_cast<double>(per_batch);
            state.counters["raw_operations"] = operations;
            state.counters["raw_gpu_kernel_total_seconds"] = total;
            if (operations > 0)
                state.counters["gpu_kernel_seconds_per_evaluation"] =
                    total / operations;
            state.SetItemsProcessed(static_cast<std::int64_t>(operations));
        }

        std::string kernel_label(GpuKernel kernel)
        {
            std::string definition;
            if (kernel == GpuKernel::magnitude_to_flux)
                definition =
                    "Magnitude to flux: pow(10,-0.4*clamp(m,-30,30)); ";
            else if (kernel == GpuKernel::perceived_colour)
                definition =
                    "Colour adjustment: magnitude smoothstep, luminance "
                    "dot and grey/RGB mix; ";
            else if (kernel == GpuKernel::vertex_light)
                definition =
                    "Combined star light: catalogue RGB*twinkle, "
                    "perceived colour, brightness*flux; no rejection; ";
            return definition +
                "GPU kernel v1; manual time per 16-dispatch batch; "
                "elapsed includes IO and GL harness; no presentation";
        }

        void run_kernel(benchmark::State& state, Metadata& metadata,
                        GpuKernel kernel)
        {
            const auto count = vertex_kernel(kernel)
                ? static_cast<std::size_t>(state.range(0))
                : 0;
            render::TrialSettings settings;
            if (kernel == GpuKernel::rays)
                settings.ray_count = static_cast<int>(state.range(0));
            record_identity(state, kernel, count, settings.ray_count);
            record_lighting_identity(state, kernel, count, settings);
            state.SetLabel(kernel_label(kernel));
            try
            {
                OffscreenContext context{1280, 720, metadata};
                metadata["gpu_timestamp_counter_bits"] =
                    std::to_string(timestamp_counter_bits());
                metadata["gpu_kernel_timer"] = "GL_TIMESTAMP batch endpoints; "
                                               "16 dispatches; no presentation";
                const auto stars = kernel_fixture(count);
                KernelWork work{kernel, stars, settings};
                work.dispatch();
                glFinish();
                work.validate(stars);
                measure(state, work);
                work.validate(stars);
                if (lighting_kernel(kernel))
                    state.counters["gpu_light_correctness_qualified"] = 1;
                metadata["gpu_status"] = "measured";
            }
            catch (const std::exception& error)
            {
                metadata["gpu_status"] =
                    "failed_or_unavailable; see case error_message";
                state.SkipWithError(error.what());
            }
        }

        auto* register_kernel(const char* name, Metadata& metadata,
                              Progress* progress, GpuKernel kernel)
        {
            auto* entry = benchmark::RegisterBenchmark(
                name, [&metadata, kernel](benchmark::State& state)
                { run_kernel(state, metadata, kernel); });
            entry
                ->Setup(
                    [progress](const benchmark::State& state)
                    {
                        if (progress)
                            progress->case_started(state);
                    })
                ->UseManualTime()
                ->Unit(benchmark::kMillisecond);
            return entry;
        }
    } // namespace

    void register_gpu_kernel_cases(Metadata& metadata, const Workload& workload,
                                   Progress* progress)
    {
        auto* projection =
            register_kernel("gpu/kernel/project_visibility", metadata, progress,
                            GpuKernel::project_visibility);
        auto* twinkle = register_kernel("gpu/kernel/twinkle", metadata,
                                        progress, GpuKernel::twinkle);
        auto* flux = register_kernel("gpu/kernel/magnitude_to_flux", metadata,
                                     progress, GpuKernel::magnitude_to_flux);
        auto* colour = register_kernel("gpu/kernel/perceived_colour", metadata,
                                       progress, GpuKernel::perceived_colour);
        auto* light = register_kernel("gpu/kernel/vertex_light", metadata,
                                      progress, GpuKernel::vertex_light);
        for (const auto count : workload.counts)
        {
            projection->Arg(count);
            twinkle->Arg(count);
            flux->Arg(count);
            colour->Arg(count);
            light->Arg(count);
        }
        register_kernel("gpu/kernel/core_halo", metadata, progress,
                        GpuKernel::core_halo)
            ->Args({1280, 720});
        auto* rays = register_kernel("gpu/kernel/rays", metadata, progress,
                                     GpuKernel::rays);
        rays->Args({render::TrialSettings{}.ray_count, 1280, 720});
        // The fixed-grid reference was qualified at 4, 12 and 24 streaks.
        // Other configured counts still run through the production pass.
        for (const auto count : {12, 24})
            if (workload.experiments.rays.contains(count))
                rays->Args({count, 1280, 720});
    }
} // namespace msc::bench
