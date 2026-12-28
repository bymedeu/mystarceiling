#include "bench/report.hh"
#include "bench/comparison.hh"
#include "bench/console.hh"
#include "bench/gpu.hh"
#include "bench/model.hh"
#include "bench/owned_report.hh"
#include "bench/progress.hh"

#include <benchmark/reporter.h>
#include <benchmark/statistics.h>
#include <benchmark/types.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        bool failed_row(std::string_view field)
        {
            return field.starts_with("\"error_occurred\": true") ||
                field.starts_with("\"skipped\": true");
        }

        bool timing_field(std::string_view field)
        {
            return field.starts_with("\"real_time\":") ||
                field.starts_with("\"cpu_time\":");
        }

        bool nonfinite_field(std::string_view field)
        {
            const auto colon = field.find(':');
            if (colon == std::string_view::npos)
                return false;
            field.remove_prefix(colon + 1);
            while (field.starts_with(' '))
                field.remove_prefix(1);
            if (field.ends_with(','))
                field.remove_suffix(1);
            return field == "NaN" || field == "-NaN" || field == "Infinity" ||
                field == "-Infinity";
        }

        std::string nullable_error_times(const std::string& native_json)
        {
            // Adapt only the pinned JSONReporter's own field lines. Error flags
            // precede times in 1.10.0; escaped user strings never span lines.
            // Its unquoted nonfinite tokens are not legal JSON: retain the
            // counter keys as null, never invented zero measurements.
            std::istringstream lines{native_json};
            std::ostringstream result;
            bool failed{};
            for (std::string line; std::getline(lines, line);)
            {
                const auto first = line.find_first_not_of(' ');
                const auto field = first == std::string::npos
                    ? std::string_view{}
                    : std::string_view{line}.substr(first);
                if (field == "}" || field == "},")
                    failed = false;
                failed = failed || failed_row(field);
                if ((failed && timing_field(field)) || nonfinite_field(field))
                {
                    const auto colon = line.find(':');
                    line.replace(colon + 1, line.size() - colon - 1,
                                 line.ends_with(',') ? " null," : " null");
                }
                result << line << '\n';
            }
            return result.str();
        }

        constexpr std::array<std::string_view, 12> native_keys{
            "date",
            "host_name",
            "executable",
            "num_cpus",
            "mhz_per_cpu",
            "cpu_scaling_enabled",
            "aslr_enabled",
            "caches",
            "load_avg",
            "library_version",
            "library_build_type",
            "json_schema_version"};

        nlohmann::ordered_json parse_native(const std::string& native)
        {
            using Json = nlohmann::ordered_json;
            std::vector<std::set<std::string>> seen;
            const auto first_key =
                [&seen](int, Json::parse_event_t event, Json& value)
            {
                if (event == Json::parse_event_t::object_start)
                    seen.emplace_back();
                else if (event == Json::parse_event_t::object_end)
                    seen.pop_back();
                else if (event == Json::parse_event_t::key)
                    return seen.back().insert(value.get<std::string>()).second;
                return true;
            };
            // Native hardware fields precede the framework's static custom map.
            // Discard later duplicate keys so overridden environment context
            // cannot forge a native hardware field.
            return Json::parse(native, first_key);
        }

        std::string resolved_context(const std::string& native,
                                     const Metadata& metadata,
                                     const Metadata& custom_context)
        {
            auto document = parse_native(native);
            auto& context = document["context"];
            for (auto item = context.begin(); item != context.end();)
                if (std::ranges::find(native_keys, item.key()) ==
                    native_keys.end())
                    item = context.erase(item);
                else
                    ++item;
            for (const auto& [key, value] : custom_context)
                context[key] = value;
            for (const auto& [key, value] : metadata)
                context[key] = value;
            if (const auto dry =
                    metadata.find("msc_benchmark_dry_run_effective");
                dry != metadata.end() && dry->second == "true")
                context["dry_run"] = "true";
            return document.dump(2) + '\n';
        }

        nlohmann::json skipped_comparison(const std::filesystem::path& path)
        {
            return {{"version", 1},
                    {"status", "skipped"},
                    {"reason", "baseline_missing"},
                    {"baseline", {{"path", path.string()}}},
                    {"cases", nlohmann::json::array()}};
        }

        void normalize_kernel(benchmark::BenchmarkReporter::Run& run)
        {
            const auto operations = run.counters.find("raw_operations");
            const auto total =
                run.counters.find("raw_gpu_kernel_total_seconds");
            if (operations == run.counters.end() ||
                total == run.counters.end() || operations->second.value <= 0 ||
                !std::isfinite(operations->second.value) ||
                !std::isfinite(total->second.value) || total->second.value < 0)
                return;
            run.counters["gpu_kernel_seconds_per_evaluation"] =
                total->second.value / operations->second.value;
        }

        std::optional<double> raw(const benchmark::BenchmarkReporter::Run& run,
                                  const char* key)
        {
            const auto found = run.counters.find(key);
            if (found == run.counters.end() ||
                !std::isfinite(found->second.value) || found->second.value < 0)
                return std::nullopt;
            return found->second.value;
        }

        std::optional<double>
        startup_operations(const benchmark::BenchmarkReporter::Run& run,
                           const char* key)
        {
            const auto operations = raw(run, key);
            const auto batch = raw(run, "operations_per_batch");
            if (!operations || *operations <= 0 || !batch || *batch < 1 ||
                std::floor(*batch) != *batch || run.iterations <= 0 ||
                *operations != *batch * static_cast<double>(run.iterations))
                return std::nullopt;
            return operations;
        }

        void normalize_packing(benchmark::BenchmarkReporter::Run& run)
        {
            run.counters.erase("cpu_seconds_per_operation");
            run.counters.erase("elapsed_seconds_per_operation");
            const auto operations = startup_operations(run, "raw_operations");
            const auto cpu = raw(run, "raw_packing_thread_cpu_total_seconds");
            const auto wall = raw(run, "raw_packing_wall_total_seconds");
            if (!operations || *operations <= 0 || !cpu || !wall || *wall <= 0)
                return;
            run.counters["cpu_seconds_per_operation"] = *cpu / *operations;
            run.counters["elapsed_seconds_per_operation"] = *wall / *operations;
        }

        void normalize_setup(benchmark::BenchmarkReporter::Run& run)
        {
            run.counters.erase("cpu_seconds_per_operation");
            run.counters.erase("elapsed_seconds_per_operation");
            run.counters.erase("setup_return_seconds_per_setup");
            run.counters.erase("setup_completed_seconds_per_setup");
            const auto setups = startup_operations(run, "raw_setups");
            const auto returned = raw(run, "raw_setup_return_total_seconds");
            const auto completed =
                raw(run, "raw_setup_completed_total_seconds");
            if (!setups || *setups <= 0 || !returned || !completed ||
                *completed <= 0 || *returned > *completed)
                return;
            run.counters["setup_return_seconds_per_setup"] =
                *returned / *setups;
            run.counters["setup_completed_seconds_per_setup"] =
                *completed / *setups;
        }

        void normalize_operations(benchmark::BenchmarkReporter::Run& run)
        {
            if (run.run_name.function_name == "owned/star_replay")
                return;
            if (run.run_name.function_name == "cpu/startup/pack_instances")
            {
                normalize_packing(run);
                return;
            }
            if (run.run_name.function_name ==
                "renderer/startup/instance_buffer_setup")
            {
                normalize_setup(run);
                return;
            }
            if (run.run_name.function_name.starts_with("gpu/kernel/"))
            {
                normalize_kernel(run);
                return;
            }
            const auto found = run.counters.find("operations_per_batch");
            if (found == run.counters.end() || run.iterations <= 0)
                return;
            const auto operations =
                found->second.value * static_cast<double>(run.iterations);
            if (!std::isfinite(operations) || operations <= 0)
                return;
            run.counters["cpu_seconds_per_operation"] =
                run.cpu_accumulated_time / operations;
            run.counters["elapsed_seconds_per_operation"] =
                run.real_accumulated_time / operations;
        }

        void annotate(benchmark::BenchmarkReporter::Run& run)
        {
            using Run = benchmark::BenchmarkReporter::Run;
            if (run.run_type != Run::RT_Iteration)
            {
                // Raw totals across repetitions are not normalized statistics.
                std::erase_if(run.counters, [](const auto& entry)
                              { return entry.first.starts_with("raw_"); });
                return;
            }
            run.counters["raw_iterations"] =
                static_cast<double>(run.iterations);
            if (run.skipped != benchmark::internal::NotSkipped)
                return;
            run.counters["raw_reported_elapsed_total_seconds"] =
                run.real_accumulated_time;
            run.counters["raw_native_cpu_total_seconds"] =
                run.cpu_accumulated_time;
            normalize_operations(run);
        }
    } // namespace

    bool Report::ReportContext(const Context& context)
    {
        context_.emplace(context);
        return true;
    }

    void Report::ReportRuns(const std::vector<Run>& runs)
    {
        if (progress_)
            progress_->cases_completed(runs);
        for (auto run : runs)
        {
            annotate(run);
            runs_.push_back(std::move(run));
        }
    }

    bool Report::failed() const
    {
        return runs_.empty() ||
            std::ranges::any_of(
                   runs_, [](const Run& run)
                   { return run.skipped != benchmark::internal::NotSkipped; });
    }

    std::string Report::native_json() const
    {
        std::ostringstream result, json_diagnostics;
        benchmark::JSONReporter reporter;
        reporter.SetOutputStream(&result);
        reporter.SetErrorStream(&json_diagnostics);
        const Context fallback;
        reporter.ReportContext(context_ ? *context_ : fallback);
        reporter.ReportRuns(runs_);
        reporter.Finalize();
        const auto native = nullable_error_times(result.str());
        return metadata_ ? resolved_context(native, *metadata_, custom_context_)
                         : native;
    }

    std::string Report::json() const
    {
        auto document = nlohmann::json::parse(native_json());
        document["msc_owned_workloads"] = owned_document(owned_);
        auto enriched = document.dump(2) + '\n';
        nlohmann::json settings = nlohmann::json::object();
        const auto context = nlohmann::json::parse(enriched)["context"];
        for (const auto& [key, value] : context.items())
            if (key.ends_with("_effective"))
            {
                const auto base = key.substr(0, key.size() - 10);
                settings[base] = {
                    {"value", value},
                    {"source",
                     context.value(base + "_source", nlohmann::json{})},
                    {"input",
                     context.value(base + "_input", nlohmann::json{})}};
            }
        auto additions =
            ",\n  \"msc_scaling\": " + scaling_json(runs_, analysis_) +
            ",\n  \"msc_effective_settings\": " + settings.dump(2);
        if (baseline_)
            additions += ",\n  \"msc_comparison\": " +
                compare_reports(*baseline_, enriched, comparison_threshold_)
                    .document.dump(2);
        else if (missing_baseline_)
            additions += ",\n  \"msc_comparison\": " +
                skipped_comparison(*missing_baseline_).dump(2);
        enriched.insert(enriched.rfind('}'), additions + "\n");
        return enriched;
    }

    std::string Report::console(const Metadata& metadata, int width) const
    {
        const auto comparison = baseline_
            ? std::optional{compare_reports(*baseline_, json(),
                                            comparison_threshold_)}
            : std::nullopt;
        return format_console(runs_, metadata, analysis_,
                              comparison ? &*comparison : nullptr, width);
    }

    std::string Report::diagnostics() const
    {
        auto result =
            format_diagnostics(runs_, context_ ? &*context_ : nullptr);
        if (missing_baseline_)
            result += "Comparison skipped: baseline missing: " +
                missing_baseline_->string() + '\n';
        return result;
    }
} // namespace msc::bench
