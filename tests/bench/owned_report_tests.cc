#include "bench/comparison.hh"
#include "bench/fixtures.hh"
#include "bench/owned.hh"
#include "bench/owned_replay_private.hh"
#include "bench/owned_report.hh"
#include "bench/report.hh"

#include <benchmark/counter.h>
#include <benchmark/reporter.h>
#include <benchmark/types.h>
#include <gtest/gtest.h>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    using Json = nlohmann::json;
    using Run = benchmark::BenchmarkReporter::Run;
    constexpr const char* native =
        "owned/star_replay/16/iterations:1/manual_time";
    constexpr const char* canonical = "owned/star_replay/16/manual_time";

    Json resident(std::uint64_t bytes)
    {
        return {{"available", true},
                {"bytes", bytes},
                {"reason", ""},
                {"method", "linux/proc/smaps_rollup:Rss/v1"},
                {"unit", "bytes"}};
    }

    Json memory()
    {
        Json result{{"version", 1},
                    {"enabled", true},
                    {"epoch_start_ns", 100u},
                    {"epoch_end_ns", 200u},
                    {"scoped_peak", resident(16 * 1024 * 1024)},
                    {"sampler",
                     {{"version", 1},
                      {"requested_interval_ns", 10000000},
                      {"method", "linux/proc/status:VmRSS/v1"},
                      {"available", false},
                      {"samples", Json::array()},
                      {"count", 0},
                      {"raw_count", 0},
                      {"total_count", 0},
                      {"maximum_bytes", nullptr},
                      {"reason", "short epoch"}}},
                    {"checkpoints", Json::array()}};
        for (const auto* key : {"baseline", "loaded", "selected", "released",
                                "context", "ready", "steady"})
        {
            auto value = resident(8 * 1024 * 1024);
            value["name"] = key;
            value["monotonic_ns"] = 150u;
            result["checkpoints"].push_back(value);
        }
        result["scoped_peak"]["method"] =
            "linux/proc/clear_refs=5+status:VmHWM/v1";
        result["baseline"] = result["checkpoints"][0];
        return result;
    }

    Json worker(const char* role)
    {
        msc::bench::OwnedTiming timing{.selection_wall = .004,
                                       .selection_cpu = .002,
                                       .preparation = .008,
                                       .outer = .013,
                                       .frames = {}};
        timing.frames.fill(.003);
        const msc::render::TrialSettings settings;
        return {{"protocol_version", 1},
                {"role", role},
                {"status", "ok"},
                {"count", 16},
                {"loaded_count", 16},
                {"examined_count", 16},
                {"retained_count", 6},
                {"submitted_count", 6},
                {"fixture",
                 {{"version", 1},
                  {"seed", std::to_string(msc::bench::fixture_seed)},
                  {"crc32", 123u},
                  {"bytes", 16 * 68 + 32},
                  {"records", 16}}},
                {"settings", msc::bench::owned_settings_json(settings)},
                {"timing", msc::bench::owned_timing_json(timing)},
                {"footprint",
                 msc::bench::owned_footprint_json({16, 16, 6, 16, 6}, settings,
                                                  16 * 68 + 32)},
                {"memory", memory()},
                {"environment",
                 {{"gpu_backend", "test offscreen"},
                  {"gl_vendor", "test vendor"},
                  {"gl_renderer", "test renderer"},
                  {"gl_version", "test GL 3.3"},
                  {"glsl_version", "test GLSL 330"},
                  {"glfw_version", "test GLFW"}}}};
    }

    Json row(const Json& timing, const Json& ram, int index)
    {
        Json result{{"name", native},
                    {"run_name", native},
                    {"run_type", "iteration"},
                    {"repetitions", 2},
                    {"repetition_index", index},
                    {"iterations", 1},
                    {"threads", 1},
                    {"owned_protocol_version", 1},
                    {"owned_task_version", 1},
                    {"owned_scenario_version", 1},
                    {"owned_warmup_frames", 16},
                    {"owned_measured_frames", 16}};
        for (const auto* key : {"count", "loaded_count", "examined_count",
                                "retained_count", "submitted_count"})
            result[std::string{"owned_"} + key] = timing.at(key);
        for (const auto* key : {"crc32", "bytes", "version"})
            result[std::string{"owned_input_"} + key] =
                timing.at("fixture").at(key);
        for (const auto* section : {"timing", "footprint"})
            for (const auto& [key, value] : timing.at(section).items())
                if (value.is_number())
                    result["owned_" + key] = value;
        for (const auto& checkpoint : ram.at("memory").at("checkpoints"))
            result["owned_rss_" + checkpoint.at("name").get<std::string>() +
                   "_bytes"] = checkpoint.at("bytes");
        result["owned_scoped_peak_bytes"] =
            ram["memory"]["scoped_peak"]["bytes"];
        for (const auto& [key, value] :
             msc::bench::owned_footprint_ratios(timing).items())
            if (value.is_number() && key.find("_per_") != std::string::npos)
                result["owned_" + key] = value;
        return result;
    }

    Json context()
    {
        Json result;
        for (const auto* key :
             {"msc_cpu_model",
              "msc_architecture",
              "msc_os",
              "msc_os_release",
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
              "msc_progress_mode",
              "msc_progress_live_reporting",
              "msc_progress_refresh_interval_seconds",
              "msc_benchmark_repetitions_effective",
              "msc_benchmark_enable_random_interleaving_effective",
              "msc_benchmark_dry_run_effective",
              "msc_benchmark_perf_counters_effective"})
            result[key] = "test cohort";
        result["num_cpus"] = 4;
        result["caches"] = Json::array();
        result["cpu_scaling_enabled"] = false;
        result["aslr_enabled"] = true;
        result["json_schema_version"] = 1;
        return result;
    }

    Json document()
    {
        msc::bench::OwnedRecords records;
        Json result{{"context", context()}, {"benchmarks", Json::array()}};
        for (int i = 0; i < 2; ++i)
        {
            const auto timing = worker("timing");
            const auto ram = worker("memory");
            records.observations.push_back({{"case_id", canonical},
                                            {"repetition_id", i},
                                            {"status", "ok"},
                                            {"timing", timing},
                                            {"memory", ram}});
            result["benchmarks"].push_back(row(timing, ram, i));
        }
        result["msc_owned_workloads"] = msc::bench::owned_document(records);
        return result;
    }

    msc::bench::Comparison compare(const Json& old, const Json& current)
    {
        return msc::bench::compare_reports({"old.json", old.dump(), "12345678"},
                                           current.dump());
    }

    Run run(const Json& sample)
    {
        Run result;
        result.run_name.function_name = "owned/star_replay";
        result.run_name.args = "16";
        result.run_name.iterations = "iterations:1";
        result.run_name.time_type = "manual_time";
        result.run_type = Run::RT_Iteration;
        result.iterations = 1;
        result.threads = 1;
        result.repetitions = 2;
        result.repetition_index = sample.at("repetition_index").get<int>();
        result.real_accumulated_time = .013;
        result.cpu_accumulated_time = 500;
        for (const auto& [key, value] : sample.items())
            if (key.starts_with("owned_") && value.is_number())
                result.counters[key] = value.get<double>();
        return result;
    }

    std::string plain(const std::string& value)
    {
        return std::regex_replace(value, std::regex{"\033\\[[0-9;]*m"}, "");
    }

    void expect_linked_labels(const std::string& text)
    {
        for (const auto* term :
             {"Elapsed", "Calling-thread CPU",
              "Prepare + first completed frame", "Completed warm frames",
              "Selection to first completed frame", "Observed process RAM",
              "Before loading", "Catalogue loaded", "After selection",
              "First frame ready", "After warmed frames", "Peak during replay",
              "Declared data footprint", "N 16 | retained/submitted K 6",
              "Median (ms/frame)", "Median (MiB)", "Min (ms)", "Max (ms)",
              "CV %"})
            EXPECT_NE(text.find(term), std::string::npos) << term;
    }

    std::string metric_line(const std::string& text, std::string_view label)
    {
        std::istringstream lines{text};
        for (std::string line; std::getline(lines, line);)
            if (line.starts_with("  ") && line.find(label) == 2)
                return line;
        return {};
    }
} // namespace

