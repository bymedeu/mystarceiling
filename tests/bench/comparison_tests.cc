#include "bench/comparison.hh"
#include "bench/console.hh"
#include "bench/fixtures.hh"
#include "bench/options.hh"
#include "bench/render_workloads.hh"
#include "bench/report.hh"

#include <algorithm>
#include <array>
#include <benchmark/counter.h>
#include <benchmark/reporter.h>
#include <benchmark/types.h>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <initializer_list>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Json = nlohmann::json;
    const std::vector<const char*> context_string_keys{
        "msc_fixture",
        "msc_fixture_seed_decimal",
        "msc_cpu_model",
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
        "msc_runtime_settings_version",
        "msc_progress_mode",
        "msc_progress_live_reporting",
        "msc_progress_refresh_interval_seconds",
        "msc_replay",
        "msc_gpu_settings",
        "gpu_backend",
        "gl_vendor",
        "gl_renderer",
        "gl_version",
        "glsl_version",
        "glfw_version",
        "gpu_timestamp_counter_bits",
        "gpu_pass_timer",
        "gpu_timer"};

    Json context()
    {
        Json result = Json::object();
        for (const auto* key : context_string_keys)
            result[key] = "fixture-v1";
        for (const auto* control :
             {"benchmark_min_time", "benchmark_min_warmup_time",
              "benchmark_repetitions", "benchmark_enable_random_interleaving",
              "benchmark_dry_run", "benchmark_perf_counters",
              "benchmark_context", "v"})
            result[std::string{"msc_"} + control + "_effective"] = "1";
        result["num_cpus"] = 4;
        result["json_schema_version"] = 1;
        result["caches"] = Json::array();
        result["cpu_scaling_enabled"] = false;
        result["aslr_enabled"] = true;
        return result;
    }

    Json row(int repetition = 0, double seconds = 1,
             std::string name = "cpu/icrs_to_enu/1000000")
    {
        return {{"name", name},
                {"run_name", name},
                {"run_type", "iteration"},
                {"repetitions", 2},
                {"repetition_index", repetition},
                {"iterations", 3},
                {"threads", 1},
                {"label", "boundary-v1"},
                {"operations_per_batch", 1000000},
                {"cpu_seconds_per_operation", seconds},
                {"elapsed_seconds_per_operation", seconds * 2},
                {"cpu_time", seconds},
                {"real_time", seconds * 2},
                {"time_unit", "s"}};
    }

    Json report(double first = 1, double second = 3)
    {
        return {{"context", context()},
                {"benchmarks", Json::array({row(0, first), row(1, second)})}};
    }

    msc::bench::Comparison compare(const Json& old, const Json& current)
    {
        const msc::bench::Baseline baseline{"old.json", old.dump(), "12345678"};
        return msc::bench::compare_reports(baseline, current.dump());
    }

    class BenchComparisonFile : public testing::Test
    {
    protected:
        std::filesystem::path directory, path;
        void SetUp() override
        {
            directory = std::filesystem::temp_directory_path() /
                ("msc-comparison-" +
                 std::to_string(std::chrono::steady_clock::now()
                                    .time_since_epoch()
                                    .count()));
            std::filesystem::create_directory(directory);
            path = directory / "baseline.json";
            std::ofstream{path} << report().dump();
        }
        void TearDown() override
        {
            std::filesystem::remove_all(directory);
        }
    };
} // namespace

TEST(BenchComparison, UnroundedMetricsAndReciprocalsAreAggregatedPerRepetition)
{
    const auto comparison = compare(report(1, 3), report(2, 4));
    const auto& value = comparison.document["cases"][0];
    ASSERT_EQ(value["status"], "available");
    const auto& duration = value["metrics"][0];
    EXPECT_EQ(duration["old"], 2);
    EXPECT_EQ(duration["new"], 3);
    EXPECT_EQ(duration["change_percent"], 50);
    const auto& rate = value["metrics"][1];
    EXPECT_DOUBLE_EQ(rate["old"].get<double>(), (1.0 + 1.0 / 3) / 2);
    EXPECT_DOUBLE_EQ(rate["new"].get<double>(), (0.5 + 0.25) / 2);
    EXPECT_EQ(rate["old_samples"].size(), 2);
    EXPECT_EQ(comparison.document["baseline"]["checksum_algorithm"],
              "CRC32 (non-security)");
    EXPECT_NE(comparison
                  .cell(value["native_case"].get<std::string>(),
                        "cpu_seconds_per_operation", "3.000")
                  .find("3.000 (+50.0%)"),
              std::string::npos);
}

TEST(BenchComparison,
     SourceRevisionAndSelectionFormattingDifferencesPermitOverlappingCases)
{
    auto old = report();
    auto current = report();
    for (const auto* key :
         {"msc_git_revision", "msc_source_inputs_sha256",
          "msc_build_inputs_sha256", "msc_output_formats",
          "msc_output_destination", "msc_reference_count",
          "msc_console_width_input", "msc_console_width_effective",
          "msc_workload_counts", "msc_benchmark_filter_effective"})
    {
        old["context"][key] = "old";
        current["context"][key] = "different";
    }
    EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
              "available");
}

TEST(BenchComparison,
     MissingOrMismatchedRequiredMetadataSuppressesColoursWithReason)
{
    for (const auto* key :
         {"msc_fixture_seed_decimal", "msc_compiler", "msc_sanitizers",
          "msc_cpu_model", "msc_benchmark_min_time_effective",
          "msc_progress_mode"})
    {
        auto current = report();
        current["context"].erase(key);
        const auto missing = compare(report(), current);
        EXPECT_EQ(missing.document["cases"][0]["status"], "unavailable") << key;
        EXPECT_NE(missing.notes().find(key), std::string::npos);
        EXPECT_EQ(missing.cell("cpu/icrs_to_enu/1000000",
                               "cpu_seconds_per_operation", "2.000"),
                  "2.000");
        current["context"][key] = "changed";
        EXPECT_EQ(compare(report(), current).document["cases"][0]["status"],
                  "unavailable")
            << key;
    }
}

TEST(BenchComparison, FailedPartialAndDuplicateCasesLeaveOtherCasesUsable)
{
    for (const int failure : {0, 1, 2})
    {
        auto old = report();
        auto current = report();
        if (failure == 0)
            current["benchmarks"][1]["error_occurred"] = true;
        if (failure == 1)
            current["benchmarks"].erase(1);
        if (failure == 2)
            current["benchmarks"][1]["repetition_index"] = 0;
        for (int i = 0; i < 2; ++i)
        {
            auto good = row(i, 2, "cpu/icrs_to_enu/2000000");
            old["benchmarks"].push_back(good);
            current["benchmarks"].push_back(good);
        }
        const auto result = compare(old, current).document["cases"];
        EXPECT_EQ(result[0]["status"], "unavailable");
        EXPECT_EQ(result[1]["status"], "available");
    }
}

TEST(BenchComparison, MissingCasesDoNotImplyRemovalOrFabricateDeltas)
{
    auto old = report();
    auto current = report();
    for (auto& sample : current["benchmarks"])
    {
        sample["run_name"] = "cpu/icrs_to_enu/2000000";
        sample["name"] = sample["run_name"];
    }
    const auto result = compare(old, current);
    EXPECT_EQ(result.document["cases"].size(), 2);
    EXPECT_NE(result.notes().find("new only"), std::string::npos);
    EXPECT_NE(result.notes().find("old only"), std::string::npos);
    EXPECT_TRUE(
        result.document["cases"][0]["metrics"][0]["change_percent"].is_null());
}

