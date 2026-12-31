#include "bench/comparison.hh"
#include "bench/comparison_private.hh"
#include "bench/owned_comparison.hh"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iomanip>
#include <ios>
#include <iterator>
#include <limits>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <zconf.h>
#include <zlib.h>

namespace msc::bench
{
    namespace comparison
    {
        namespace
        {
            template <class Predicate>
            void fields(const Json& row,
                        std::initializer_list<const char*> keys,
                        Predicate valid)
            {
                for (const auto* key : keys)
                    if (row.contains(key) && !valid(row[key]))
                        throw std::runtime_error(
                            std::string{"Invalid comparison field: "} + key);
            }

            bool startup_metric(const std::string& key)
            {
                return key.ends_with("_seconds_per_setup") ||
                    key.starts_with("startup_") ||
                    key.starts_with("raw_packing_") ||
                    key.starts_with("raw_setup");
            }

            void validate_startup_record(const Json& row)
            {
                const auto name =
                    row.value("run_name", row["name"].get<std::string>());
                if (name.starts_with("cpu/startup/pack_instances/") ||
                    name.starts_with("renderer/startup/instance_buffer_setup/"))
                    fields(row, {"raw_operations"}, [](const Json& value)
                           { return value.is_number() || value.is_null(); });
            }

            bool numeric_metric_key(const std::string& key)
            {
                return key.ends_with("_seconds_per_frame") ||
                    key.ends_with("_seconds_per_operation") ||
                    key.ends_with("_per_batch") || startup_metric(key) ||
                    key.starts_with("gpu_") || key.starts_with("owned_") ||
                    key.ends_with("_stars");
            }

            void validate_metrics(const Json& row)
            {
                for (const auto& [key, value] : row.items())
                    if (numeric_metric_key(key) && !value.is_number() &&
                        !value.is_null())
                        throw std::runtime_error(
                            "Invalid comparison metric/identity type: " + key);
            }

            void validate_record(const Json& row)
            {
                if (!row.is_object() || !row.contains("name") ||
                    !row["name"].is_string())
                    throw std::runtime_error(
                        "Invalid comparison benchmark record");
                fields(row,
                       {"run_name", "run_type", "time_unit", "label",
                        "error_message"},
                       [](const Json& value) { return value.is_string(); });
                if (row.contains("run_type") &&
                    row["run_type"] != "iteration" &&
                    row["run_type"] != "aggregate")
                    throw std::runtime_error("Invalid comparison run_type");
                fields(row,
                       {"repetitions", "repetition_index", "threads",
                        "iterations"},
                       [](const Json& value)
                       { return value.is_number_integer(); });
                fields(row, {"cpu_time", "real_time"}, [](const Json& value)
                       { return value.is_number() || value.is_null(); });
                fields(row, {"error_occurred", "skipped"},
                       [](const Json& value) { return value.is_boolean(); });
                validate_metrics(row);
                validate_startup_record(row);
            }

            Json parse_unique(const std::string& contents)
            {
                std::vector<std::set<std::string>> keys;
                const auto callback =
                    [&keys](int, Json::parse_event_t event, Json& value)
                {
                    if (event == Json::parse_event_t::object_start)
                        keys.emplace_back();
                    else if (event == Json::parse_event_t::object_end)
                        keys.pop_back();
                    else if (event == Json::parse_event_t::key &&
                             !keys.back()
                                  .insert(value.get<std::string>())
                                  .second)
                        throw std::runtime_error(
                            "Duplicate JSON object key in comparison report");
                    return true;
                };
                return Json::parse(contents, callback);
            }
        } // namespace

        namespace
        {
            void validate_context(const Json& context)
            {
                for (const auto& [key, value] : context.items())
                    if ((key.starts_with("msc_") || key.starts_with("gpu_") ||
                         key.starts_with("gl_") || key.starts_with("glsl_") ||
                         key.starts_with("glfw_")) &&
                        !value.is_string())
                        throw std::runtime_error(
                            "Invalid comparison context identity type: " + key);
            }

            bool report_shape(const Json& report)
            {
                return report.is_object() && report.contains("context") &&
                    report["context"].is_object() &&
                    report.contains("benchmarks") &&
                    report["benchmarks"].is_array();
            }
        } // namespace

        Json read_report(const std::string& contents)
        {
            auto report = parse_unique(contents);
            if (!report_shape(report))
                throw std::runtime_error("Invalid comparison baseline: "
                                         "expected native context/benchmarks");
            validate_context(report["context"]);
            for (const auto& row : report["benchmarks"])
                validate_record(row);
            return report;
        }

        Cases cases(const Json& report)
        {
            Cases result;
            for (const auto& row : report["benchmarks"])
            {
                if (row.value("run_type", "iteration") != "iteration")
                    continue;
                const auto name =
                    row.value("run_name", row["name"].get<std::string>());
                result[name].push_back(row);
            }
            return result;
        }
    } // namespace comparison

    Baseline load_baseline(const std::filesystem::path& path)
    {
        if (!std::filesystem::is_regular_file(path))
            throw std::runtime_error(
                "Comparison baseline must be a readable regular file");
        std::ifstream input{path, std::ios::binary};
        if (!input)
            throw std::runtime_error("Cannot read comparison baseline: " +
                                     path.string());
        std::string contents{std::istreambuf_iterator<char>{input}, {}};
        if (input.bad())
            throw std::runtime_error(
                "Cannot finish reading comparison baseline");
        (void)comparison::read_report(contents);
        auto checksum = crc32(0L, Z_NULL, 0);
        std::size_t offset{};
        while (offset < contents.size())
        {
            const auto count = static_cast<uInt>(std::min(
                contents.size() - offset,
                static_cast<std::size_t>(std::numeric_limits<uInt>::max())));
            checksum =
                crc32(checksum,
                      reinterpret_cast<const Bytef*>(contents.data() + offset),
                      count);
            offset += count;
        }
        std::ostringstream hex;
        hex << std::hex << std::setfill('0') << std::setw(8) << checksum;
        return {std::filesystem::canonical(path), std::move(contents),
                hex.str()};
    }