TEST(BenchOwnedReport, RawPairsAndSixteenFramesRemainSeparateFromNativeCpu)
{
    const auto source = document();
    msc::bench::Report report;
    report.ReportRuns(
        {run(source["benchmarks"][0]), run(source["benchmarks"][1])});
    msc::bench::OwnedRecords records;
    records.observations =
        source["msc_owned_workloads"]["observations"].get<std::vector<Json>>();
    report.set_owned_records(std::move(records));
    const auto actual = Json::parse(report.json());
    for (const int width : {80, 144})
    {
        EXPECT_NE(report.console({}, width).find("Observed process RAM"),
                  std::string::npos);
        const auto after = Json::parse(report.json());
        EXPECT_EQ(after["benchmarks"], actual["benchmarks"]);
        EXPECT_EQ(after["msc_owned_workloads"], actual["msc_owned_workloads"]);
    }
    EXPECT_EQ(actual["msc_owned_workloads"], source["msc_owned_workloads"]);
    EXPECT_EQ(actual["benchmarks"][0]["owned_selection_cpu_seconds"], .002);
    EXPECT_EQ(actual["benchmarks"][0]["raw_native_cpu_total_seconds"], 500);
    EXPECT_FALSE(actual["benchmarks"][0].contains("cpu_seconds_per_operation"));
    EXPECT_EQ(actual["msc_owned_workloads"]["observations"][0]["timing"]
                    ["timing"]["warm_frame_seconds"]
                        .size(),
              16);
}