TEST(BenchComparison, MissingMetricsAndZeroDurationsNeverCreateRatios)
{
    for (const int invalid : {0, 1})
    {
        auto current = report();
        if (invalid == 0)
            current["benchmarks"][1].erase("cpu_seconds_per_operation");
        else
            for (auto& sample : current["benchmarks"])
                sample["cpu_seconds_per_operation"] = 0;
        const auto result =
            compare(report(), current).document["cases"][0]["metrics"][0];
        EXPECT_EQ(result["status"], "unavailable");
        EXPECT_TRUE(result["change_percent"].is_null());
    }
    const auto result =
        compare(report(0, 0), report()).document["cases"][0]["metrics"][0];
    EXPECT_TRUE(result["change_percent"].is_null());
}

TEST(BenchComparison, SingleRepetitionDisclosesUnavailableVariability)
{
    auto document = report();
    document["benchmarks"].erase(1);
    document["benchmarks"][0]["repetitions"] = 1;
    const auto result = compare(document, document);
    EXPECT_EQ(result.document["cases"][0]["status"], "available");
    EXPECT_NE(result.notes().find("variability unavailable"),
              std::string::npos);
}

TEST(BenchComparison,
     NeutralAndIntensityBoundariesAreInclusiveWithFloatRoundoff)
{
    using msc::bench::delta_colour;
    for (const double delta : {-2.0, 0.0, 2.0, 100 * (1.02 - 1)})
        EXPECT_EQ(delta_colour(delta, false), "37");
    EXPECT_EQ(delta_colour(2.0001, false), "38;5;217");
    EXPECT_EQ(delta_colour(-5, false), "38;5;120");
    EXPECT_EQ(delta_colour(-5.001, false), "38;5;77");
    EXPECT_EQ(delta_colour(-15, false), "38;5;77");
    EXPECT_EQ(delta_colour(-15.001, false), "38;5;40");
    EXPECT_EQ(delta_colour(20, true), "38;5;40");
    EXPECT_EQ(delta_colour(20, false), "38;5;196");
}

TEST_F(BenchComparisonFile,
       RejectsMalformedAndDuplicateKeyReportsBeforeMeasurement)
{
    for (const auto* text :
         {"{", "[]", "{}", "{\"context\":{},\"benchmarks\":42}",
          "{\"context\":{},\"context\":{},\"benchmarks\":[]}",
          "{\"context\":{},\"benchmarks\":[{\"name\":4}]}",
          "{\"context\":{},\"benchmarks\":[{\"name\":\"case\",\"repetitions\":"
          "\"7\"}]}"})
    {
        std::ofstream{path} << text;
        EXPECT_THROW((void)msc::bench::load_baseline(path), std::exception)
            << text;
    }
}

TEST_F(BenchComparisonFile, MissingBaselineIncludesMissingParentsOnly)
{
    EXPECT_TRUE(msc::bench::load_existing_baseline(path).has_value());
    EXPECT_FALSE(
        msc::bench::load_existing_baseline(directory / "missing.json"));
    EXPECT_FALSE(msc::bench::load_existing_baseline(
        directory / "missing" / "parent" / "baseline.json"));
    EXPECT_THROW((void)msc::bench::load_baseline(directory / "missing.json"),
                 std::exception);
    EXPECT_THROW((void)msc::bench::load_existing_baseline(directory),
                 std::exception);
    const auto loop = directory / "loop";
    std::filesystem::create_symlink(loop, loop);
    EXPECT_THROW((void)msc::bench::load_existing_baseline(loop),
                 std::exception);
}

TEST_F(BenchComparisonFile, ExistingUnreadableBaselineDoesNotBecomeMissing)
{
    using std::filesystem::perms;
    std::filesystem::permissions(path, perms::none);
    const bool privileged_read = static_cast<bool>(std::ifstream{path});
    if (privileged_read)
    {
        std::filesystem::permissions(path, perms::owner_all);
        GTEST_SKIP() << "Current account can read permission-denied files";
    }
    EXPECT_THROW((void)msc::bench::load_existing_baseline(path),
                 std::exception);
    std::filesystem::permissions(path, perms::owner_all);
}

TEST_F(BenchComparisonFile, ExistingInvalidBaselineNeverUsesMissingFallback)
{
    std::ofstream{path} << "malformed JSON [";
    EXPECT_THROW((void)msc::bench::load_existing_baseline(path),
                 std::exception);
}

TEST(BenchComparison, SkippedComparisonKeepsSamplesAndOneDiagnostic)
{
    benchmark::BenchmarkReporter::Run sample;
    sample.run_name.function_name = "cpu/example";
    sample.iterations = 2;
    sample.repetitions = 1;
    sample.counters["operations_per_batch"] = 4;
    sample.cpu_accumulated_time = 8;
    sample.real_accumulated_time = 16;
    msc::bench::Report result;
    result.set_comparison_skipped("missing/old.json");
    result.ReportRuns({sample});
    const auto document = Json::parse(result.json());
    EXPECT_EQ(document["benchmarks"][0]["cpu_seconds_per_operation"], 1);
    EXPECT_EQ(document["benchmarks"][0]["raw_iterations"], 2);
    EXPECT_EQ(document["msc_comparison"]["status"], "skipped");
    EXPECT_EQ(document["msc_comparison"]["reason"], "baseline_missing");
    EXPECT_EQ(document["msc_comparison"]["baseline"]["path"],
              "missing/old.json");
    EXPECT_TRUE(document["msc_comparison"]["cases"].empty());
    const auto diagnostics = result.diagnostics();
    const auto start = diagnostics.find("Comparison skipped:");
    ASSERT_NE(start, std::string::npos);
    EXPECT_EQ(diagnostics.find("Comparison skipped:", start + 1),
              std::string::npos);
    EXPECT_EQ(result.console().find("Comparison skipped:"), std::string::npos);
}

TEST_F(BenchComparisonFile,
       RetainsImmutableSnapshotAndExplicitNonSecurityChecksum)
{
    const auto baseline = msc::bench::load_baseline(path);
    EXPECT_EQ(baseline.crc32_hex.size(), 8);
    std::ofstream{path} << "now malformed [";
    EXPECT_EQ(msc::bench::compare_reports(baseline, report().dump())
                  .document["cases"][0]["status"],
              "available");
}

TEST_F(BenchComparisonFile, ProtectsBaselineAliasesAtPreparationAndPublication)
{
    const auto contents = msc::bench::load_baseline(path).contents;
    msc::bench::Output output;
    output.formats.json = true;
    output.protected_inputs.push_back(path);
    const auto target = directory / "output.json";
    output.destination = target.string();
    const auto executable =
        std::filesystem::canonical("/proc/self/exe").string();
    for (const bool hard : {false, true})
    {
        if (hard)
            std::filesystem::create_hard_link(path, target);
        else
            std::filesystem::create_symlink(path, target);
        EXPECT_THROW(msc::bench::prepare_output(output, executable),
                     std::runtime_error);
        EXPECT_THROW(msc::bench::publish(output, "overwrite", "", executable),
                     std::runtime_error);
        std::filesystem::remove(target);
    }
    msc::bench::prepare_output(output, executable);
    std::filesystem::create_hard_link(path, target);
    EXPECT_THROW(msc::bench::publish(output, "overwrite", "", executable),
                 std::runtime_error);
    EXPECT_EQ(msc::bench::load_baseline(path).contents, contents);
}