    std::optional<Baseline>
    load_existing_baseline(const std::filesystem::path& path)
    {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        if (error == std::errc::no_such_file_or_directory ||
            (!error && status.type() == std::filesystem::file_type::not_found))
            return std::nullopt;
        if (error)
            throw std::filesystem::filesystem_error(
                "Cannot inspect comparison baseline", path, error);
        return load_baseline(path);
    }

    namespace
    {
        nlohmann::json comparison_document(const Baseline& baseline,
                                           const nlohmann::json& context,
                                           nlohmann::json rows,
                                           double neutral_percent)
        {
            return nlohmann::json{
                {"version", 1},
                {"policy_version", "msc-observed-median-v1"},
                {"baseline",
                 {{"path", baseline.path.string()},
                  {"checksum_algorithm", "CRC32 (non-security)"},
                  {"checksum", baseline.crc32_hex},
                  {"bytes", baseline.contents.size()},
                  {"context", context}}},
                {"neutral_percent", neutral_percent},
                {"policy",
                 "100*(new/old-1); unweighted repetition medians; "
                 "reciprocals before throughput median. "
                 "Observed practical bands, not significance or a "
                 "CI gate. CV is descriptive. "
                 "Matching metadata cannot establish equal "
                 "temperature, power policy or competing load."},
                {"cases", std::move(rows)}};
        }
    } // namespace

    Comparison compare_reports(const Baseline& baseline,
                               const std::string& current_json,
                               double neutral_percent)
    {
        if (!std::isfinite(neutral_percent) || neutral_percent < 0 ||
            neutral_percent > 100)
            throw std::runtime_error("Invalid comparison neutral band");
        const auto old_report = comparison::read_report(baseline.contents);
        const auto new_report = comparison::read_report(current_json);
        auto old_cases = comparison::cases(old_report);
        const auto new_cases = comparison::cases(new_report);
        auto rows = nlohmann::json::array();
        for (const auto& [name, current] : new_cases)
        {
            rows.push_back(
                name.starts_with("owned/star_replay/")
                    ? compare_owned_case(name, old_cases[name], current,
                                         old_report, new_report)
                    : comparison::compare_case(name, old_cases[name], current,
                                               old_report["context"],
                                               new_report["context"]));
            old_cases.erase(name);
        }
        for (const auto& [name, previous] : old_cases)
            rows.push_back(name.starts_with("owned/star_replay/")
                               ? compare_owned_case(name, previous, {},
                                                    old_report, new_report)
                               : comparison::compare_case(
                                     name, previous, {}, old_report["context"],
                                     new_report["context"]));
        return {comparison_document(baseline, old_report["context"],
                                    std::move(rows), neutral_percent)};
    }

    std::string delta_colour(double delta, bool higher_is_better,
                             double neutral)
    {
        const auto magnitude = std::abs(delta);
        // Decimal percent boundaries acquire a few ULPs in 100*(ratio-1).
        const auto within = [magnitude](double limit)
        {
            return magnitude <= limit ||
                std::abs(magnitude - limit) <= 8 *
                    std::numeric_limits<double>::epsilon() *
                    std::max(100.0, magnitude);
        };
        if (within(neutral))
            return "37";
        const auto better = (delta > 0) == higher_is_better;
        if (within(5))
            return better ? "38;5;120" : "38;5;217";
        if (within(15))
            return better ? "38;5;77" : "38;5;203";
        return better ? "38;5;40" : "38;5;196";
    }

    std::string Comparison::cell(std::string_view name, std::string_view metric,
                                 const std::string& value) const
    {
        if (value == "--")
            return value;
        const auto& cases = document["cases"];
        const auto row =
            std::ranges::find_if(cases, [name](const auto& entry)
                                 { return entry["native_case"] == name; });
        if (row == cases.end())
            return value;
        const auto& metrics = (*row)["metrics"];
        const auto item = std::ranges::find_if(
            metrics,
            [metric](const auto& entry)
            {
                return entry["id"] == metric && entry["status"] == "available";
            });
        if (item != metrics.end())
        {
            const auto delta = (*item)["change_percent"].get<double>();
            std::ostringstream out;
            out << value << " (" << std::showpos << std::fixed
                << std::setprecision(1) << delta << "%)";
            return "\033[" +
                delta_colour(delta, (*item)["direction"] == "higher",
                             document["neutral_percent"].get<double>()) +
                'm' + out.str() + "\033[0m";
        }
        return value;
    }

    std::string Comparison::notes() const
    {
        std::ostringstream out;
        out << "\n  Baseline: "
            << document["baseline"]["path"].get<std::string>() << '\n';
        for (const auto& row : document["cases"])
        {
            if (row["status"] != "available")
                out << "  " << row["native_case"].get<std::string>() << ": "
                    << row["reason"].get<std::string>() << '\n';
            else
                for (const auto& item : row["metrics"])
                    if (item["status"] != "available")
                        out << "  " << row["native_case"].get<std::string>()
                            << " / " << item["id"].get<std::string>() << ": "
                            << item["reason"].get<std::string>() << '\n';
            if (row["status"] == "available" &&
                (row["old_repetitions"] < 2 || row["new_repetitions"] < 2))
                out << "  " << row["native_case"].get<std::string>() << ": "
                    << row["variability_limit"].get<std::string>() << '\n';
        }
        return out.str();
    }
} // namespace msc::bench