TEST(BenchOwnedReport, FriendlySummaryHasAlignedUnitsAndResponsiveWidth)
{
    const auto source = document();
    auto second = run(source["benchmarks"][1]);
    second.counters["owned_selection_wall_seconds"] = .008;
    const std::vector runs{run(source["benchmarks"][0]), second};
    for (const int width : {80, 144})
    {
        const auto text =
            plain(msc::bench::owned_console(runs, nullptr, width));
        expect_linked_labels(text);
        std::istringstream lines{text};
        for (std::string line; std::getline(lines, line);)
            EXPECT_LE(line.size(), width) << line;
        const auto elapsed = metric_line(text, "Elapsed");
        EXPECT_TRUE(std::regex_search(
            elapsed,
            std::regex{
                R"(Elapsed +\| +6\.000 +\| +4\.000 +\| +8\.000 +\| +47\.140)"}));
        EXPECT_LT(text.find("Peak during replay"),
                  text.find("Declared data footprint"));
        EXPECT_EQ(text.find(" (+"), std::string::npos);
        EXPECT_EQ(text.find("GPU calculation"), std::string::npos);
    }
}

TEST(BenchOwnedReport, ConstantFootprintShowsThreeRowsWithTotalsAndRatios)
{
    const auto source = document();
    const auto comparison = compare(source, source);
    const std::vector runs{run(source["benchmarks"][0]),
                           run(source["benchmarks"][1])};
    for (const int width : {80, 144})
    {
        const auto raw = msc::bench::owned_console(runs, &comparison, width);
        const auto heading = raw.find("Declared data footprint");
        ASSERT_NE(heading, std::string::npos);
        const auto footprint = plain(raw.substr(heading));
        EXPECT_EQ(std::ranges::count(footprint, '\n'), 5);
        EXPECT_NE(footprint.find("B/loaded star"), std::string::npos);
        EXPECT_NE(footprint.find("B/retained star"), std::string::npos);
        for (const auto* term : {"Median", "Min", "Max", "CV %", "[varies]"})
            EXPECT_EQ(footprint.find(term), std::string::npos) << term;
        EXPECT_NE(raw.find("\033[37m1 120 B (+0.0%)\033[0m"),
                  std::string::npos);
        EXPECT_NE(raw.find("\033[37m70.000 (+0.0%)\033[0m"), std::string::npos);
        EXPECT_EQ(std::ranges::count(footprint, '%'), 7);
        for (const auto* label :
             {"Input file", "Scene capacity", "Upload payload"})
            EXPECT_FALSE(metric_line(footprint, label).empty()) << label;
        std::istringstream lines{footprint};
        for (std::string line; std::getline(lines, line);)
            EXPECT_LE(line.size(), width) << line;
    }
}