namespace
{
    Json gpu_report()
    {
        const std::string name =
            "gpu/experiment_render_passes/flat_profile/1000000/manual_time";
        auto result = report();
        for (auto& sample : result["benchmarks"])
        {
            sample["name"] = name;
            sample["run_name"] = name;
            for (const auto* key :
                 {"frames_per_batch", "submitted_stars", "above_horizon_stars",
                  "magnitude_eligible_stars",
                  "geometric_candidate_estimate_stars", "width_pixels",
                  "height_pixels", "exposure_seconds", "ray_count",
                  "gpu_workload_version", "warmup_frames_before_scheduling",
                  "gpu_shader_variant", "gpu_pass_probe_version",
                  "gpu_timestamp_markers_per_batch",
                  "gpu_flat_profile_version"})
                sample[key] = 1;
            sample["gpu_seconds_per_frame"] = 0.003;
            sample["gpu_star_pass_seconds_per_frame"] = 0.002;
            sample["gpu_display_pass_seconds_per_frame"] = 0.001;
        }
        return result;
    }

    std::vector<std::size_t> separators(const std::string& line)
    {
        std::vector<std::size_t> result;
        auto position = line.find('|');
        while (position != std::string::npos)
        {
            result.push_back(position);
            position = line.find('|', position + 1);
        }
        return result;
    }
} // namespace

TEST(BenchComparison, GpuProbeReplaySettingsAndFlatProfileIdentityAreRequired)
{
    const auto old = gpu_report();
    EXPECT_EQ(compare(old, old).document["cases"][0]["status"], "available");
    for (const auto* key :
         {"msc_replay", "msc_gpu_settings", "gpu_pass_timer", "gl_renderer"})
    {
        auto current = old;
        current["context"][key] = "changed";
        EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                  "unavailable")
            << key;
    }
    for (const auto* key :
         {"gpu_pass_probe_version", "gpu_flat_profile_version", "ray_count",
          "width_pixels"})
    {
        auto current = old;
        for (auto& sample : current["benchmarks"])
            sample.erase(key);
        EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                  "unavailable")
            << key;
    }
}

TEST(BenchComparison,
     CurrentZeroGpuMeasurementIsRetainedWithoutAnImprovementRatio)
{
    auto current = gpu_report();
    for (auto& sample : current["benchmarks"])
        sample["gpu_star_pass_seconds_per_frame"] = 0;
    const auto result =
        compare(gpu_report(), current).document["cases"][0]["metrics"][1];
    EXPECT_EQ(result["new"], 0);
    EXPECT_EQ(result["new_samples"], Json::array({0, 0}));
    EXPECT_EQ(result["status"], "unavailable");
    EXPECT_TRUE(result["change_percent"].is_null());
}

namespace
{
    msc::bench::Comparison inline_comparison()
    {
        auto old = report();
        auto current = report(.98, 2.94);
        for (int i = 0; i < 2; ++i)
        {
            old["benchmarks"].push_back(row(i, 2, "cpu/icrs_to_enu/2000000"));
            current["benchmarks"].push_back(
                row(i, 1, "cpu/icrs_to_enu/2000000"));
        }
        return compare(old, current);
    }

    std::vector<benchmark::BenchmarkReporter::Run> inline_runs()
    {
        std::vector<benchmark::BenchmarkReporter::Run> runs;
        for (const auto count : {1000000, 2000000})
        {
            benchmark::BenchmarkReporter::Run sample;
            sample.run_name.function_name = "cpu/icrs_to_enu";
            sample.run_name.args = std::to_string(count);
            sample.counters["cpu_seconds_per_operation"] = 1.0 / 12822490.525;
            sample.counters["elapsed_seconds_per_operation"] = .00001;
            runs.push_back(sample);
        }
        return runs;
    }
} // namespace

TEST(BenchComparison, InlineAnsiCellsAlignAndExactCountsRemainVisible)
{
    const auto comparison = inline_comparison();
    const auto runs = inline_runs();
    const auto console =
        msc::bench::format_console(runs, {}, {}, &comparison, 240);
    const auto plain =
        std::regex_replace(console, std::regex{"\033\\[[0-9;]*m"}, "");
    const auto header_start = plain.find("  Case");
    const auto first_start = plain.find("  ICRS to ENU");
    const auto second_start = plain.find("  ICRS to ENU", first_start + 1);
    ASSERT_NE(header_start, std::string::npos);
    ASSERT_NE(first_start, std::string::npos);
    ASSERT_NE(second_start, std::string::npos);
    const auto header = separators(plain.substr(
        header_start, plain.find('\n', header_start) - header_start));
    EXPECT_EQ(separators(plain.substr(
                  first_start, plain.find('\n', first_start) - first_start)),
              header);
    const auto second_header_start = plain.rfind("  Case", second_start);
    ASSERT_NE(second_header_start, std::string::npos);
    const auto second_header = separators(plain.substr(
        second_header_start,
        plain.find('\n', second_header_start) - second_header_start));
    EXPECT_EQ(separators(plain.substr(
                  second_start, plain.find('\n', second_start) - second_start)),
              second_header);
    EXPECT_EQ(plain.find("cpu/icrs_to_enu/1000000"), std::string::npos);
    EXPECT_NE(plain.find("1 000 000"), std::string::npos);
    EXPECT_NE(plain.find("2 000 000"), std::string::npos);
    EXPECT_NE(plain.find("12 822 490.525"), std::string::npos);
    EXPECT_NE(plain.find("(-2.0%)"), std::string::npos);
}

namespace
{
    Json mixed_alignment_report(bool baseline)
    {
        Json samples = Json::array();
        for (const auto* name : {"cpu/a", "cpu/longer", "cpu/uncompared"})
        {
            const std::string family{name};
            if (baseline && family == "cpu/uncompared")
                continue;
            const auto seconds = family == "cpu/a" ? 1e-10 : 1e-8;
            const auto spread = family == "cpu/a" ? .01 : .1;
            const auto ratio = !baseline ? 1 : family == "cpu/a" ? 1.035 : .835;
            samples.push_back(row(0, seconds * (1 - spread) / ratio, name));
            samples.push_back(row(1, seconds * (1 + spread) / ratio, name));
        }
        return {{"context", context()}, {"benchmarks", samples}};
    }

    std::vector<std::string> alignment_lines(const std::string& console)
    {
        std::istringstream lines{console};
        std::vector<std::string> result;
        for (std::string line; std::getline(lines, line);)
            if (line.starts_with("  cpu/") && line.contains('|'))
                result.push_back(line);
        return result;
    }

    std::vector<std::size_t> decimal_positions(const std::string& line)
    {
        const std::regex value{"[0-9 ]+\\.[0-9]{3}"};
        std::vector<std::size_t> result;
        for (auto match = std::sregex_iterator(line.begin(), line.end(), value);
             match != std::sregex_iterator{}; ++match)
            result.push_back(static_cast<std::size_t>(match->position()) +
                             match->str().find('.'));
        return result;
    }
} // namespace

TEST(BenchComparison, MixedMagnitudesAndDeltaWidthsKeepNumericDecimalsAligned)
{
    const auto current = mixed_alignment_report(false);
    const auto comparison = compare(mixed_alignment_report(true), current);
    std::vector<benchmark::BenchmarkReporter::Run> runs;
    for (const auto& sample : current["benchmarks"])
    {
        benchmark::BenchmarkReporter::Run run;
        run.run_name.function_name = sample["run_name"].get<std::string>();
        run.counters["cpu_seconds_per_operation"] =
            sample["cpu_seconds_per_operation"].get<double>();
        run.counters["elapsed_seconds_per_operation"] =
            sample["elapsed_seconds_per_operation"].get<double>();
        runs.push_back(run);
    }
    const auto console =
        msc::bench::format_console(runs, {}, {}, &comparison, 240);
    EXPECT_NE(console.find("m0.100 (+3.5%)\033[0m"), std::string::npos);
    EXPECT_NE(console.find("m10.000 (-16.5%)\033[0m"), std::string::npos);
    const auto plain =
        std::regex_replace(console, std::regex{"\033\\[[0-9;]*m"}, "");
    const auto lines = alignment_lines(plain);
    ASSERT_EQ(lines.size(), 3);
    EXPECT_NE(plain.find("10 001 000 100.010"), std::string::npos);
    EXPECT_NE(plain.find("1.414"), std::string::npos);
    EXPECT_NE(plain.find("14.142"), std::string::npos);
    EXPECT_NE(plain.find("(+3.5%)"), std::string::npos);
    EXPECT_NE(plain.find("(-16.5%)"), std::string::npos);
    ASSERT_EQ(decimal_positions(lines[0]).size(), 6);
    for (const auto& line : lines)
    {
        EXPECT_EQ(line.find("cpu/"), 2);
        EXPECT_EQ(separators(line), separators(lines[0]));
        EXPECT_EQ(decimal_positions(line), decimal_positions(lines[0])) << line;
        EXPECT_LE(line.size(), 240);
    }
}

