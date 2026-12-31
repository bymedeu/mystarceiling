#include "bench/owned_comparison_private.hh"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace msc::bench::owned_comparison
{
    namespace
    {
        std::uint64_t count(const std::string& name)
        {
            constexpr std::string_view prefix = "owned/star_replay/";
            const auto digits = std::string_view{name}.substr(prefix.size());
            const auto end = digits.find('/');
            if (end == std::string_view::npos)
                throw std::runtime_error("invalid owned native ID");
            const auto suffix = digits.substr(end);
            std::uint64_t value{};
            const auto parsed =
                std::from_chars(digits.data(), digits.data() + end, value);
            if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + end ||
                value == 0 ||
                value > static_cast<std::uint64_t>(
                            std::numeric_limits<std::int32_t>::max()) ||
                (suffix != "/manual_time" &&
                 suffix != "/iterations:1/manual_time"))
                throw std::runtime_error(
                    "invalid owned native count/scheduling");
            return value;
        }

        Json observations(const std::string& name, const Json& report)
        {
            auto result = Json::array();
            const auto id = "owned/star_replay/" + std::to_string(count(name)) +
                "/manual_time";
            const auto& pairs =
                report.at("msc_owned_workloads").at("observations");
            std::ranges::copy_if(pairs, std::back_inserter(result),
                                 [&id](const Json& pair)
                                 { return pair.at("case_id") == id; });
            return result;
        }

        bool numeric(const Json& row, const char* key, double expected)
        {
            return row.contains(key) && row[key].is_number() &&
                std::isfinite(row[key].get<double>()) && row[key] == expected;
        }

        bool valid_native(const Json& row, std::uint64_t n,
                          std::size_t repetitions)
        {
            if (row.value("error_occurred", false) ||
                row.value("skipped", false))
                return false;
            const std::initializer_list<const char*> versions{
                "owned_protocol_version",
                "owned_task_version",
                "owned_scenario_version",
                "owned_input_version",
                "iterations",
                "threads"};
            const std::initializer_list<const char*> counts{
                "owned_count", "owned_loaded_count", "owned_examined_count"};
            if (!std::ranges::all_of(versions, [&row](const char* key)
                                     { return numeric(row, key, 1); }) ||
                !std::ranges::all_of(
                    counts, [&row, n](const char* key)
                    { return numeric(row, key, static_cast<double>(n)); }))
                return false;
            return numeric(row, "owned_warmup_frames", 16) &&
                numeric(row, "owned_measured_frames", 16) &&
                numeric(row, "repetitions", static_cast<double>(repetitions));
        }

        void validate_document(const std::vector<Json>& rows,
                               const Json& paired, const Json& report)
        {
            if (paired.size() != rows.size() || paired.empty())
                throw std::runtime_error(
                    "partial owned timing/memory observation set");
            const auto& document = report.at("msc_owned_workloads");
            if (document.at("version") != 1 ||
                document.at("task_contract_id") !=
                    "stars/selection_to_render/v1" ||
                document.at("scenario") != "Stars only")
                throw std::runtime_error(
                    "invalid owned task/scenario/protocol");
        }

        void validate(const std::string& name, const std::vector<Json>& rows,
                      const Json& report)
        {
            const auto n = count(name);
            const auto paired = observations(name, report);
            validate_document(rows, paired, report);
            std::set<std::size_t> seen;
            const auto identity = cohort(name, report);
            for (const auto& row : rows)
            {
                const auto index =
                    row.at("repetition_index").get<std::size_t>();
                if (!valid_native(row, n, rows.size()) ||
                    index >= rows.size() || !seen.insert(index).second)
                    throw std::runtime_error(
                        "invalid/duplicate/partial owned native repetitions");
                const auto& pair = paired.at(index);
                if (pair.at("repetition_id") != index ||
                    pair.at("status") != "ok" ||
                    !valid_worker(row, pair.at("timing"), pair.at("memory"), n))
                    throw std::runtime_error(
                        "invalid or mismatched paired owned observation");
                const auto& worker = pair.at("timing");
                for (const auto* key : {"fixture", "settings", "environment"})
                    if (worker.at(key) != identity.at(key))
                        throw std::runtime_error(
                            "mixed owned repetition cohort");
            }
        }
    } // namespace

    Json cohort(const std::string& name, const Json& report)
    {
        const auto first = observations(name, report).at(0).at("timing");
        return {{"protocol_version", first.at("protocol_version")},
                {"fixture", first.at("fixture")},
                {"settings", first.at("settings")},
                {"environment", first.at("environment")}};
    }

    std::string evidence_reason(const std::string& name,
                                const std::vector<Json>& rows,
                                const Json& report)
    {
        try
        {
            validate(name, rows, report);
            return {};
        }
        catch (const std::exception& error)
        {
            return "owned evidence incomplete/invalid: " +
                std::string{error.what()};
        }
    }

    std::string context_reason(const Json& old, const Json& current)
    {
        for (const auto* key :
             {"msc_cpu_model",
              "msc_architecture",
              "msc_os",
              "msc_os_release",
              "num_cpus",
              "caches",
              "cpu_scaling_enabled",
              "aslr_enabled",
              "msc_compiler",
              "msc_standard_library",
              "msc_build_type",
              "msc_support_compile_flags",
              "msc_core_compile_options",
              "msc_renderer_compile_options",
              "msc_cxx_standard",
              "msc_cxx_extensions",
              "msc_sanitizers",
              "library_version",
              "library_build_type",
              "json_schema_version",
              "msc_progress_mode",
              "msc_progress_live_reporting",
              "msc_progress_refresh_interval_seconds",
              "msc_benchmark_repetitions_effective",
              "msc_benchmark_enable_random_interleaving_effective",
              "msc_benchmark_dry_run_effective",
              "msc_benchmark_perf_counters_effective"})
            if (!old.contains(key) || !current.contains(key) ||
                old[key].is_null() || old[key] != current[key] ||
                (old[key].is_string() &&
                 old[key].get<std::string>().starts_with("unavailable")))
                return "owned required build/environment/scheduling identity "
                       "missing/differs: " +
                    std::string{key};
        return {};
    }
} // namespace msc::bench::owned_comparison