TEST(BenchOwnedReport, FootprintMarksVariationAndIncompleteObservations)
{
    const auto source = document();
    auto first = run(source["benchmarks"][0]);
    auto second = run(source["benchmarks"][1]);
    first.counters["owned_scene_reserved_bytes"] = 2 * 1024 * 1024;
    second.counters["owned_scene_reserved_bytes"] = 2 * 1024 * 1024 + 1;
    second.counters.erase("owned_upload_payload_bytes");
    const std::vector runs{first, second};
    const auto text = plain(msc::bench::owned_console(runs, nullptr, 80));
    EXPECT_NE(metric_line(text, "Scene capacity").find("2.000 MiB [varies]"),
              std::string::npos);
    EXPECT_EQ(metric_line(text, "Input file").find("[varies]"),
              std::string::npos);
    EXPECT_TRUE(std::regex_search(metric_line(text, "Upload payload"),
                                  std::regex{R"(\| +-- \| +-- \| +[0-9])"}));
}

TEST(BenchOwnedReport, ColouredDeltasStayInTheirAlignedMedianCells)
{
    const auto source = document();
    const auto comparison = compare(source, source);
    const std::vector runs{run(source["benchmarks"][0]),
                           run(source["benchmarks"][1])};
    for (const int width : {80, 144})
    {
        const auto raw = msc::bench::owned_console(runs, &comparison, width);
        EXPECT_NE(raw.find("\033[37m8.000 (+0.0%)\033[0m"), std::string::npos);
        const auto text = plain(raw);
        const auto baseline = metric_line(text, "Before loading");
        const auto peak = metric_line(text, "Peak during replay");
        ASSERT_NE(baseline.find("8.000 (+0.0%) |"), std::string::npos);
        ASSERT_NE(peak.find("16.000 (+0.0%) |"), std::string::npos);
        EXPECT_EQ(baseline.find(" (+0.0%)"), peak.find(" (+0.0%)"));
        EXPECT_EQ(baseline.rfind('|'), peak.rfind('|'));
        std::istringstream lines{text};
        for (std::string line; std::getline(lines, line);)
            EXPECT_LE(line.size(), width) << line;
    }
}

TEST(BenchOwnedComparison, FreshCompletePairsCompareTimeRamAndData)
{
    const auto source = document();
    const auto result = compare(source, source);
    const auto& item = result.document["cases"][0];
    EXPECT_EQ(item["status"], "available") << item;
    ASSERT_EQ(item["metrics"].size(), 25);
    for (const auto& metric : item["metrics"])
    {
        EXPECT_EQ(metric["status"], "available") << metric;
        EXPECT_EQ(metric["change_percent"], 0);
    }
}

TEST(BenchOwnedComparison, MissingOrDuplicateEvidenceNeverInventsRam)
{
    const auto source = document();
    for (const auto* section : {"msc_owned_workloads", "benchmarks"})
    {
        auto incomplete = source;
        if (std::string{section} == "benchmarks")
            incomplete[section].erase(1);
        else
            incomplete.erase(section);
        EXPECT_EQ(compare(incomplete, source).document["cases"][0]["status"],
                  "unavailable");
    }
    auto duplicate = source;
    duplicate["msc_owned_workloads"]["observations"][1]["repetition_id"] = 0;
    EXPECT_EQ(compare(source, duplicate).document["cases"][0]["status"],
              "unavailable");
}