namespace
{
    Json kernel_report(const std::string& kind = "project_visibility")
    {
        auto result = report();
        const auto name = "gpu/kernel/" + kind + "/64/manual_time";
        for (auto& sample : result["benchmarks"])
        {
            sample["name"] = name;
            sample["run_name"] = name;
            for (const auto* key :
                 {"gpu_kernel_kind", "gpu_kernel_version",
                  "gpu_kernel_batch_dispatches", "submitted_stars",
                  "gpu_projection_visibility", "gpu_twinkle", "gpu_core_halo",
                  "gpu_ray_profile", "ray_count", "width_pixels",
                  "height_pixels", "gpu_kernel_evaluations_per_batch"})
                sample[key] = 1;
            sample["gpu_kernel_seconds_per_evaluation"] = 0.000002;
        }
        result["context"]["gpu_kernel_settings"] = "fixed kernel inputs";
        result["context"]["gpu_kernel_timer"] = "16-dispatch timestamp batch";
        for (const auto* key :
             {"msc_replay", "msc_gpu_settings", "gpu_pass_timer", "gpu_timer"})
            result["context"].erase(key);
        return result;
    }
} // namespace

TEST(BenchComparison, KernelMetricsUseEvaluationDurationAndReciprocalSamples)
{
    const auto old = kernel_report();
    auto current = old;
    current["benchmarks"][0]["gpu_kernel_seconds_per_evaluation"] = 0.000001;
    const auto result = compare(old, current).document["cases"][0];
    ASSERT_EQ(result["status"], "available");
    ASSERT_EQ(result["metrics"].size(), 2);
    EXPECT_EQ(result["metrics"][0]["unit"], "seconds_per_evaluation");
    EXPECT_EQ(result["metrics"][1]["unit"], "evaluations_per_second");
    EXPECT_EQ(result["metrics"][0]["change_percent"], -25);
    EXPECT_EQ(result["metrics"][1]["new"], 750000);
    EXPECT_EQ(result["metrics"][1]["new_samples"],
              Json::array({1000000, 500000}));
}

TEST(BenchComparison, KernelIdentityRequiresOnlyItsOwnWorkloadAndTimer)
{
    for (const auto* kind :
         {"project_visibility", "twinkle", "core_halo", "rays"})
    {
        const auto old = kernel_report(kind);
        EXPECT_EQ(compare(old, old).document["cases"][0]["status"],
                  "available");
        for (const auto* key :
             {"gpu_kernel_version", "gpu_kernel_kind",
              "gpu_kernel_evaluations_per_batch", "width_pixels"})
        {
            auto current = old;
            current["benchmarks"][1].erase(key);
            EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                      "unavailable")
                << kind << ':' << key;
        }
        auto current = old;
        current["context"].erase("gpu_kernel_timer");
        EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                  "unavailable");
    }
}

TEST(BenchComparison, KernelNormalizationUsesGpuTotalsWithoutCpuMetrics)
{
    benchmark::BenchmarkReporter::Run sample;
    sample.run_name.function_name = "gpu/kernel/twinkle";
    sample.iterations = 2;
    sample.counters["operations_per_batch"] = 64;
    sample.counters["raw_operations"] = 128;
    sample.counters["raw_gpu_kernel_total_seconds"] = 0.5;
    msc::bench::Report result;
    result.ReportRuns({sample});
    const auto document = Json::parse(result.json());
    const auto& output = document["benchmarks"][0];
    EXPECT_EQ(output["gpu_kernel_seconds_per_evaluation"], 0.5 / 128);
    EXPECT_FALSE(output.contains("cpu_seconds_per_operation"));
    EXPECT_FALSE(output.contains("elapsed_seconds_per_operation"));
    EXPECT_FALSE(output.contains("frames_per_batch"));
}

TEST(BenchComparison, KernelRejectsChangedProfileOrAnimationSettings)
{
    const auto old = kernel_report();
    auto current = old;
    current["context"]["gpu_kernel_settings"] = "changed exposure or profile";
    const auto result = compare(old, current).document["cases"][0];
    EXPECT_EQ(result["status"], "unavailable");
    EXPECT_NE(result["reason"].get<std::string>().find("gpu_kernel_settings"),
              std::string::npos);
}

TEST_F(BenchComparisonFile, ExistingDanglingSymlinkIsNotAnAbsentBaseline)
{
    const auto link = directory / "dangling.json";
    std::filesystem::create_symlink(directory / "absent.json", link);
    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_THROW((void)msc::bench::load_existing_baseline(link),
                 std::runtime_error);
}

namespace
{
    constexpr std::array condition_identity_keys{
        "gpu_render_workload_version",
        "gpu_render_condition",
        "gpu_render_condition_version",
        "gpu_concentration_transform_version",
        "joint_eligible_stars",
        "projected_centres_counted",
        "projected_centres_peak_tile_occupancy",
        "projected_centres_tile_size_pixels",
        "projected_centres_tile_columns",
        "projected_centres_tile_rows",
        "gpu_workload_brightness",
        "gpu_workload_limiting_magnitude",
        "gpu_workload_core_width",
        "gpu_workload_halo_width",
        "gpu_workload_halo_fraction",
        "gpu_workload_ray_fraction",
        "gpu_workload_ray_length",
        "gpu_workload_ray_width",
        "gpu_workload_support_sigma",
        "gpu_workload_twinkle_strength",
        "gpu_workload_twinkle_zenith_fraction",
        "gpu_workload_twinkle_colour_delay",
        "gpu_workload_picture_mode"};

    void render_identity(Json& document, const std::string& name,
                         const msc::render::TrialSettings& settings)
    {
        const auto stars = msc::bench::render_fixture(64);
        const auto counts = msc::bench::scene_counts(stars, settings);
        for (auto& sample : document["benchmarks"])
        {
            sample["name"] = sample["run_name"] = name;
            sample.erase("gpu_flat_profile_version");
            sample.erase("operations_per_batch");
            sample.erase("cpu_seconds_per_operation");
            sample.erase("elapsed_seconds_per_operation");
            sample["submitted_stars"] = counts.submitted;
            sample["above_horizon_stars"] = counts.above_horizon;
            sample["magnitude_eligible_stars"] = counts.magnitude_eligible;
            sample["geometric_candidate_estimate_stars"] =
                counts.geometric_candidates;
            sample["width_pixels"] = settings.width;
            sample["height_pixels"] = settings.height;
            sample["ray_count"] = settings.ray_count;
            sample["exposure_seconds"] = 1.0 / 30;
            sample["frames_per_batch"] =
                sample["warmup_frames_before_scheduling"] = 16;
            sample["gpu_timestamp_markers_per_batch"] = 50;
            sample["gpu_shader_variant"] = 0;
        }
    }

