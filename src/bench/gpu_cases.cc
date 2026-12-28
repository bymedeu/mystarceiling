#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/gpu_kernels.hh"
#include "bench/gpu_passes.hh"
#include "bench/owned.hh"
#include "bench/progress.hh"
#include "bench/render_workloads.hh"
#include "bench/workload.hh"

#include "appearance_trial_benchmark.hh"
#include "appearance_trial_private.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <benchmark/types.h>
#include <glad/gl.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        using Clocks =
            std::array<core::appearance::AnimationClock, replay_frames>;
        using Clock = std::chrono::steady_clock;
        using render::trial::BenchmarkShader;
        using render::trial::Resources;
        using render::trial::State;

        void require(const std::expected<void, std::string>& result)
        {
            if (!result)
                throw std::runtime_error(result.error());
        }

        double render_batch(Resources& resources, const Clocks& clocks,
                            const render::TrialSettings& settings)
        {
            double submitted{};
            for (const auto& clock : clocks)
            {
                const State frame{settings, clock};
                const auto begin = Clock::now();
                const auto result = render::trial::render(resources, frame);
                const auto end = Clock::now();
                submitted += std::chrono::duration<double>(end - begin).count();
                require(result);
            }
            return submitted;
        }

        void record_counts(benchmark::State& state, const SceneCounts& counts,
                           const render::TrialSettings& settings)
        {
            state.counters["submitted_stars"] =
                static_cast<double>(counts.submitted);
            state.counters["above_horizon_stars"] =
                static_cast<double>(counts.above_horizon);
            state.counters["magnitude_eligible_stars"] =
                static_cast<double>(counts.magnitude_eligible);
            state.counters["geometric_candidate_estimate_stars"] =
                static_cast<double>(counts.geometric_candidates);
            state.counters["width_pixels"] = settings.width;
            state.counters["height_pixels"] = settings.height;
            state.counters["exposure_seconds"] = 1.0 / 30;
            state.counters["ray_count"] = settings.ray_count;
            state.counters["gpu_workload_version"] = 1;
            state.counters["warmup_frames_before_scheduling"] = replay_frames;
        }

        void measure(benchmark::State& state, Resources& resources,
                     const Clocks& clocks,
                     const render::TrialSettings& settings)
        {
            GpuTimer timer;
            double gpu_total{}, submission_total{};
            for (auto _ : state)
            {
                timer.begin();
                submission_total += render_batch(resources, clocks, settings);
                const auto seconds = timer.end_seconds();
                state.SetIterationTime(seconds);
                gpu_total += seconds;
            }
            const auto frames =
                static_cast<double>(state.iterations()) * replay_frames;
            state.counters["frames_per_batch"] = replay_frames;
            state.counters["raw_frames"] = frames;
            state.counters["raw_gpu_batch_total_seconds"] = gpu_total;
            state.counters["raw_cpu_submission_total_seconds"] =
                submission_total;
            if (frames > 0)
            {
                state.counters["gpu_seconds_per_frame"] = gpu_total / frames;
                state.counters["cpu_submission_seconds_per_frame"] =
                    submission_total / frames;
            }
            state.SetLabel(
                "shader_variant=production; GPU complete offscreen render; "
                "manual time per "
                "16-frame batch; native CPU covers host loop/query "
                "overhead; separate submission wall time; no presentation FPS");
        }

        void record_pass_metrics(benchmark::State& state,
                                 const PassTiming& total,
                                 BenchmarkShader variant)
        {
            const auto frames =
                static_cast<double>(state.iterations()) * replay_frames;
            state.counters["frames_per_batch"] = replay_frames;
            state.counters["raw_frames"] = frames;
            state.counters["raw_gpu_batch_total_seconds"] = total.full_seconds;
            state.counters["raw_gpu_star_pass_total_seconds"] =
                total.star_seconds;
            state.counters["raw_gpu_display_pass_total_seconds"] =
                total.display_seconds;
            state.counters["gpu_pass_probe_version"] = pass_probe_version;
            state.counters["gpu_timestamp_markers_per_batch"] =
                pass_query_count;
            if (frames > 0)
            {
                state.counters["gpu_seconds_per_frame"] =
                    total.full_seconds / frames;
                state.counters["gpu_star_pass_seconds_per_frame"] =
                    total.star_seconds / frames;
                state.counters["gpu_display_pass_seconds_per_frame"] =
                    total.display_seconds / frames;
            }
            state.SetLabel(
                std::string{"shader_variant="} +
                render::trial::shader_identity(variant) +
                (render::trial::flat_profile(variant)
                     ? "; flat_profile_v1; density=1/(4*support_radius^2)"
                     : "") +
                "; GPU render passes probe v1; 50 GL_TIMESTAMP markers per "
                "16-frame batch; outer manual time; no CPU submission metric; "
                "pass sums exclude gaps and need not equal full batch");
        }

        void measure_passes(benchmark::State& state, Resources& resources,
                            const Clocks& clocks,
                            const render::TrialSettings& settings,
                            BenchmarkShader variant)
        {
            GpuPassTimer timer;
            PassTiming total;
            for (auto _ : state)
            {
                timer.begin();
                for (const auto& clock : clocks)
                    timer.render_frame(resources, State{settings, clock});
                const auto timing = timer.end();
                state.SetIterationTime(timing.full_seconds);
                total.full_seconds += timing.full_seconds;
                total.star_seconds += timing.star_seconds;
                total.display_seconds += timing.display_seconds;
            }
            record_pass_metrics(state, total, variant);
        }

        void validate_render_image(const Resources& resources)
        {
            // A row-sized buffer bounds scratch at 1080p. Sparse/faint skies
            // may legitimately be black; small independent image checks live in
            // GL tests.
            std::vector<GLfloat> row(static_cast<std::size_t>(resources.width) *
                                     4);
            glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            for (int y = 0; y < resources.height; ++y)
            {
                glReadPixels(0, y, resources.width, 1, GL_RGBA, GL_FLOAT,
                             row.data());
                if (!std::ranges::all_of(
                        row, [](float value)
                        { return std::isfinite(value) && value >= 0; }))
                    throw std::runtime_error(
                        "Render workload HDR invariant failed");
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (glGetError() != GL_NO_ERROR)
                throw std::runtime_error(
                    "Render workload validation readback failed");
        }

        void prepare(Resources& resources,
                     std::span<const render::TrialStar> stars,
                     const render::TrialSettings& settings,
                     const Clocks& clocks, BenchmarkShader variant,
                     bool validate_condition)
        {
            const auto source = render::trial::benchmark_vertex_source(variant);
            require(render::trial::initialize(
                resources, stars, settings, source.c_str(),
                render::trial::benchmark_fragment_source(variant)));
            require(render::trial::resize(resources, settings.width,
                                          settings.height));
            if (validate_condition)
            {
                // New conditions validate one frame before the matched warm
                // replay.
                require(render::trial::render(resources,
                                              State{settings, clocks.front()}));
                validate_render_image(resources);
            }
            (void)render_batch(resources, clocks, settings);
            glFinish(); // Complete the untimed warm replay before measuring.
            if (glGetError() != GL_NO_ERROR)
                throw std::runtime_error("GPU warm-up failed");
        }

        void record_condition(benchmark::State& state,
                              RenderCondition condition,
                              std::span<const render::TrialStar> stars,
                              const render::TrialSettings& settings)
        {
            const auto density = centre_density(stars, settings);
            for (const auto& [key, value] :
                 render_condition_counters(condition, settings, density))
                state.counters[key] = value;
        }

        render::TrialSettings
        case_settings(const benchmark::State& state,
                      std::optional<RenderCondition> condition)
        {
            auto settings = condition ? render_condition_settings(*condition)
                                      : render::TrialSettings{};
            if (!condition && state.range_size() == 2)
                settings.ray_count = static_cast<int>(state.range(1));
            return settings;
        }

        void run_renderer(benchmark::State& state, Metadata& metadata,
                          bool passes, BenchmarkShader variant,
                          std::optional<RenderCondition> condition)
        {
            const auto settings = case_settings(state, condition);
            OffscreenContext context{settings.width, settings.height, metadata};
            record_gpu_timer_metadata(metadata, passes);
            const auto count = static_cast<std::size_t>(state.range(0));
            const auto stars = condition
                ? render_condition_fixture(count, *condition)
                : render_fixture(count);
            if (condition)
                record_condition(state, *condition, stars, settings);
            const auto counts = scene_counts(stars, settings);
            const auto clocks = replay_clocks();
            Resources resources;
            prepare(resources, stars, settings, clocks, variant,
                    condition.has_value());
            record_counts(state, counts, settings);
            if (passes)
                measure_passes(state, resources, clocks, settings, variant);
            else
                measure(state, resources, clocks, settings);
            if (condition)
                validate_render_image(resources);
            metadata["gpu_status"] = "measured";
        }

        void renderer(benchmark::State& state, Metadata& metadata, bool passes,
                      BenchmarkShader variant = BenchmarkShader::production,
                      std::optional<RenderCondition> condition = std::nullopt)
        {
            state.counters["gpu_shader_variant"] = static_cast<int>(variant);
            if (render::trial::flat_profile(variant))
                state.counters["gpu_flat_profile_version"] = 1;
            state.SetLabel(std::string{"shader_variant="} +
                           render::trial::shader_identity(variant));
            try
            {
                run_renderer(state, metadata, passes, variant, condition);
            }
            catch (const std::exception& error)
            {
                metadata["gpu_status"] =
                    "failed_or_unavailable; see case error_message";
                state.SkipWithError(error.what());
            }
        }

        auto case_setup(Progress* progress)
        {
            return [progress](const benchmark::State& state)
            {
                if (progress)
                    progress->case_started(state);
            };
        }

        void register_render_case(const char* name, Metadata& metadata,
                                  const Workload& workload, Progress* progress,
                                  bool passes, BenchmarkShader variant)
        {
            auto* entry = benchmark::RegisterBenchmark(
                name, [&metadata, passes, variant](benchmark::State& state)
                { renderer(state, metadata, passes, variant); });
            entry->Setup(case_setup(progress))
                ->UseManualTime()
                ->Unit(benchmark::kMillisecond);
            for (const auto count : workload.counts)
                entry->Arg(count);
        }

        void register_condition_cases(Metadata& metadata,
                                      const Workload& workload,
                                      Progress* progress)
        {
            constexpr std::array conditions{
                std::pair{Experiment::concentrated,
                          RenderCondition::concentrated},
                std::pair{Experiment::limiting_magnitude,
                          RenderCondition::limiting_magnitude},
                std::pair{Experiment::resolution, RenderCondition::resolution}};
            for (const auto& [experiment, condition] : conditions)
            {
                if (!workload.experiments.variants.contains(experiment))
                    continue;
                const auto name =
                    std::string{render_condition_family(condition)};
                auto* entry = benchmark::RegisterBenchmark(
                    name.c_str(),
                    [&metadata, condition](benchmark::State& state)
                    {
                        renderer(state, metadata, true,
                                 BenchmarkShader::production, condition);
                    });
                entry->Setup(case_setup(progress))
                    ->UseManualTime()
                    ->Unit(benchmark::kMillisecond);
                const auto settings = render_condition_settings(condition);
                for (const auto count : workload.counts)
                    entry->Args({count, settings.width, settings.height});
            }
        }

        void register_ray_cases(Metadata& metadata, const Workload& workload,
                                Progress* progress)
        {
            if (workload.experiments.rays.empty())
                return;
            auto* entry = benchmark::RegisterBenchmark(
                "gpu/production_render_passes/rays",
                [&metadata](benchmark::State& state)
                { renderer(state, metadata, true); });
            entry->Setup(case_setup(progress))
                ->UseManualTime()
                ->Unit(benchmark::kMillisecond);
            for (const auto count : workload.counts)
                for (const auto rays : workload.experiments.rays)
                    entry->Args({count, rays});
        }

        void register_shader_cases(Metadata& metadata, const Workload& workload,
                                   Progress* progress)
        {
            constexpr std::array shaders{
                std::pair{Experiment::twinkle_off,
                          BenchmarkShader::twinkle_identity},
                std::pair{Experiment::uniform_shape,
                          BenchmarkShader::flat_profile},
                std::pair{Experiment::uniform_shape_twinkle_off,
                          BenchmarkShader::flat_profile_twinkle_identity}};
            for (const auto& [experiment, variant] : shaders)
            {
                if (!workload.experiments.variants.contains(experiment))
                    continue;
                const auto name = std::string{"gpu/experiment_render_passes/"} +
                    render::trial::shader_identity(variant);
                register_render_case(name.c_str(), metadata, workload, progress,
                                     true, variant);
            }
        }
    } // namespace

    void register_gpu_cases(Metadata& metadata, const Workload& workload,
                            Progress* progress, OwnedRecords* records)
    {
        register_render_case("gpu/production_render", metadata, workload,
                             progress, false, BenchmarkShader::production);
        register_render_case("gpu/production_render_passes", metadata, workload,
                             progress, true, BenchmarkShader::production);
        register_ray_cases(metadata, workload, progress);
        register_condition_cases(metadata, workload, progress);
        register_gpu_kernel_cases(metadata, workload, progress);
        register_shader_cases(metadata, workload, progress);
        register_owned_cases(metadata, workload, progress, records);
    }
} // namespace msc::bench