TEST(BenchOwnedComparison, MatchingButInvalidNumericIdentitiesAreRejected)
{
    for (const auto* key :
         {"owned_protocol_version", "owned_task_version", "owned_count",
          "owned_measured_frames", "owned_input_crc32", "owned_input_bytes"})
    {
        auto invalid = document();
        for (auto& sample : invalid["benchmarks"])
            sample[key] = sample[key].get<double>() + 1;
        EXPECT_EQ(compare(invalid, invalid).document["cases"][0]["status"],
                  "unavailable")
            << key;
    }
    auto invalid = document();
    invalid["benchmarks"][0]["owned_count"] = "16";
    EXPECT_THROW((void)compare(invalid, invalid), std::runtime_error);
}

TEST(BenchOwnedComparison, RawFrameMeanAndWorkerCohortsMustBeComplete)
{
    const auto source = document();
    for (const auto* field : {"settings", "fixture", "environment"})
    {
        auto invalid = source;
        invalid["msc_owned_workloads"]["observations"][1]["memory"][field] =
            Json::object();
        EXPECT_EQ(compare(source, invalid).document["cases"][0]["status"],
                  "unavailable");
    }
    auto invalid = source;
    invalid["msc_owned_workloads"]["observations"][0]["timing"]["timing"]
           ["warm_frame_seconds"]
               .erase(0);
    EXPECT_EQ(compare(source, invalid).document["cases"][0]["status"],
              "unavailable");
}

TEST(BenchOwnedComparison, UnavailableScopedPeakDoesNotHideValidTiming)
{
    const auto source = document();
    auto unavailable = source;
    for (auto& pair : unavailable["msc_owned_workloads"]["observations"])
        pair["memory"]["memory"]["scoped_peak"] = {
            {"available", false},
            {"bytes", nullptr},
            {"reason", "reset denied"},
            {"method", "linux/proc/clear_refs=5+status:VmHWM/v1"},
            {"unit", "bytes"}};
    for (auto& sample : unavailable["benchmarks"])
        sample.erase("owned_scoped_peak_bytes");
    const auto result = compare(source, unavailable).document["cases"][0];
    EXPECT_EQ(result["status"], "available") << result;
    for (const auto& metric : result["metrics"])
        EXPECT_EQ(metric["status"],
                  metric["id"] == "owned_scoped_peak_bytes" ? "unavailable"
                                                            : "available")
            << metric;
    const std::vector runs{run(unavailable["benchmarks"][0]),
                           run(unavailable["benchmarks"][1])};
    const auto text = plain(msc::bench::owned_console(runs, nullptr, 80));
    const auto peak = metric_line(text, "Peak during replay");
    EXPECT_TRUE(std::regex_search(
        peak, std::regex{R"(\| +-- +\| +-- +\| +-- +\| +--)"}));
}

TEST(BenchOwnedComparison, ChangedInternalRepresentationIsComparableOutcome)
{
    const auto source = document();
    auto compact = source;
    for (auto& pair : compact["msc_owned_workloads"]["observations"])
        for (const auto* role : {"timing", "memory"})
        {
            auto& footprint = pair[role]["footprint"];
            footprint["scene_capacity"] = 6;
            footprint["scene_reserved_bytes"] = footprint["scene_live_bytes"];
            footprint["packed_stride_bytes"] = 24;
            footprint["packed_host_reserved_bytes"] = 6 * 24;
            footprint["upload_payload_bytes"] = 6 * 24;
        }
    for (std::size_t i = 0; i < compact["benchmarks"].size(); ++i)
        compact["benchmarks"][i] =
            row(compact["msc_owned_workloads"]["observations"][i]["timing"],
                compact["msc_owned_workloads"]["observations"][i]["memory"],
                static_cast<int>(i));
    compact["msc_owned_workloads"]["implementation_id"] =
        "reviewed compact implementation";
    const auto result = compare(source, compact);
    EXPECT_EQ(result.document["cases"][0]["status"], "available")
        << result.document;
    EXPECT_NE(
        result.cell(native, "owned_upload_payload_bytes", "0.001").find('%'),
        std::string::npos);
}