    Json condition_report(msc::bench::RenderCondition condition)
    {
        namespace bench = msc::bench;
        const auto settings = bench::render_condition_settings(condition);
        const auto stars = bench::render_condition_fixture(64, condition);
        auto result = gpu_report();
        for (const auto& [key, value] : bench::build_metadata())
            result["context"][key] = value;
        const auto name =
            std::string{bench::render_condition_family(condition)} + "/64/" +
            std::to_string(settings.width) + "/" +
            std::to_string(settings.height) + "/manual_time";
        render_identity(result, name, settings);
        const auto counts = bench::scene_counts(stars, settings);
        const auto counters = bench::render_condition_counters(
            condition, settings, bench::centre_density(stars, settings));
        for (auto& sample : result["benchmarks"])
        {
            sample["geometric_candidate_estimate_stars"] =
                counts.geometric_candidates;
            for (const auto& [key, value] : counters)
                sample[key] = value;
        }
        return result;
    }

    void append_samples(Json& destination, const Json& source)
    {
        for (const auto& sample : source["benchmarks"])
            destination["benchmarks"].push_back(sample);
    }

    Json historical_matrix()
    {
        auto result = report();
        result["benchmarks"] = Json::array();
        // Use the existing fixture/settings metadata shape: settings are a JSON
        // string, not an object. Timings are synthetic, not benchmark evidence.
        for (const auto& [key, value] : msc::bench::build_metadata())
            result["context"][key] = value;
        result["context"]["gpu_kernel_timer"] =
            "GL_TIMESTAMP batch endpoints; 16 dispatches; no presentation";
        for (const auto* name :
             {"cpu/icrs_to_enu/64", "cpu/scintillation_frame/30",
              "cpu/scintillation_frame/60"})
            for (int i = 0; i < 2; ++i)
            {
                auto sample = row(i, 1, name);
                sample["exposure_seconds"] = 1.0 / 30;
                result["benchmarks"].push_back(sample);
            }
        return result;
    }

    void append_legacy_render_cases(Json& result)
    {
        const std::array families{
            "gpu/production_render",
            "gpu/production_render_passes",
            "gpu/production_render_passes/rays",
            "gpu/production_render_passes/rays",
            "gpu/experiment_render_passes/twinkle_identity",
            "gpu/experiment_render_passes/flat_profile",
            "gpu/experiment_render_passes/flat_profile_twinkle_identity"};
        for (std::size_t i = 0; i < families.size(); ++i)
        {
            auto part = gpu_report();
            msc::render::TrialSettings settings;
            settings.ray_count = i == 2 ? 12 : i == 3 ? 24 : 4;
            const auto rays = i == 2 || i == 3
                ? "/" + std::to_string(settings.ray_count)
                : "";
            render_identity(
                part, std::string{families[i]} + "/64" + rays + "/manual_time",
                settings);
            for (auto& sample : part["benchmarks"])
            {
                sample["gpu_shader_variant"] = i < 4 ? 0 : i - 3;
                if (i >= 5)
                    sample["gpu_flat_profile_version"] = 1;
                if (i == 0)
                    sample["cpu_submission_seconds_per_frame"] = .00001;
            }
            append_samples(result, part);
        }
    }

    Json legacy_matrix()
    {
        auto result = historical_matrix();
        append_legacy_render_cases(result);
        const std::array names{"project_visibility/64", "twinkle/64",
                               "core_halo/1280/720",    "rays/4/1280/720",
                               "rays/12/1280/720",      "rays/24/1280/720"};
        for (const auto* name : names)
        {
            const std::string suffix{name};
            auto part = kernel_report(suffix.substr(0, suffix.find('/')));
            for (auto& sample : part["benchmarks"])
                sample["name"] = sample["run_name"] =
                    "gpu/kernel/" + suffix + "/manual_time";
            append_samples(result, part);
        }
        return result;
    }

    Json expanded_matrix()
    {
        auto result = legacy_matrix();
        for (const auto condition : msc::bench::render_conditions())
            append_samples(result, condition_report(condition));
        return result;
    }
} // namespace

TEST(BenchComparison, OldSixteenCaseReportKeepsAllLegacyOverlapsWithNineteen)
{
    const auto old = legacy_matrix();
    const auto current = expanded_matrix();
    ASSERT_TRUE(old["context"]["msc_gpu_settings"].is_string());
    ASSERT_TRUE(old["context"]["gpu_kernel_settings"].is_string());
    ASSERT_EQ(old["benchmarks"].size(), 32);
    ASSERT_EQ(current["benchmarks"].size(), 38);
    const auto cases = compare(old, current).document["cases"];
    ASSERT_EQ(cases.size(), 19);
    std::size_t legacy{}, added{};
    for (const auto& item : cases)
    {
        const auto name = item["native_case"].get<std::string>();
        if (name.starts_with("gpu/render_workloads/"))
        {
            ++added;
            EXPECT_EQ(item["status"], "unavailable");
            EXPECT_EQ(item["reason"], "new only: baseline case missing");
        }
        else
        {
            ++legacy;
            EXPECT_EQ(item["status"], "available") << name << item["reason"];
        }
    }
    EXPECT_EQ(legacy, 16);
    EXPECT_EQ(added, 3);
}

TEST(BenchComparison, EachRenderConditionRequiresCompleteIdentityPerRepetition)
{
    for (const auto condition : msc::bench::render_conditions())
    {
        const auto old = condition_report(condition);
        const auto compatible = compare(old, old).document["cases"][0];
        ASSERT_EQ(compatible["status"], "available");
        ASSERT_EQ(compatible["metrics"].size(), 3);
        for (const auto& metric : compatible["metrics"])
        {
            EXPECT_EQ(metric["status"], "available");
            EXPECT_EQ(metric["unit"], "seconds_per_frame");
            EXPECT_EQ(metric["id"].get<std::string>().find("submission"),
                      std::string::npos);
        }
        for (const auto* key : condition_identity_keys)
            for (const bool missing : {false, true})
            {
                auto current = old;
                if (missing)
                    current["benchmarks"][1].erase(key);
                else
                    current["benchmarks"][1][key] =
                        current["benchmarks"][1][key].get<double>() + 1;
                const auto item = compare(old, current).document["cases"][0];
                EXPECT_EQ(item["status"], "unavailable") << key;
                EXPECT_NE(item["reason"].get<std::string>().find(key),
                          std::string::npos);
            }
    }
}

TEST(BenchComparison, OneConditionIdentityChangeLeavesOtherEighteenCasesUsable)
{
    const auto old = expanded_matrix();
    for (const bool missing : {false, true})
    {
        auto current = old;
        auto& changed = current["benchmarks"].back();
        if (missing)
            changed.erase("gpu_workload_brightness");
        else
            changed["gpu_workload_brightness"] = 123;
        const auto cases = compare(old, current).document["cases"];
        const auto available =
            std::count_if(cases.begin(), cases.end(), [](const Json& item)
                          { return item["status"] == "available"; });
        EXPECT_EQ(available, 18);
    }
}

TEST(BenchComparison, NewConditionsRetainLegacyFixtureReplayProbeAndCountChecks)
{
    const auto old = condition_report(msc::bench::RenderCondition::resolution);
    for (const auto* key :
         {"msc_fixture", "msc_fixture_seed_decimal", "msc_replay",
          "msc_gpu_settings", "gpu_pass_timer", "gl_renderer"})
    {
        auto current = old;
        current["context"][key] = "changed";
        EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                  "unavailable");
    }
    for (const auto* key :
         {"width_pixels", "height_pixels", "ray_count", "submitted_stars",
          "above_horizon_stars", "magnitude_eligible_stars",
          "geometric_candidate_estimate_stars", "exposure_seconds",
          "frames_per_batch", "gpu_workload_version",
          "warmup_frames_before_scheduling", "gpu_shader_variant",
          "gpu_pass_probe_version", "gpu_timestamp_markers_per_batch"})
    {
        auto current = old;
        current["benchmarks"][1].erase(key);
        EXPECT_EQ(compare(old, current).document["cases"][0]["status"],
                  "unavailable")
            << key;
    }
}

