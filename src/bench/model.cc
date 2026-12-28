#include "bench/model.hh"
#include "bench/model_fit.hh"

#include <benchmark/reporter.h>
#include <benchmark/statistics.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        using Run = benchmark::BenchmarkReporter::Run;
        using model_detail::Point;
        using Samples = std::map<std::int64_t, std::vector<double>>;

        bool scalable(std::string_view family)
        {
            return family == "gpu/kernel/project_visibility" ||
                family == "gpu/kernel/twinkle" || family == "cpu/icrs_to_enu" ||
                family == "gpu/production_render" ||
                family == "gpu/production_render_passes" ||
                family == "gpu/production_render_passes/rays" ||
                family == "gpu/experiment_render_passes/twinkle_identity" ||
                family == "gpu/experiment_render_passes/flat_profile" ||
                family ==
                "gpu/experiment_render_passes/flat_profile_twinkle_identity";
        }

        bool render_condition(std::string_view family)
        {
            return family ==
                "gpu/render_workloads/render_passes/concentrated" ||
                family == "gpu/render_workloads/render_passes/limitingmag2.5" ||
                family == "gpu/render_workloads/render_passes/resolution";
        }

        bool lighting(std::string_view family)
        {
            return family == "gpu/kernel/magnitude_to_flux" ||
                family == "gpu/kernel/perceived_colour" ||
                family == "gpu/kernel/vertex_light";
        }

        bool startup(std::string_view family)
        {
            return family == "owned/star_replay" ||
                family == "cpu/startup/pack_instances" ||
                family == "renderer/startup/instance_buffer_setup";
        }

        struct Metric
        {
            std::string name;
            bool constant{};
        };

        std::vector<Metric> metrics(std::string_view family)
        {
            if (family.starts_with("gpu/kernel/"))
                return {}; // Kernel throughput is retained without frame
                           // models.
            if (family == "cpu/icrs_to_enu")
                return {{"cpu_seconds_per_operation", false},
                        {"elapsed_seconds_per_operation", false}};
            if (family == "gpu/production_render")
                return {{"gpu_seconds_per_frame", false},
                        {"cpu_submission_seconds_per_frame", true}};
            return {{"gpu_seconds_per_frame", false},
                    {"gpu_star_pass_seconds_per_frame", false},
                    {"gpu_display_pass_seconds_per_frame", true}};
        }

        struct Series
        {
            ScalingModel model;
            Samples samples;
            bool failed{};
            bool invalid{};
        };

        std::optional<double> duration(const Run& run, const Metric& metric,
                                       std::int64_t count)
        {
            const auto found = run.counters.find(metric.name);
            if (found == run.counters.end())
                return std::nullopt;
            auto result = found->second.value;
            if (run.run_name.function_name == "cpu/icrs_to_enu")
                result *= static_cast<double>(count);
            if (!std::isfinite(result) || result <= 0)
                return std::nullopt;
            return result;
        }

        Series make_series(const Run& run, const StarWorkload& workload,
                           const Metric& metric)
        {
            Series series;
            series.model.group = workload.group;
            series.model.family = run.run_name.function_name;
            series.model.metric = metric.name;
            series.model.unit = run.run_name.function_name == "cpu/icrs_to_enu"
                ? "seconds_per_batch"
                : "seconds_per_frame";
            series.model.kind =
                metric.constant ? "constant" : "nonnegative_affine";
            series.model.status = "unavailable";
            return series;
        }

        void collect(Series& series, const Run& run, const Metric& metric,
                     std::int64_t count)
        {
            series.samples.try_emplace(count);
            if (run.skipped != benchmark::internal::NotSkipped)
            {
                series.failed = true;
                return;
            }
            const auto seconds = duration(run, metric, count);
            if (!seconds)
                series.invalid = true;
            else
                series.samples[count].push_back(*seconds);
        }

        std::vector<Point> summarize(Series& series)
        {
            std::vector<Point> points;
            for (auto& [count, values] : series.samples)
            {
                series.model.sample_counts.push_back(count);
                if (values.size() < 2)
                    series.invalid = true;
                if (values.empty())
                    continue;
                std::ranges::sort(values);
                const auto middle = values.size() / 2;
                const auto median = values.size() % 2 == 0
                    ? std::midpoint(values[middle - 1], values[middle])
                    : values[middle];
                points.push_back({count, median});
            }
            series.model.min_count = series.samples.begin()->first;
            series.model.max_count = series.samples.rbegin()->first;
            return points;
        }

        void validate(Series& series)
        {
            const auto points = summarize(series);
            auto& model = series.model;
            if (series.failed)
                model.reason = "A source case failed or was skipped";
            else if (series.invalid)
                model.reason =
                    "Each size needs at least two finite positive repetitions; "
                    "missing or invalid durations invalidate the model";
            else if (points.size() < 4)
                model.reason =
                    "At least four distinct measured sizes are required";
            else
            {
                const auto constant = model.kind == "constant";
                model.validation_points = points.size();
                model.max_relative_validation_error =
                    model_detail::validation_error(points, constant);
                const auto fit = model_detail::fit(points, constant);
                if (!fit || !model.max_relative_validation_error)
                    model.reason = "The fit or held-out prediction is not "
                                   "finite and positive";
                else if (*model.max_relative_validation_error > 0.1)
                    model.reason =
                        "Leave-one-size-out relative error exceeds 10%";
                else
                {
                    model.intercept_seconds = fit->intercept;
                    model.slope_seconds_per_star = fit->slope;
                    model.status = "validated";
                }
            }
        }

        void predict(ScalingModel& model, const AnalysisOptions& options)
        {
            model.prediction_status = "unavailable";
            if (!options.prediction_count)
                model.prediction_reason = "No prediction requested";
            else if (*options.prediction_count <= 0)
                model.prediction_reason = "Prediction count must be positive";
            else if (model.status != "validated")
                model.prediction_reason = model.reason;
            else
            {
                const auto count = *options.prediction_count;
                const auto outside =
                    count < model.min_count || count > model.max_count;
                if (outside && !options.allow_extrapolation)
                    model.prediction_reason =
                        "Target is outside the measured range; extrapolation "
                        "is disabled";
                else
                {
                    model.predicted_seconds = model_detail::evaluate(
                        {model.intercept_seconds, model.slope_seconds_per_star},
                        count);
                    if (model.predicted_seconds)
                        model.prediction_status =
                            outside ? "extrapolated" : "measured_range";
                    else
                        model.prediction_reason =
                            "Predicted duration is not finite and positive";
                }
            }
        }
    } // namespace

    std::optional<StarWorkload> star_workload(const Run& run)
    {
        if (run.run_type != Run::RT_Iteration ||
            (!scalable(run.run_name.function_name) &&
             !render_condition(run.run_name.function_name) &&
             !startup(run.run_name.function_name) &&
             !lighting(run.run_name.function_name)))
            return std::nullopt;
        const std::string_view args{run.run_name.args};
        const auto separator = args.find('/');
        const auto first = args.substr(0, separator);
        std::int64_t count{};
        const auto parsed =
            std::from_chars(first.data(), first.data() + first.size(), count);
        if (parsed.ec != std::errc{} ||
            parsed.ptr != first.data() + first.size() || count <= 0)
            return std::nullopt;
        auto name = run.run_name;
        name.args = "*";
        if (separator != std::string_view::npos)
            name.args += args.substr(separator);
        return StarWorkload{
            count,
            name.str() + ";run_threads=" + std::to_string(run.threads) +
                ";run_repetitions=" + std::to_string(run.repetitions) +
                ";time_unit=" + benchmark::GetTimeUnitString(run.time_unit)};
    }

    std::vector<ScalingModel> scaling_models(std::span<const Run> runs,
                                             const AnalysisOptions& options)
    {
        std::map<std::pair<std::string, std::string>, Series> series;
        for (const auto& run : runs)
        {
            const auto workload = star_workload(run);
            if (!workload || !scalable(run.run_name.function_name))
                continue;
            for (const auto& metric : metrics(run.run_name.function_name))
            {
                const auto key = std::pair{workload->group, metric.name};
                auto [entry, inserted] = series.try_emplace(key);
                if (inserted)
                    entry->second = make_series(run, *workload, metric);
                collect(entry->second, run, metric, workload->count);
            }
        }
        std::vector<ScalingModel> result;
        for (auto& [key, values] : series)
        {
            // A single coordinate batch is fixed. Historical sweeps still
            // support the existing batch-time analysis.
            if (values.model.family == "cpu/icrs_to_enu" &&
                values.samples.size() == 1)
                continue;
            validate(values);
            predict(values.model, options);
            result.push_back(std::move(values.model));
        }
        return result;
    }
} // namespace msc::bench