TEST(BenchOwnedComparison, LegacyReportHasNewOwnedCaseWithoutHistoricalMemory)
{
    const auto source = document();
    auto old = source;
    old["benchmarks"] = Json::array();
    old.erase("msc_owned_workloads");
    const auto comparison = compare(old, source);
    const auto& result = comparison.document["cases"][0];
    EXPECT_EQ(result["status"], "unavailable");
    EXPECT_EQ(result["reason"], "new only: baseline case missing");
    for (const auto& metric : result["metrics"])
        EXPECT_TRUE(metric["old"].is_null());
    const std::vector runs{run(source["benchmarks"][0]),
                           run(source["benchmarks"][1])};
    const auto peak =
        metric_line(plain(msc::bench::owned_console(runs, &comparison, 80)),
                    "Peak during replay");
    EXPECT_NE(peak.find("16.000"), std::string::npos);
    EXPECT_EQ(peak.find('%'), std::string::npos);
}

TEST(BenchOwnedReport, ZeroRetainedCountHasUnavailablePerRetainedRatios)
{
    auto sample = worker("timing");
    sample["retained_count"] = 0;
    sample["submitted_count"] = 0;
    sample["footprint"] = msc::bench::owned_footprint_json(
        {16, 16, 0, 16, 0}, msc::render::TrialSettings{}, 16 * 68 + 32);
    const auto result = msc::bench::owned_footprint_ratios(sample);
    EXPECT_TRUE(result["scene_bytes_per_retained_star"].is_null());
    EXPECT_TRUE(result["upload_bytes_per_retained_star"].is_null());
    EXPECT_EQ(result["input_bytes_per_loaded_star"], 70);
    EXPECT_EQ(result["retained_denominator"], 0);
    const std::vector runs{run(row(sample, worker("memory"), 0))};
    const auto text = plain(msc::bench::owned_console(runs, nullptr, 80));
    EXPECT_NE(text.find("retained/submitted K 0"), std::string::npos);
    EXPECT_TRUE(std::regex_search(metric_line(text, "Scene capacity"),
                                  std::regex{R"(\| +[0-9.]+ \| +--$)"}));
    EXPECT_TRUE(std::regex_search(metric_line(text, "Upload payload"),
                                  std::regex{R"(\| +0 B \| +-- \| +--$)"}));
}

TEST(BenchOwnedReport, CountsAndObservedFileBytesUseGroupedIntegers)
{
    const auto source = document();
    auto large = run(source["benchmarks"][0]);
    large.run_name.args = "1000000";
    large.counters["owned_count"] = 1000000;
    large.counters["owned_retained_count"] = 500000;
    large.counters["owned_input_file_bytes"] = 68000032;
    const std::vector runs{large, run(source["benchmarks"][0])};
    const auto text = plain(msc::bench::owned_console(runs, nullptr, 80));
    EXPECT_NE(text.find("N 1 000 000 | retained/submitted K 500 000"),
              std::string::npos);
    EXPECT_NE(text.find("68 000 032"), std::string::npos);
    EXPECT_EQ(text.find("68 000 032.000"), std::string::npos);
    EXPECT_LT(text.find("N 16 |"), text.find("N 1 000 000 |"));
    std::istringstream lines{text};
    for (std::string line; std::getline(lines, line);)
        EXPECT_LE(line.size(), 80) << line;
}

TEST(BenchOwnedComparison,
     ActualWorkerProviderChangeRejectsUnchangedParentContext)
{
    const auto source = document();
    auto changed = source;
    for (auto& pair : changed["msc_owned_workloads"]["observations"])
        for (const auto* role : {"timing", "memory"})
            pair[role]["environment"]["gl_renderer"] = "other actual renderer";
    EXPECT_EQ(changed["context"], source["context"]);
    EXPECT_EQ(compare(source, changed).document["cases"][0]["status"],
              "unavailable");
}

TEST(BenchOwnedComparison, MissingWorkerGlIdentityCannotFormValidCohort)
{
    auto invalid = document();
    for (auto& pair : invalid["msc_owned_workloads"]["observations"])
        for (const auto* role : {"timing", "memory"})
            pair[role]["environment"].erase("gl_renderer");
    EXPECT_EQ(compare(invalid, invalid).document["cases"][0]["status"],
              "unavailable");
}