namespace
{
    constexpr std::array startup_common_keys{"startup_workload_version",
                                             "startup_kind",
                                             "startup_timing_protocol_version",
                                             "startup_record_count",
                                             "startup_instance_layout_version",
                                             "startup_instance_stride_bytes",
                                             "startup_instance_alignment_bytes",
                                             "startup_enu_offset_bytes",
                                             "startup_magnitude_offset_bytes",
                                             "startup_colour_offset_bytes",
                                             "startup_key_offset_bytes",
                                             "startup_payload_bytes",
                                             "startup_wall_clock_id",
                                             "startup_rehearsals",
                                             "operations_per_batch"};

    void startup_layout(Json& sample, bool packing)
    {
        for (const auto* key : startup_common_keys)
            sample[key] = 1;
        sample["startup_kind"] = packing ? 1 : 2;
        sample["startup_record_count"] = 64;
        sample["startup_instance_stride_bytes"] = 32;
        sample["startup_instance_alignment_bytes"] = 4;
        sample["startup_enu_offset_bytes"] = 0;
        sample["startup_magnitude_offset_bytes"] = 12;
        sample["startup_colour_offset_bytes"] = 16;
        sample["startup_key_offset_bytes"] = 20;
        sample["startup_payload_bytes"] = 64 * 32;
        sample["operations_per_batch"] = packing ? 64 : 1;
    }

    Json startup_report(bool packing)
    {
        auto result = report();
        const std::string family = packing
            ? "cpu/startup/pack_instances"
            : "renderer/startup/instance_buffer_setup";
        for (auto& sample : result["benchmarks"])
        {
            sample["name"] = sample["run_name"] = family + "/64/manual_time";
            startup_layout(sample, packing);
            if (packing)
            {
                sample["startup_packing_version"] = 1;
                sample["startup_thread_clock_id"] = 3;
            }
            else
            {
                sample.erase("cpu_seconds_per_operation");
                sample.erase("elapsed_seconds_per_operation");
                for (const auto* key :
                     {"startup_gl_usage", "startup_completion_method",
                      "startup_queue_drained", "startup_fresh_objects"})
                    sample[key] = 1;
                sample["startup_gl_usage"] = 35044;
                sample["setup_return_seconds_per_setup"] = .002;
                sample["setup_completed_seconds_per_setup"] = .004;
            }
        }
        return result;
    }

    Json startup_matrix()
    {
        auto result = expanded_matrix();
        append_samples(result, startup_report(true));
        append_samples(result, startup_report(false));
        return result;
    }

    void expect_startup_identity(const Json& old, const char* key)
    {
        for (const bool missing : {false, true})
        {
            auto current = old;
            if (missing)
                current["benchmarks"][1].erase(key);
            else
                current["benchmarks"][1][key] =
                    current["benchmarks"][1][key].get<double>() + 1;
            const auto item = compare(old, current).document["cases"][0];
            EXPECT_EQ(item["status"], "unavailable") << key;
            EXPECT_NE(item["reason"].get<std::string>().find(key),
                      std::string::npos);
        }
    }
} // namespace

TEST(BenchComparison, LegacyNineteenRetainAllMetricsWithTwoNewOnlyStartupCases)
{
    const auto old = expanded_matrix();
    const auto current = startup_matrix();
    const auto cases = compare(old, current).document["cases"];
    ASSERT_EQ(cases.size(), 21);
    std::size_t overlap{}, new_only{}, available_metrics{}, added_metrics{};
    for (const auto& item : cases)
    {
        if (item["status"] == "available")
        {
            ++overlap;
            for (const auto& metric : item["metrics"])
            {
                EXPECT_EQ(metric["status"], "available") << item;
                ++available_metrics;
            }
        }
        else
        {
            ++new_only;
            EXPECT_EQ(item["reason"], "new only: baseline case missing");
            added_metrics += item["metrics"].size();
        }
    }
    EXPECT_EQ(overlap, 19);
    EXPECT_EQ(new_only, 2);
    EXPECT_EQ(available_metrics, 53);
    EXPECT_EQ(added_metrics, 6);
    const auto matched = compare(current, current).document["cases"];
    for (const auto& item : matched)
        EXPECT_EQ(item["status"], "available") << item;
}

TEST(BenchComparison,
     StartupRequiresEachLayoutClockProtocolAndOperationIdentity)
{
    for (const bool packing : {false, true})
    {
        const auto old = startup_report(packing);
        for (const auto* key : startup_common_keys)
            expect_startup_identity(old, key);
        if (packing)
            for (const auto* key :
                 {"startup_packing_version", "startup_thread_clock_id"})
                expect_startup_identity(old, key);
        else
            for (const auto* key :
                 {"startup_gl_usage", "startup_completion_method",
                  "startup_queue_drained", "startup_fresh_objects"})
                expect_startup_identity(old, key);
    }
}

TEST(BenchComparison,
     ChangedStartupClockOrLayoutLeavesOtherTwentyCasesAvailable)
{
    const auto old = startup_matrix();
    for (const auto* key :
         {"startup_wall_clock_id", "startup_instance_stride_bytes",
          "startup_thread_clock_id", "startup_timing_protocol_version"})
    {
        auto current = old;
        for (auto& sample : current["benchmarks"])
            if (sample["run_name"].get<std::string>().starts_with(
                    "cpu/startup/"))
                sample[key] = sample[key].get<double>() + 1;
        const auto cases = compare(old, current).document["cases"];
        EXPECT_EQ(std::count_if(cases.begin(), cases.end(), [](const Json& item)
                                { return item["status"] == "available"; }),
                  20)
            << key;
    }
}

TEST(BenchComparison, GlProviderChangesInvalidateRendererSetupButNotCpuPacking)
{
    for (const auto* key : {"gpu_backend", "gl_vendor", "gl_renderer",
                            "gl_version", "glsl_version", "glfw_version"})
        for (const bool packing : {false, true})
        {
            const auto old = startup_report(packing);
            auto current = old;
            current["context"][key] = "different provider";
            const auto item = compare(old, current).document["cases"][0];
            EXPECT_EQ(item["status"], packing ? "available" : "unavailable")
                << key;
        }
}

TEST(BenchComparison,
     StartupDoesNotAcquireReplayShaderOrGpuTimestampRequirements)
{
    for (const bool packing : {false, true})
    {
        auto old = startup_report(packing);
        for (const auto* key :
             {"gpu_timestamp_counter_bits", "gpu_pass_timer", "gpu_timer",
              "msc_replay", "msc_gpu_settings", "gpu_kernel_timer"})
            old["context"].erase(key);
        const auto item = compare(old, old).document["cases"][0];
        EXPECT_EQ(item["status"], "available");
        ASSERT_EQ(item["metrics"].size(), packing ? 4 : 2);
        for (const auto& metric : item["metrics"])
            if (!packing)
            {
                EXPECT_EQ(metric["unit"], "seconds_per_setup");
            }
    }
}

TEST(BenchComparison, ZeroPackingCpuIsRetainedButItsReciprocalIsUnavailable)
{
    const auto old = startup_report(true);
    auto current = old;
    for (auto& sample : current["benchmarks"])
        sample["cpu_seconds_per_operation"] = 0;
    const auto item = compare(old, current).document["cases"][0];
    EXPECT_EQ(item["status"], "available");
    EXPECT_EQ(item["metrics"][0]["new"], 0);
    EXPECT_EQ(item["metrics"][0]["new_samples"], Json::array({0, 0}));
    EXPECT_EQ(item["metrics"][0]["change_percent"], nullptr);
    EXPECT_EQ(item["metrics"][1]["new"], nullptr);
    EXPECT_EQ(item["metrics"][1]["status"], "unavailable");
    EXPECT_EQ(item["metrics"][2]["status"], "available");
}

TEST(BenchComparison, StartupMissingInvalidMetricsAndTypedCountersAreHandled)
{
    for (const bool packing : {false, true})
    {
        const auto old = startup_report(packing);
        const auto* key = packing ? "cpu_seconds_per_operation"
                                  : "setup_completed_seconds_per_setup";
        for (const Json& invalid : {Json{}, Json(-1), Json("bad")})
        {
            auto current = old;
            current["benchmarks"][1][key] = invalid;
            if (invalid.is_string())
            {
                EXPECT_THROW((void)compare(old, current), std::runtime_error);
            }
            else
            {
                EXPECT_EQ(compare(old, current)
                              .document["cases"][0]["metrics"][packing ? 0 : 1]
                                       ["status"],
                          "unavailable");
            }
        }
        auto current = old;
        current["benchmarks"][1].erase(key);
        EXPECT_EQ(
            compare(old, current)
                .document["cases"][0]["metrics"][packing ? 0 : 1]["status"],
            "unavailable");
        for (const auto* counter : {"startup_wall_clock_id", "raw_operations",
                                    "raw_packing_wall_total_seconds",
                                    "raw_setup_completed_total_seconds"})
        {
            current = old;
            current["benchmarks"][1][counter] = "bad";
            EXPECT_THROW((void)compare(old, current), std::runtime_error)
                << counter;
        }
    }
}

TEST(BenchComparison, StartupRejectsIdenticalMalformedNumericIdentities)
{
    for (const bool packing : {false, true})
        for (const Json& value : {Json(-1), Json(1.5)})
        {
            auto current = startup_report(packing);
            for (auto& sample : current["benchmarks"])
                sample["startup_instance_stride_bytes"] = value;
            const auto item = compare(current, current).document["cases"][0];
            EXPECT_EQ(item["status"], "unavailable");
            EXPECT_NE(item["reason"].get<std::string>().find(
                          "invalid numeric startup identity"),
                      std::string::npos);
        }
}

TEST(BenchComparison, StartupDifferentCountsNeverCompareAgainstEachOther)
{
    for (const bool packing : {false, true})
    {
        const auto old = startup_report(packing);
        auto current = old;
        for (auto& sample : current["benchmarks"])
        {
            const auto name = sample["run_name"].get<std::string>();
            sample["name"] = sample["run_name"] =
                name.substr(0, name.find("/64/")) + "/128/manual_time";
            sample["startup_record_count"] = 128;
            sample["startup_payload_bytes"] = 128 * 32;
        }
        const auto cases = compare(old, current).document["cases"];
        ASSERT_EQ(cases.size(), 2);
        for (const auto& item : cases)
            EXPECT_EQ(item["status"], "unavailable");
    }
}

TEST(BenchComparison, SetupRetainsZeroReturnButRejectsZeroOrReversedCompletion)
{
    const auto old = startup_report(false);
    for (const double completed : {.004, 0.0, -.001})
    {
        auto current = old;
        for (auto& sample : current["benchmarks"])
        {
            sample["setup_return_seconds_per_setup"] = 0;
            sample["setup_completed_seconds_per_setup"] = completed;
        }
        const auto item = compare(old, current).document["cases"][0];
        EXPECT_EQ(item["metrics"][0]["new"], completed > 0 ? Json(0) : Json{});
        EXPECT_EQ(item["metrics"][1]["status"],
                  completed > 0 ? "available" : "unavailable");
    }
    auto current = old;
    current["benchmarks"][1]["setup_return_seconds_per_setup"] = .005;
    const auto item = compare(old, current).document["cases"][0];
    for (const auto& metric : item["metrics"])
        EXPECT_EQ(metric["status"], "unavailable");
}

namespace
{
    constexpr std::array lighting_keys{"gpu_light_definition_version",
                                       "gpu_light_workload_version",
                                       "gpu_light_measurement_version",
                                       "gpu_light_validation_version",
                                       "gpu_light_output_components",
                                       "gpu_light_reference_samples",
                                       "gpu_light_full_scan_components",
                                       "gpu_light_fixture_version",
                                       "gpu_light_settings_version",
                                       "gpu_light_frame_version",
                                       "gpu_light_fixed_time_seconds",
                                       "gpu_light_exposure_seconds",
                                       "gpu_light_brightness",
                                       "gpu_light_twinkle_strength",
                                       "gpu_light_twinkle_zenith_fraction",
                                       "gpu_light_twinkle_colour_delay",
                                       "gpu_light_numerical_profile_version",
                                       "gpu_light_pow_qualification_version",
                                       "gpu_light_correctness_qualified"};
    constexpr std::array lighting_names{"magnitude_to_flux", "perceived_colour",
                                        "vertex_light"};
    constexpr std::array lighting_flags{
        "gpu_magnitude_to_flux", "gpu_perceived_colour", "gpu_vertex_light"};

    Json lighting_report(std::size_t kind)
    {
        auto result = kernel_report(lighting_names[kind]);
        for (auto& sample : result["benchmarks"])
        {
            for (const auto* key : lighting_keys)
                sample[key] = 1;
            sample[lighting_flags[kind]] = 1;
            sample["gpu_kernel_kind"] = 5 + kind;
            sample["gpu_kernel_batch_dispatches"] = 16;
            sample["operations_per_batch"] =
                sample["gpu_kernel_evaluations_per_batch"] = 16 * 64;
            sample["submitted_stars"] = sample["gpu_light_reference_samples"] =
                64;
            const auto components = kind == 0 ? 1 : 3;
            sample["gpu_light_output_components"] = components;
            sample["gpu_light_full_scan_components"] = 64 * components;
            sample["gpu_light_fixed_time_seconds"] = 17.125;
            sample["gpu_light_exposure_seconds"] = 1.0 / 30;
            sample["gpu_light_brightness"] = 14;
            sample["gpu_light_twinkle_strength"] = .25;
            sample["gpu_light_twinkle_zenith_fraction"] = .35;
            sample["gpu_light_twinkle_colour_delay"] = .012;
            sample["width_pixels"] = 1280;
            sample["height_pixels"] = 720;
        }
        return result;
    }

    void expect_lighting_identity(const Json& old, const char* key)
    {
        for (const bool missing : {false, true})
        {
            auto current = old;
            if (missing)
                current["benchmarks"][1].erase(key);
            else
                current["benchmarks"][1][key] =
                    current["benchmarks"][1][key].get<double>() + 1;
            const auto item = compare(old, current).document["cases"][0];
            EXPECT_EQ(item["status"], "unavailable") << key;
            EXPECT_NE(item["reason"].get<std::string>().find(key),
                      std::string::npos)
                << item;
        }
    }

    Json lighting_matrix()
    {
        auto result = startup_matrix();
        for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
            append_samples(result, lighting_report(kind));
        return result;
    }
} // namespace

TEST(BenchComparison,
     LightingRequiresEveryDefinitionWorkloadMeasurementAndValidationIdentity)
{
    for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
    {
        const auto old = lighting_report(kind);
        ASSERT_EQ(compare(old, old).document["cases"][0]["status"],
                  "available");
        for (const auto* key : lighting_keys)
            expect_lighting_identity(old, key);
        for (const auto* key :
             {"gpu_kernel_kind", "gpu_kernel_version",
              "gpu_kernel_batch_dispatches", "submitted_stars",
              "operations_per_batch", "gpu_kernel_evaluations_per_batch",
              "width_pixels", "height_pixels", lighting_flags[kind]})
            expect_lighting_identity(old, key);
    }
}

TEST(BenchComparison,
     MatchingButInvalidLightingKindsFlagsAndFixedContractsAreRejected)
{
    for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
        for (const auto* key : {"gpu_kernel_kind",
                                "gpu_kernel_version",
                                "gpu_kernel_batch_dispatches",
                                "submitted_stars",
                                "operations_per_batch",
                                "gpu_kernel_evaluations_per_batch",
                                "gpu_light_definition_version",
                                "gpu_light_workload_version",
                                "gpu_light_measurement_version",
                                "gpu_light_validation_version",
                                "gpu_light_output_components",
                                "gpu_light_reference_samples",
                                "gpu_light_full_scan_components",
                                "gpu_light_fixture_version",
                                "gpu_light_settings_version",
                                "gpu_light_frame_version",
                                "gpu_light_fixed_time_seconds",
                                "gpu_light_exposure_seconds",
                                "gpu_light_numerical_profile_version",
                                "gpu_light_pow_qualification_version",
                                "gpu_light_correctness_qualified",
                                lighting_flags[kind]})
        {
            auto invalid = lighting_report(kind);
            for (auto& sample : invalid["benchmarks"])
                sample[key] = sample[key].get<double>() + 1;
            const auto item = compare(invalid, invalid).document["cases"][0];
            EXPECT_EQ(item["status"], "unavailable") << key;
            EXPECT_NE(item["reason"].get<std::string>().find(key),
                      std::string::npos)
                << item;
        }
}

TEST(BenchComparison, LightingRejectsWrongFamilyFlagsAndNonnumericSettings)
{
    for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
    {
        auto wrong_flag = lighting_report(kind);
        for (auto& sample : wrong_flag["benchmarks"])
            sample[lighting_flags[(kind + 1) % lighting_names.size()]] = 1;
        EXPECT_EQ(
            compare(wrong_flag, wrong_flag).document["cases"][0]["status"],
            "unavailable");
        auto invalid = lighting_report(kind);
        for (auto& sample : invalid["benchmarks"])
            sample["gpu_light_brightness"] = "14";
        EXPECT_THROW((void)compare(invalid, invalid), std::runtime_error);
    }
}

TEST(BenchComparison,
     LegacyTwentyOneKeepEveryOverlapAndThreeLightingCasesAreNewOnly)
{
    const auto old = startup_matrix();
    const auto current = lighting_matrix();
    const auto cases = compare(old, current).document["cases"];
    ASSERT_EQ(cases.size(), 24);
    std::size_t overlap{}, new_only{}, available_metrics{}, added_metrics{};
    for (const auto& item : cases)
    {
        if (item["status"] == "available")
        {
            ++overlap;
            for (const auto& metric : item["metrics"])
            {
                EXPECT_EQ(metric["status"], "available") << item;
                ++available_metrics;
            }
        }
        else
        {
            ++new_only;
            EXPECT_EQ(item["reason"], "new only: baseline case missing");
            added_metrics += item["metrics"].size();
        }
    }
    EXPECT_EQ(overlap, 21);
    EXPECT_EQ(new_only, 3);
    EXPECT_EQ(available_metrics, 59);
    EXPECT_EQ(added_metrics, 6);
    for (const auto& item : compare(current, current).document["cases"])
    {
        EXPECT_EQ(item["status"], "available") << item;
        for (const auto& metric : item["metrics"])
            EXPECT_EQ(metric["status"], "available") << item;
    }
}

TEST(BenchComparison,
     LightingAllowsImplementationFingerprintsAndRetainsOtherTwentyOneRows)
{
    const auto old = lighting_matrix();
    auto current = old;
    for (const auto* key : {"msc_git_revision", "msc_source_inputs_sha256",
                            "msc_build_inputs_sha256"})
    {
        current["context"][key] = "new implementation";
        for (auto& sample : current["benchmarks"])
            sample[key] = "new implementation";
    }
    for (const auto& item : compare(old, current).document["cases"])
        EXPECT_EQ(item["status"], "available") << item;
    for (auto& sample : current["benchmarks"])
        if (sample.contains("gpu_light_definition_version"))
            sample["gpu_light_definition_version"] = 2;
    const auto cases = compare(old, current).document["cases"];
    EXPECT_EQ(std::count_if(cases.begin(), cases.end(), [](const Json& item)
                            { return item["status"] == "available"; }),
              21);
}

TEST(BenchComparison, LightingContextRequiresFixtureSettingsTimerAndProvider)
{
    for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
        for (const auto* key :
             {"msc_fixture", "msc_fixture_seed_decimal", "gpu_kernel_settings",
              "gpu_kernel_timer", "gpu_timestamp_counter_bits", "gl_renderer"})
            for (const bool missing : {true, false})
            {
                auto current = lighting_report(kind);
                if (missing)
                    current["context"].erase(key);
                else
                    current["context"][key] = "changed";
                const auto item = compare(lighting_report(kind), current)
                                      .document["cases"][0];
                EXPECT_EQ(item["status"], "unavailable") << key;
                EXPECT_NE(item["reason"].get<std::string>().find(key),
                          std::string::npos);
            }
}

TEST(BenchComparison, LightingSampleCapAndEvaluationTotalsFollowTheNativeCount)
{
    for (std::size_t kind = 0; kind < lighting_names.size(); ++kind)
    {
        auto current = lighting_report(kind);
        for (auto& sample : current["benchmarks"])
        {
            sample["run_name"] = sample["name"] = std::string{"gpu/kernel/"} +
                lighting_names[kind] + "/1024/manual_time";
            sample["submitted_stars"] = 1024;
            sample["operations_per_batch"] =
                sample["gpu_kernel_evaluations_per_batch"] = 16 * 1024;
            sample["gpu_light_reference_samples"] = 256;
            sample["gpu_light_full_scan_components"] =
                1024 * (kind == 0 ? 1 : 3);
        }
        EXPECT_EQ(compare(current, current).document["cases"][0]["status"],
                  "available");
        for (auto& sample : current["benchmarks"])
            sample["run_name"] = sample["name"] = std::string{"gpu/kernel/"} +
                lighting_names[kind] + "/64/manual_time";
        const auto item = compare(current, current).document["cases"][0];
        EXPECT_EQ(item["status"], "unavailable");
        EXPECT_NE(item["reason"].get<std::string>().find("submitted_stars"),
                  std::string::npos);
    }
}

TEST(BenchComparison, LegacyTwentyFourRetainSixtyFiveMetricsWithOwnedAddition)
{
    const auto old = lighting_matrix();
    auto current = old;
    current["benchmarks"].push_back(
        {{"name", "owned/star_replay/1000000/iterations:1/manual_time"},
         {"run_name", "owned/star_replay/1000000/iterations:1/manual_time"},
         {"run_type", "iteration"},
         {"repetitions", 1},
         {"repetition_index", 0},
         {"iterations", 1},
         {"threads", 1},
         {"owned_selection_wall_seconds", .1}});
    const auto cases = compare(old, current).document["cases"];
    ASSERT_EQ(cases.size(), 25);
    std::size_t overlaps{}, metrics{}, additions{};
    for (const auto& item : cases)
        if (item["status"] == "available")
        {
            ++overlaps;
            metrics += static_cast<std::size_t>(std::ranges::count_if(
                item["metrics"], [](const Json& metric)
                { return metric["status"] == "available"; }));
        }
        else
        {
            ++additions;
            EXPECT_EQ(item["reason"], "new only: baseline case missing");
            for (const auto& metric : item["metrics"])
                EXPECT_TRUE(metric["old"].is_null());
        }
    EXPECT_EQ(overlaps, 24);
    EXPECT_EQ(metrics, 65);
    EXPECT_EQ(additions, 1);
}
