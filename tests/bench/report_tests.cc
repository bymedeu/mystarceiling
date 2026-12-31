#include "bench/gpu.hh"
#include "bench/report.hh"

#include <benchmark/counter.h>
#include <benchmark/reporter.h>
#include <benchmark/statistics.h>
#include <benchmark/types.h>
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    benchmark::BenchmarkReporter::Run sample()
    {
        benchmark::BenchmarkReporter::Run run;
        run.run_name.function_name = "cpu/example";
        run.family_index = 0;
        run.per_family_instance_index = 0;
        run.repetition_index = 0;
        run.repetitions = 2;
        run.iterations = 7;
        run.threads = 1;
        run.time_unit = benchmark::kSecond;
        run.real_accumulated_time = 14;
        run.cpu_accumulated_time = 7;
        run.counters["operations_per_batch"] = 4;
        return run;
    }

    benchmark::BenchmarkReporter::Run startup_sample(bool packing,
                                                     int count = 64)
    {
        auto run = sample();
        run.run_name.function_name = packing
            ? "cpu/startup/pack_instances"
            : "renderer/startup/instance_buffer_setup";
        run.run_name.args = std::to_string(count);
        run.run_name.time_type = "manual_time";
        const auto operations = static_cast<double>(count * run.iterations);
        run.counters["operations_per_batch"] = packing ? count : 1;
        run.counters["raw_operations"] =
            packing ? operations : static_cast<double>(run.iterations);
        if (packing)
        {
            run.counters["raw_packing_thread_cpu_total_seconds"] =
                operations * 50e-9;
            run.counters["raw_packing_wall_total_seconds"] =
                operations * 100e-9;
        }
        else
        {
            run.counters["raw_setups"] = static_cast<double>(run.iterations);
            run.counters["raw_setup_return_total_seconds"] = .014;
            run.counters["raw_setup_completed_total_seconds"] = .028;
        }
        return run;
    }

    std::string plain_console(const msc::bench::Report& report)
    {
        return std::regex_replace(report.console({}, 240),
                                  std::regex{"\033\\[[0-9;]*m"}, "");
    }

} // namespace

TEST(BenchReport, RetainsRawTotalsAndEveryRepetitionWithNormalizedMeans)
{
    msc::bench::Report report;
    auto first = sample();
    auto second = sample();
    second.repetition_index = 1;
    second.iterations = 9;
    first.report_label = "quote\" newline\n";
    report.ReportRuns({first, second});
    const auto json = report.json();
    EXPECT_NE(json.find("\"iterations\": 7"), std::string::npos);
    EXPECT_NE(json.find("\"iterations\": 9"), std::string::npos);
    EXPECT_NE(json.find("\"raw_iterations\""), std::string::npos);
    EXPECT_NE(json.find("\"raw_reported_elapsed_total_seconds\""),
              std::string::npos);
    EXPECT_NE(json.find("\"raw_native_cpu_total_seconds\""), std::string::npos);
    EXPECT_NE(json.find("\"cpu_seconds_per_operation\""), std::string::npos);
    EXPECT_NE(json.find("quote\\\" newline\\n"), std::string::npos);
    EXPECT_FALSE(report.failed());
    EXPECT_NE(report.console().find("cpu/example"), std::string::npos);
}

TEST(BenchReport, ExplicitUnavailableIsFailedAndHasNoInventedDuration)
{
    auto run = sample();
    run.skipped = benchmark::internal::SkippedWithError;
    run.skip_message = "GPU unavailable";
    run.real_accumulated_time = 0;
    run.cpu_accumulated_time = 0;
    msc::bench::Report report;
    report.ReportRuns({run});
    EXPECT_TRUE(report.failed());
    const auto json = report.json();
    EXPECT_NE(json.find("GPU unavailable"), std::string::npos);
    EXPECT_NE(json.find("\"error_occurred\": true"), std::string::npos);
    EXPECT_NE(json.find("\"real_time\": null"), std::string::npos);
    EXPECT_NE(json.find("\"cpu_time\": null"), std::string::npos);
    EXPECT_EQ(json.find("\"raw_reported_elapsed_total_seconds\""),
              std::string::npos);
}

TEST(BenchReport, RawTotalsAreNotPresentedAsAggregateMeasurements)
{
    auto run = sample();
    run.run_type = benchmark::BenchmarkReporter::Run::RT_Aggregate;
    run.aggregate_name = "mean";
    run.counters["raw_frames"] = 42;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto json = report.json();
    EXPECT_EQ(json.find("raw_frames"), std::string::npos);
    EXPECT_EQ(json.find("raw_iterations"), std::string::npos);
}

TEST(BenchReport, ErrorNullabilityDoesNotAlterFollowingValidRepetition)
{
    auto failed = sample();
    failed.skipped = benchmark::internal::SkippedWithError;
    failed.skip_message = "GPU unavailable";
    msc::bench::Report report;
    report.ReportRuns({failed, sample()});
    const auto json = nlohmann::json::parse(report.json());
    const auto& rows = json.at("benchmarks");
    ASSERT_EQ(rows.size(), 2);
    EXPECT_TRUE(rows[0].at("real_time").is_null());
    EXPECT_TRUE(rows[0].at("cpu_time").is_null());
    EXPECT_EQ(rows[1].at("real_time"), 2.0);
    EXPECT_EQ(rows[1].at("cpu_time"), 1.0);
}

TEST(BenchReport, RepeatedSerializationHasNoContextRegistrationSideEffects)
{
    msc::bench::Report report;
    report.ReportRuns({sample()});
    const auto first = report.json();
    const auto second = report.json();
    EXPECT_NE(first.find("cpu/example"), std::string::npos);
    EXPECT_NE(second.find("cpu/example"), std::string::npos);
    EXPECT_FALSE(report.failed());
}

namespace
{
    benchmark::BenchmarkReporter::Run nanosecond_sample(double cpu,
                                                        int iterations = 1)
    {
        auto run = sample();
        run.iterations = iterations;
        run.cpu_accumulated_time = cpu * 4 * iterations * 1e-9;
        run.real_accumulated_time = run.cpu_accumulated_time * 2;
        return run;
    }

    std::vector<std::string> cells(const std::string& console,
                                   const std::string& name = "cpu/example")
    {
        const auto found = console.find("\n  " + name);
        if (found == std::string::npos)
            return {};
        const auto start = found + 1;
        std::istringstream row{
            console.substr(start, console.find('\n', start) - start)};
        std::vector<std::string> result;
        for (std::string cell; std::getline(row, cell, '|');)
        {
            const auto first = cell.find_first_not_of(' ');
            const auto last = cell.find_last_not_of(' ');
            result.push_back(first == std::string::npos
                                 ? ""
                                 : cell.substr(first, last - first + 1));
        }
        return result;
    }
} // namespace

TEST(BenchReport, CpuUnitsIgnoreNativeDisplayUnitAndSingleResultHasNoVariation)
{
    auto run = nanosecond_sample(12.5, 7);
    run.time_unit = benchmark::kMillisecond;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto console = plain_console(report);
    const auto row = cells(console);
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "12.500");
    EXPECT_EQ(row[2], "25.000");
    EXPECT_EQ(row[3], "80 000 000.000");
    EXPECT_EQ(row[4], "40 000 000.000");
    EXPECT_EQ(row[5], "--");
    EXPECT_EQ(row[6], "--");
    EXPECT_NE(console.find("CPU time CV %"), std::string::npos);
    EXPECT_NE(console.find("Elapsed time CV %"), std::string::npos);
    EXPECT_EQ(console.find("M ops/s"), std::string::npos);
    EXPECT_EQ(console.find("Repetitions:"), std::string::npos);
    EXPECT_EQ(console.find("-- ="), std::string::npos);
    EXPECT_EQ(console.find("Medians"), std::string::npos);
}

TEST(BenchReport, SummarizesNormalizedRepetitionsWithoutWeightingOrAggregates)
{
    auto aggregate = nanosecond_sample(99999);
    aggregate.run_type = benchmark::BenchmarkReporter::Run::RT_Aggregate;
    aggregate.aggregate_name = "cv";
    aggregate.aggregate_unit = benchmark::kPercentage;
    msc::bench::Report report;
    report.ReportRuns({nanosecond_sample(11, 5), nanosecond_sample(1),
                       nanosecond_sample(3, 100), aggregate});
    const auto console = plain_console(report);
    const auto row = cells(console);
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "3.000");
    EXPECT_EQ(row[2], "6.000");
    // Rates and durations have independent medians; CV uses {11, 1, 3}.
    EXPECT_EQ(row[3], "333 333 333.333");
    EXPECT_EQ(row[4], "166 666 666.667");
    EXPECT_EQ(row[5], "105.830");
    EXPECT_EQ(row[6], "105.830");
    EXPECT_NE(console.find("cpu/example"), std::string::npos);
    EXPECT_EQ(console.find("across repetitions"), std::string::npos);
    EXPECT_NE(report.json().find("\"aggregate_name\": \"cv\""),
              std::string::npos);
}

TEST(BenchReport, PartialFailureRemainsVisibleAndDoesNotContaminateTimings)
{
    auto error = nanosecond_sample(0);
    error.skipped = benchmark::internal::SkippedWithError;
    error.skip_message = "timestamp unavailable";
    error.repetition_index = 1;
    msc::bench::Report report;
    report.ReportRuns({nanosecond_sample(1), error, nanosecond_sample(3)});
    const auto console = plain_console(report);
    const auto row = cells(console);
    ASSERT_EQ(row.size(), 7);
    EXPECT_NE(row[0].find("PARTIAL ERROR; 2/3 repetitions passed"),
              std::string::npos);
    for (std::size_t i = 1; i < row.size(); ++i)
        EXPECT_EQ(row[i], "--");
    EXPECT_EQ(console.find("FAILED: 2/3 measured repetitions passed"),
              std::string::npos);
    EXPECT_EQ(console.find("all 3 measured repetitions passed"),
              std::string::npos);
    EXPECT_NE(console.find("repetition 2: timestamp unavailable"),
              std::string::npos);
    EXPECT_NE(report.diagnostics().find("timestamp unavailable"),
              std::string::npos);
    EXPECT_NE(report.diagnostics().find("FAILED: 2/3"), std::string::npos);
    EXPECT_NE(report.console().find("\033[31mERROR"), std::string::npos);
    EXPECT_EQ(report.diagnostics().find("\033["), std::string::npos);
    EXPECT_TRUE(report.failed());
}

TEST(BenchReport, AllFailedAndSkippedCasesHaveUnavailableTimings)
{
    auto error = nanosecond_sample(0);
    error.skipped = benchmark::internal::SkippedWithMessage;
    error.skip_message = "unsupported";
    msc::bench::Report report;
    report.ReportRuns({error});
    const auto console = plain_console(report);
    const auto row = cells(console);
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "--");
    EXPECT_EQ(row[2], "--");
    EXPECT_NE(row[0].find("ERROR; 0/1 repetitions passed"), std::string::npos);
    EXPECT_NE(console.find("SKIPPED"), std::string::npos);
    EXPECT_NE(report.diagnostics().find("unsupported"), std::string::npos);
    EXPECT_TRUE(report.failed());
}

TEST(BenchReport, GpuUsesExplicitFrameCountersAndNeverNativeBatchOrCpuTimes)
{
    auto run = sample();
    run.run_name.function_name = "gpu/example/256";
    run.run_name.time_type = "manual_time";
    run.time_unit = benchmark::kMicrosecond;
    run.real_accumulated_time = 16000;
    run.cpu_accumulated_time = 9999;
    run.counters["gpu_seconds_per_frame"] = 0.0025;
    run.counters["cpu_submission_seconds_per_frame"] = 0.00012;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto console = plain_console(report);
    const auto row = cells(console, "gpu/example");
    ASSERT_EQ(row.size(), 3);
    EXPECT_EQ(row[1], "2.500");
    EXPECT_EQ(row[2], "120.000");
    EXPECT_NE(console.find("Total render (ms/frame)"), std::string::npos);
    EXPECT_NE(console.find("CPU submission (us/frame)"), std::string::npos);
    EXPECT_EQ(console.find("CPU ns/op"), std::string::npos);
}

TEST(BenchReport, MissingMetricsAndUnknownCasesHaveHonestFallbacks)
{
    auto run = sample();
    run.counters.clear();
    auto unknown = run;
    unknown.run_name.function_name = "synthetic/example";
    msc::bench::Report report;
    report.ReportRuns({run, unknown});
    const auto console = plain_console(report);
    EXPECT_NE(console.find("unavailable"), std::string::npos);
    EXPECT_NE(console.find("Other workloads"), std::string::npos);
    EXPECT_NE(console.find("synthetic/example"), std::string::npos);
    EXPECT_EQ(cells(console, "synthetic/example")[1], "--");
    EXPECT_EQ(console.find("250000000"), std::string::npos);
}

TEST(BenchReport, InterleavedGpuRepetitionsUseFrameCounterMedians)
{
    auto first = sample();
    first.run_name.function_name = "gpu/example";
    first.counters["gpu_seconds_per_frame"] = 0.001;
    first.counters["cpu_submission_seconds_per_frame"] = 0.00001;
    auto second = first;
    second.counters["gpu_seconds_per_frame"] = 0.003;
    second.counters["cpu_submission_seconds_per_frame"] = 0.00003;
    msc::bench::Report report;
    report.ReportRuns({first, sample()});
    report.ReportRuns({second});
    const auto console = plain_console(report);
    const auto row = cells(console, "gpu/example");
    ASSERT_EQ(row.size(), 5);
    EXPECT_EQ(row[1], "2.000");
    EXPECT_EQ(row[2], "20.000");
    EXPECT_EQ(row[3], "70.711");
    EXPECT_EQ(row[4], "70.711");
    EXPECT_EQ(console.find("across repetitions"), std::string::npos);
    EXPECT_NE(console.find("Other workloads"), std::string::npos);
    EXPECT_EQ(console.find("Normal rendering"), std::string::npos);
}

TEST(BenchReport, FormattingIsCompactAndDoesNotMutateDetailedJson)
{
    auto run = sample();
    run.run_name.function_name = "gpu/example";
    run.report_label = "full explanatory label";
    run.counters["raw_frames"] = 123;
    const msc::bench::Metadata metadata{
        {"msc_build_type", "Release"},
        {"msc_compiler", "GCC test"},
        {"msc_cpu_model", "Test CPU"},
        {"msc_source_inputs_sha256", "private-long-fingerprint"},
        {"msc_invocation_arg_1", "private-argument"},
        {"gl_renderer", "Test GPU"}};
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto before = report.json();
    const auto console = report.console(metadata);
    const auto after = report.json();
    EXPECT_NE(console.find("\033["), std::string::npos);
    EXPECT_NE(console.find("Build: Release\n"), std::string::npos);
    EXPECT_NE(console.find("Compiler: GCC test\n"), std::string::npos);
    EXPECT_NE(console.find("CPU: Test CPU\n"), std::string::npos);
    EXPECT_NE(console.find("GPU: Test GPU\n"), std::string::npos);
    EXPECT_NE(console.find("msc_bench legend"), std::string::npos);
    for (const auto* detail :
         {"raw_", "explanatory", "private-", "msc_source_"})
        EXPECT_EQ(console.find(detail), std::string::npos) << detail;
    EXPECT_LT(console.size(), 1000);
    EXPECT_EQ(after.find("\033["), std::string::npos);
    // Compare run data independently of volatile serialization metadata.
    EXPECT_EQ(nlohmann::json::parse(before).at("benchmarks"),
              nlohmann::json::parse(after).at("benchmarks"));
    EXPECT_NE(after.find("raw_frames"), std::string::npos);
    EXPECT_NE(after.find("full explanatory label"), std::string::npos);
    EXPECT_NE(report.console().find("\033["), std::string::npos);
}

TEST(BenchReport, CpuOnlyConsoleExplicitlyReportsGpuNotUsed)
{
    msc::bench::Report report;
    report.ReportRuns({sample()});
    const auto console = report.console({{"msc_cpu_model", "Synthetic CPU"}});
    EXPECT_NE(console.find("CPU: Synthetic CPU\n"), std::string::npos);
    EXPECT_NE(console.find("GPU: not used\n"), std::string::npos);
    EXPECT_NE(console.find("Build: unavailable\n"), std::string::npos);
    EXPECT_NE(console.find("Compiler: unavailable\n"), std::string::npos);
}

TEST(BenchReport, MissingOrFailedIdentityDoesNotInventHardware)
{
    auto run = sample();
    run.run_name.function_name = "gpu/example";
    run.skipped = benchmark::internal::SkippedWithError;
    run.skip_message = "Context initialization failed";
    msc::bench::Report report;
    report.ReportRuns({run});
    const std::vector<msc::bench::Metadata> trials{
        {},
        {{"msc_cpu_model", ""}, {"gl_renderer", ""}},
        {{"msc_cpu_model", "unavailable: model lookup failed"},
         {"gpu_status", "failed_or_unavailable; see case error_message"}}};
    for (const auto& metadata : trials)
    {
        const auto console = report.console(metadata);
        EXPECT_NE(console.find("CPU: unavailable"), std::string::npos);
        EXPECT_NE(console.find("GPU: unavailable\n"), std::string::npos);
        EXPECT_EQ(console.find("GPU: not used"), std::string::npos);
        EXPECT_NE(console.find(run.skip_message), std::string::npos);
    }
}

TEST(BenchReport, EmptyRunsAndFormattingDiagnosticsAreExplicit)
{
    msc::bench::Report report;
    EXPECT_NE(report.console().find("No measurements"), std::string::npos);
    EXPECT_NE(report.diagnostics().find("no benchmark measurements"),
              std::string::npos);
    testing::internal::CaptureStderr();
    (void)report.console();
    EXPECT_TRUE(testing::internal::GetCapturedStderr().empty());
}

namespace
{
    benchmark::BenchmarkReporter::Run pass_sample(double full, double stars,
                                                  double display)
    {
        auto run = sample();
        run.run_name.function_name = "gpu/production_render_passes";
        run.run_name.args = "1000000";
        run.run_name.time_type = "manual_time";
        run.counters.clear();
        run.counters["gpu_seconds_per_frame"] = full;
        run.counters["gpu_star_pass_seconds_per_frame"] = stars;
        run.counters["gpu_display_pass_seconds_per_frame"] = display;
        run.counters["raw_gpu_batch_total_seconds"] =
            full * 16 * run.iterations;
        run.counters["raw_gpu_star_pass_total_seconds"] =
            stars * 16 * run.iterations;
        run.counters["raw_gpu_display_pass_total_seconds"] =
            display * 16 * run.iterations;
        run.counters["raw_frames"] = 16 * run.iterations;
        run.counters["frames_per_batch"] = 16;
        run.counters["gpu_pass_probe_version"] = 1;
        run.counters["gpu_timestamp_markers_per_batch"] = 50;
        run.report_label = "GPU production passes probe v1; 50 markers";
        return run;
    }
} // namespace

TEST(BenchReport, PassTableUsesFullStarDisplayWithoutCpuSubmissionClaim)
{
    msc::bench::Report report;
    report.ReportRuns({pass_sample(.004, .002, .001)});
    const auto console = plain_console(report);
    const auto row = cells(console, "Normal render");
    ASSERT_EQ(row.size(), 4) << console;
    EXPECT_EQ(row[1], "4.000");
    EXPECT_EQ(row[2], "2.000");
    EXPECT_EQ(row[3], "1.000");

    EXPECT_NE(console.find("Stage timings"), std::string::npos);
    EXPECT_EQ(console.find("CPU submission"), std::string::npos);
    const auto json = report.json();
    for (const auto* key :
         {"gpu_star_pass_seconds_per_frame",
          "gpu_display_pass_seconds_per_frame",
          "raw_gpu_star_pass_total_seconds",
          "raw_gpu_display_pass_total_seconds", "raw_gpu_batch_total_seconds",
          "raw_frames", "raw_iterations", "gpu_pass_probe_version",
          "gpu_timestamp_markers_per_batch"})
        EXPECT_NE(json.find(key), std::string::npos) << key;
    EXPECT_EQ(json.find("cpu_submission"), std::string::npos);
    EXPECT_FALSE(report.failed());
}

TEST(BenchReport, PassRepetitionsAllowZeroAndDoNotIncludeAggregatesInConsole)
{
    auto aggregate = pass_sample(999, 999, 999);
    aggregate.run_type = benchmark::BenchmarkReporter::Run::RT_Aggregate;
    aggregate.aggregate_name = "mean";
    msc::bench::Report report;
    report.ReportRuns(
        {pass_sample(.004, 0, .001), pass_sample(.002, 0, .003), aggregate});
    const auto console = plain_console(report);
    const auto row = cells(console, "Normal render");
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "3.000");
    EXPECT_EQ(row[2], "0.000");
    EXPECT_EQ(row[3], "2.000");
    EXPECT_EQ(row[4], "47.140");
    EXPECT_EQ(row[5], "--"); // CV is undefined when the mean is zero.
    EXPECT_EQ(row[6], "70.711");

    const auto json = report.json();
    const auto aggregate_start = json.find("\"aggregate_name\"");
    ASSERT_NE(aggregate_start, std::string::npos);
    EXPECT_EQ(json.find("raw_gpu_", aggregate_start), std::string::npos);
}

TEST(BenchReport,
     PassPartialErrorsAndMissingMetricsRemainHonestOnRepeatSerialization)
{
    auto failed = pass_sample(0, 0, 0);
    failed.skipped = benchmark::internal::SkippedWithError;
    failed.skip_message = "GPU timestamp query failed";
    failed.counters.clear();
    auto missing = pass_sample(.003, .001, .001);
    missing.counters.erase("gpu_display_pass_seconds_per_frame");
    msc::bench::Report report;
    report.ReportRuns({pass_sample(.001, 0, 0), failed, missing});
    const auto row = cells(plain_console(report), "Normal render");
    ASSERT_EQ(row.size(), 7);
    EXPECT_NE(row[0].find("PARTIAL ERROR; 2/3 repetitions passed"),
              std::string::npos);
    for (std::size_t i = 1; i < row.size(); ++i)
        EXPECT_EQ(row[i], "--");
    for (int i = 0; i < 2; ++i)
    {
        const auto json = report.json();
        EXPECT_NE(json.find("\"real_time\": null"), std::string::npos);
        EXPECT_NE(json.find("GPU timestamp query failed"), std::string::npos);
        EXPECT_NE(json.find("raw_gpu_star_pass_total_seconds"),
                  std::string::npos);
        EXPECT_EQ(json.find("cpu_submission"), std::string::npos);
    }
    EXPECT_TRUE(report.failed());
}

TEST(BenchReport, PassMissingFieldsAndFailuresDoNotBecomeZeroCost)
{
    auto missing = pass_sample(.001, .001, .001);
    missing.counters.erase("gpu_star_pass_seconds_per_frame");
    msc::bench::Report report;
    report.ReportRuns({missing});
    auto row = cells(plain_console(report), "Normal render");
    EXPECT_EQ(row[2], "--");
    EXPECT_EQ(row.size(), 4);
    auto failed = missing;
    failed.skipped = benchmark::internal::SkippedWithError;
    failed.skip_message = "unsupported";
    msc::bench::Report failed_report;
    failed_report.ReportRuns({failed});
    row = cells(plain_console(failed_report), "Normal render");
    EXPECT_EQ(row[1], "--");
    EXPECT_EQ(row[2], "--");
    EXPECT_EQ(row[3], "--");
    EXPECT_NE(row[0].find("ERROR; 0/1 repetitions passed"), std::string::npos);
}

TEST(BenchReport, MixedBaselineAndPassRowsKeepIndependentMetricsAndLabels)
{
    auto baseline = sample();
    baseline.run_name.function_name = "gpu/production_render/1000000";
    baseline.report_label = "baseline two timestamp queries";
    baseline.counters.clear();
    baseline.counters["gpu_seconds_per_frame"] = .002;
    baseline.counters["cpu_submission_seconds_per_frame"] = .00001;
    msc::bench::Report report;
    report.ReportRuns({baseline, pass_sample(.003, .001, .001)});
    const auto console = plain_console(report);
    const auto baseline_row = cells(console, "gpu/production_render/");
    const auto pass_row = cells(console, "Normal render");
    ASSERT_EQ(baseline_row.size(), 3);
    ASSERT_EQ(pass_row.size(), 4);
    EXPECT_EQ(baseline_row[2], "10.000");
    EXPECT_EQ(pass_row[2], "1.000");
    const auto json = report.json();
    EXPECT_NE(json.find("baseline two timestamp queries"), std::string::npos);
    EXPECT_NE(json.find("GPU production passes probe v1"), std::string::npos);
}

TEST(BenchReport, RatesAreComputedBeforeEvenMedianWithIndependentClockVariation)
{
    auto first = nanosecond_sample(10);
    auto second = nanosecond_sample(30, 100);
    second.real_accumulated_time = 100 * 4 * 100 * 1e-9;
    msc::bench::Report report;
    report.ReportRuns({first, second});
    const auto row = cells(plain_console(report));
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "20.000");
    EXPECT_EQ(row[2], "60.000");
    EXPECT_EQ(row[3], "66 666 666.667"); // Median of {100M, 100M/3}.
    EXPECT_EQ(row[4], "30 000 000.000"); // Median of {50M, 10M}.
    EXPECT_EQ(row[5], "70.711");
    EXPECT_EQ(row[6], "94.281");
    EXPECT_NE(report.json().find("cpu_seconds_per_operation"),
              std::string::npos);
    EXPECT_NE(report.json().find("elapsed_seconds_per_operation"),
              std::string::npos);
}

TEST(BenchReport, InvalidRateSamplesNeverBecomeZeroOrInfiniteThroughput)
{
    const std::vector<double> invalid{
        0, -1, std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::denorm_min()};
    for (const auto value : invalid)
    {
        auto bad = sample();
        bad.counters.clear();
        bad.counters["cpu_seconds_per_operation"] = value;
        bad.counters["elapsed_seconds_per_operation"] = value;
        msc::bench::Report report;
        report.ReportRuns({bad, nanosecond_sample(70)});
        const auto row = cells(plain_console(report));
        ASSERT_EQ(row.size(), 7);
        for (std::size_t i = 1; i < row.size(); ++i)
            EXPECT_EQ(row[i], "--") << value;
    }
}

TEST(BenchReport, InvalidOperationDenominatorsDoNotCreateNormalizedCounters)
{
    for (const double value :
         {0.0, -1.0, std::numeric_limits<double>::infinity()})
    {
        auto run = sample();
        run.counters["operations_per_batch"] = value;
        msc::bench::Report report;
        report.ReportRuns({run});
        const auto row = cells(plain_console(report));
        ASSERT_EQ(row.size(), 7);
        EXPECT_EQ(row[1], "--");
        EXPECT_EQ(row[2], "--");
        EXPECT_EQ(report.json().find("cpu_seconds_per_operation"),
                  std::string::npos);
    }
}

TEST(BenchReport, ExposureLabelsAreHumanOnlyAndKeepBothFixedWorkloads)
{
    auto first = nanosecond_sample(70);
    first.run_name.function_name = "cpu/scintillation_frame/30";
    auto second = first;
    second.run_name.function_name = "cpu/scintillation_frame/60";
    second.run_name.min_time = "min_time:1.000";
    msc::bench::Report report;
    report.ReportRuns({first, second});
    const auto console = plain_console(report);
    const auto row = cells(console, "Prepare twinkle 1/30 s");
    ASSERT_EQ(row.size(), 7);
    EXPECT_EQ(row[1], "70.000");
    EXPECT_EQ(row[3], "14 285 714.286");
    EXPECT_NE(console.find("Prepare twinkle 1/60 s"), std::string::npos);
    EXPECT_EQ(console.find("shared frame preparations"), std::string::npos);
    EXPECT_EQ(console.find("not GPU per-star twinkle"), std::string::npos);
    EXPECT_EQ(console.find("not achieved FPS"), std::string::npos);
    const auto json = report.json();
    EXPECT_NE(json.find("cpu/scintillation_frame/30"), std::string::npos);
    EXPECT_NE(json.find("cpu/scintillation_frame/60"), std::string::npos);
    EXPECT_EQ(json.find("exposure_1_"), std::string::npos);
}

TEST(BenchReport, EveryPassFamilyUsesSameTableWithoutSubmissionOrSuccessColumns)
{
    auto reference = pass_sample(.004, .002, .001);
    auto rays = reference;
    rays.run_name.function_name = "gpu/production_render_passes/rays";
    rays.run_name.args = "4000000/24";
    auto experiment = reference;
    experiment.run_name.function_name =
        "gpu/experiment_render_passes/twinkle_identity";
    experiment.run_name.args = "1000000";
    auto larger = experiment;
    larger.run_name.args = "4000000";
    msc::bench::Report report;
    report.ReportRuns({reference, rays, experiment, larger});
    const auto console = plain_console(report);
    for (const auto* name :
         {"Normal render", "24 light streaks", "Twinkle off"})
    {
        const auto row = cells(console, name);
        ASSERT_EQ(row.size(), 4);
        EXPECT_EQ(row[1], "4.000");
        EXPECT_EQ(row[2], "2.000");
        EXPECT_EQ(row[3], "1.000");
    }
    EXPECT_EQ(console.find(larger.run_name.str()), std::string::npos);
    EXPECT_NE(console.find("4 000 000"), std::string::npos);
    EXPECT_NE(report.json().find(larger.run_name.str()), std::string::npos);
    EXPECT_EQ(console.find("Repetitions:"), std::string::npos);
    EXPECT_EQ(console.find("CPU submission (us/frame)"), std::string::npos);
    EXPECT_EQ(console.find("GPU renders"), std::string::npos);
    EXPECT_EQ(console.find("OK/runs"), std::string::npos);
    EXPECT_EQ(console.find("Status"), std::string::npos);
    EXPECT_EQ(console.find("ops/batch"), std::string::npos);
}

TEST(BenchReport,
     HumanTablesOmitBatchCountsWhileJsonRetainsNormalizationEvidence)
{
    auto run = nanosecond_sample(70, 7);
    run.counters["raw_operations"] = 28;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto console = plain_console(report);
    for (const auto* removed :
         {"ops/batch", "operations_per_batch", "OK/runs", "Status"})
        EXPECT_EQ(console.find(removed), std::string::npos);
    const auto json = report.json();
    for (const auto* retained :
         {"operations_per_batch", "raw_operations", "raw_iterations",
          "cpu_seconds_per_operation", "elapsed_seconds_per_operation"})
        EXPECT_NE(json.find(retained), std::string::npos);
    EXPECT_EQ(report.diagnostics().find("measured repetitions passed"),
              std::string::npos);
}

TEST(BenchReport, BaselineGpuPartialFailureSuppressesEveryMedianAndCv)
{
    auto run = sample();
    run.run_name.function_name = "gpu/production_render/1000000";
    run.counters["gpu_seconds_per_frame"] = .002;
    run.counters["cpu_submission_seconds_per_frame"] = .00001;
    auto error = run;
    error.skipped = benchmark::internal::SkippedWithError;
    error.skip_message = "draw validation failed";
    msc::bench::Report report;
    report.ReportRuns({run, error});
    const auto row = cells(plain_console(report), "gpu/production_render/");
    ASSERT_EQ(row.size(), 5);
    for (std::size_t i = 1; i < row.size(); ++i)
        EXPECT_EQ(row[i], "--");
    EXPECT_NE(row[0].find("PARTIAL ERROR"), std::string::npos);
    EXPECT_NE(report.diagnostics().find(error.skip_message), std::string::npos);
    EXPECT_TRUE(report.failed());
}

TEST(BenchReport, MissingCpuSampleDoesNotSelectOnlyTheRemainingRepetition)
{
    auto missing = nanosecond_sample(10);
    missing.counters.clear();
    msc::bench::Report report;
    report.ReportRuns({missing, nanosecond_sample(70)});
    const auto row = cells(plain_console(report));
    ASSERT_EQ(row.size(), 7);
    for (std::size_t i = 1; i < row.size(); ++i)
        EXPECT_EQ(row[i], "--");
}

TEST(BenchReport, MissingAndInvalidPassSamplesDoNotSelectAValidSubset)
{
    for (const double value : {-1.0, std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity()})
    {
        auto invalid = pass_sample(.001, .001, .001);
        invalid.counters["gpu_star_pass_seconds_per_frame"] = value;
        invalid.counters.erase("gpu_display_pass_seconds_per_frame");
        msc::bench::Report report;
        report.ReportRuns({invalid, pass_sample(.003, .003, .003)});
        const auto row = cells(plain_console(report), "Normal render");
        ASSERT_EQ(row.size(), 7);
        EXPECT_EQ(row[1], "2.000");
        EXPECT_EQ(row[2], "--");
        EXPECT_EQ(row[3], "--");
        EXPECT_EQ(row[5], "--");
        EXPECT_EQ(row[6], "--");
    }
}

namespace
{
    benchmark::BenchmarkReporter::Run coordinate_sample(std::int64_t count)
    {
        auto run = sample();
        run.run_name.function_name = "cpu/icrs_to_enu";
        run.run_name.args = std::to_string(count);
        run.counters["operations_per_batch"] = static_cast<double>(count);
        run.cpu_accumulated_time =
            (0.001 + 0.000001 * static_cast<double>(count)) *
            static_cast<double>(run.iterations);
        run.real_accumulated_time = run.cpu_accumulated_time * 2;
        return run;
    }

    std::vector<std::string> displayed_counts(const std::string& console)
    {
        std::vector<std::string> result;
        std::istringstream lines{std::regex_replace(
            console.substr(0, console.find("Estimated times")),
            std::regex{"\033\\[[0-9;]*m"}, "")};
        for (std::string line; std::getline(lines, line);)
            if (line.starts_with("Count: "))
                result.push_back(line.substr(7));
        return result;
    }

    std::vector<benchmark::BenchmarkReporter::Run> coordinate_sweep()
    {
        std::vector<benchmark::BenchmarkReporter::Run> runs;
        for (const auto count : {100, 200, 400, 800})
            for (int repetition = 0; repetition < 2; ++repetition)
            {
                auto run = coordinate_sample(count);
                run.repetition_index = repetition;
                runs.push_back(run);
            }
        return runs;
    }
} // namespace

TEST(BenchReport, EverySelectedSizeIsVisibleAndJsonKeepsAllNativeRepetitions)
{
    msc::bench::Report report;
    report.ReportRuns(coordinate_sweep());
    const auto text = report.console({{"msc_reference_count", "400"}});
    EXPECT_EQ(displayed_counts(text),
              (std::vector<std::string>{"100", "200", "400", "800"}));
    EXPECT_EQ(text.find("cpu/icrs_to_enu/400"), std::string::npos);
    const auto json = report.json();
    for (const auto count : {100, 200, 400, 800})
        EXPECT_NE(json.find("cpu/icrs_to_enu/" + std::to_string(count)),
                  std::string::npos);
    EXPECT_EQ(text.find("Estimated times"), std::string::npos);
}

TEST(BenchReport, MissingReferenceStillDisplaysEveryMeasuredCount)
{
    msc::bench::Report report;
    report.ReportRuns({coordinate_sample(800), coordinate_sample(200)});
    const auto text = report.console({{"msc_reference_count", "400"}});
    EXPECT_EQ(displayed_counts(text), (std::vector<std::string>{"200", "800"}));
    EXPECT_EQ(text.find("[reference unavailable; first measured]"),
              std::string::npos);
    EXPECT_EQ(text.find("cpu/icrs_to_enu/200"), std::string::npos);
}

TEST(BenchReport, FailedOtherCountCannotBeHiddenBySuccessfulReference)
{
    auto failed = coordinate_sample(800);
    failed.skipped = benchmark::internal::SkippedWithError;
    failed.skip_message = "hidden count allocation failed";
    failed.counters.clear();
    msc::bench::Report report;
    report.ReportRuns({coordinate_sample(400), failed});
    const auto text = report.console({{"msc_reference_count", "400"}});
    EXPECT_EQ(displayed_counts(text), (std::vector<std::string>{"400", "800"}));
    EXPECT_NE(text.find("ERROR"), std::string::npos);
    EXPECT_EQ(text.find("cpu/icrs_to_enu/800 [ERROR"), std::string::npos);
    EXPECT_NE(text.find(failed.skip_message), std::string::npos);
    EXPECT_NE(report.diagnostics().find(failed.skip_message),
              std::string::npos);
    EXPECT_TRUE(report.failed());
}

TEST(BenchReport, AllSizesPreserveRayAndSchedulingIdentities)
{
    auto reference = pass_sample(.004, .002, .001);
    reference.run_name.function_name = "gpu/production_render_passes/rays";
    reference.run_name.args = "400/12";
    auto other_ray = reference;
    other_ray.run_name.args = "400/24";
    auto other_size = reference;
    other_size.run_name.args = "800/12";
    auto scheduled = reference;
    scheduled.run_name.min_time = "min_time:0.100";
    auto aggregate = other_size;
    aggregate.run_type = benchmark::BenchmarkReporter::Run::RT_Aggregate;
    msc::bench::Report report;
    report.ReportRuns({other_size, reference, other_ray, scheduled, aggregate});
    const auto text = report.console({{"msc_reference_count", "400"}});
    for (const auto* name : {"12 light streaks", "24 light streaks",
                             "12 light streaks/min_time:0.100"})
        EXPECT_NE(text.find(name), std::string::npos);
    EXPECT_EQ(text.find("rays/400/"), std::string::npos);
    EXPECT_EQ(text.find("rays/800/"), std::string::npos);
    EXPECT_NE(text.find("800"), std::string::npos);
    EXPECT_NE(text.find("Total render"), std::string::npos);
    EXPECT_NE(text.find("Star rendering"), std::string::npos);
    EXPECT_NE(text.find("Final image conversion"), std::string::npos);
}

TEST(BenchReport, RequestedEstimatesAreSeparateFromReferenceMeasurements)
{
    msc::bench::Report report;
    report.set_analysis({400, 300, false});
    report.ReportRuns(coordinate_sweep());
    const auto text = plain_console(report);
    EXPECT_EQ(displayed_counts(text),
              (std::vector<std::string>{"100", "200", "400", "800"}));
    EXPECT_EQ(text.find("cpu/icrs_to_enu/300"), std::string::npos);
    EXPECT_NE(text.find("Estimated times (ms/batch or ms/frame)"),
              std::string::npos);
    EXPECT_NE(text.find("measured_range"), std::string::npos);
    EXPECT_NE(text.find("1.300"), std::string::npos);
    EXPECT_NE(text.find("2.600"), std::string::npos);
    EXPECT_NE(report.json().find("msc_scaling"), std::string::npos);
}

TEST(BenchReport, ExtrapolationAndUnavailablePredictionsHaveExplicitLabels)
{
    for (const bool allow : {false, true})
    {
        msc::bench::Report report;
        report.set_analysis({400, 1600, allow});
        report.ReportRuns(coordinate_sweep());
        const auto text = plain_console(report);
        EXPECT_NE(text.find("Estimated times"), std::string::npos);
        EXPECT_NE(text.find(allow ? "extrapolated" : "unavailable"),
                  std::string::npos);
    }
}

TEST(BenchReport, FixedCoordinateBatchShowsThroughputWithoutAPrediction)
{
    msc::bench::Report report;
    report.set_analysis({50000, 300, false});
    report.ReportRuns({coordinate_sample(1000000)});
    const auto text =
        report.console({{"msc_workload_counts", "50000,1000000"},
                        {"msc_coordinate_batch_count", "1000000"},
                        {"msc_coordinate_planned_bytes", "80000000"}},
                       144);
    EXPECT_NE(text.find("Selected counts: 50 000, 1 000 000"),
              std::string::npos);
    EXPECT_NE(text.find("1 000 000 conversions, 80 000 000 planned bytes"),
              std::string::npos);
    const auto fixed = text.find("Fixed workloads");
    ASSERT_NE(fixed, std::string::npos);
    EXPECT_NE(text.find("ICRS to ENU", fixed), std::string::npos);
    EXPECT_NE(text.find("CPU ns/op", fixed), std::string::npos);
    EXPECT_TRUE(displayed_counts(text).empty());
    EXPECT_EQ(text.find("Estimated times"), std::string::npos);
    const auto json = nlohmann::json::parse(report.json());
    EXPECT_TRUE(json["msc_scaling"]["models"].empty());
    EXPECT_EQ(json["benchmarks"][0]["run_name"], "cpu/icrs_to_enu/1000000");
}

TEST(BenchReport, EmptyPredictionSelectionDoesNotInventScintillationScaling)
{
    msc::bench::Report report;
    report.set_analysis({400, 300, false});
    auto run = nanosecond_sample(70);
    run.run_name.function_name = "cpu/scintillation_frame/30";
    report.ReportRuns({run});
    EXPECT_NE(report.console().find(
                  "No scalable measurements; estimates unavailable"),
              std::string::npos);
}

TEST(BenchReport, GpuEstimatesUseFrameUnitsAndHumanStageNames)
{
    msc::bench::Report report;
    report.set_analysis({400, 300, false});
    for (const auto count : {100, 200, 400, 800})
        for (int repetition = 0; repetition < 2; ++repetition)
        {
            auto run =
                pass_sample(.002 + count * 1e-6, .001 + count * 0.5e-6, .0005);
            run.run_name.args = std::to_string(count);
            run.repetition_index = repetition;
            report.ReportRuns({run});
        }
    const auto text = plain_console(report);
    const auto start = text.find("Estimated times");
    ASSERT_NE(start, std::string::npos);
    const auto estimates = text.substr(start);
    EXPECT_NE(estimates.find("2.300"), std::string::npos);
    EXPECT_NE(estimates.find("1.150"), std::string::npos);
    EXPECT_NE(estimates.find("frame"), std::string::npos);
    EXPECT_NE(estimates.find("Total render"), std::string::npos);
    EXPECT_NE(estimates.find("Star rendering"), std::string::npos);
    EXPECT_NE(estimates.find("Final image conversion"), std::string::npos);
    EXPECT_EQ(estimates.find("gpu_display_pass_seconds_per_frame"),
              std::string::npos);
}

TEST(BenchReport, UnknownPassFamilyKeepsObservedUnitsUnderNeutralHeading)
{
    auto run = pass_sample(.003, .002, .001);
    run.run_name.function_name =
        "gpu/experiment_render_passes/future_review_variant";
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto text = plain_console(report);
    EXPECT_NE(text.find("Other workloads"), std::string::npos);
    EXPECT_EQ(text.find("Rendering experiments"), std::string::npos);
    EXPECT_EQ(text.find("Normal rendering"), std::string::npos);
    EXPECT_EQ(text.find("GPU renders"), std::string::npos);
    const auto row =
        cells(text, "gpu/experiment_render_passes/future_review_variant");
    ASSERT_EQ(row.size(), 4);
    EXPECT_EQ(row[1], "3.000");
    EXPECT_EQ(row[2], "2.000");
    EXPECT_EQ(row[3], "1.000");
}

TEST(BenchReport, SelectedCountsRemainVisibleEvenForFixedExposureOnlySelection)
{
    auto run = nanosecond_sample(70);
    run.run_name.function_name = "cpu/scintillation_frame/30";
    msc::bench::Report report;
    report.ReportRuns({run});
    EXPECT_NE(report.console({{"msc_workload_counts", "1000000,4000000"}})
                  .find("Selected counts: 1 000 000, 4 000 000"),
              std::string::npos);
}

TEST(BenchReport, ResponsiveWidthsPreserveMetricsAndAscendingCountGroups)
{
    msc::bench::Report report;
    auto fixed = nanosecond_sample(70);
    fixed.run_name.function_name = "cpu/scintillation_frame/30";
    report.ReportRuns({coordinate_sample(800), fixed, coordinate_sample(200)});
    const auto json = report.json();
    for (const int width : {40, 80, 144, 240})
    {
        const auto text = std::regex_replace(report.console({}, width),
                                             std::regex{"\033\\[[0-9;]*m"}, "");
        std::istringstream lines{text};
        for (std::string line; std::getline(lines, line);)
            EXPECT_LE(line.size(), static_cast<std::size_t>(width)) << line;
        for (const auto* metric :
             {"CPU ns/op", "Elapsed ns/op", "CPU ops/s", "Elapsed ops/s",
              "CPU time CV %", "Elapsed time CV %"})
            EXPECT_NE(text.find(metric), std::string::npos) << width << metric;
        EXPECT_LT(text.find("Count: 200"), text.find("Count: 800"));
        EXPECT_EQ(text.find("Stars"), std::string::npos);
        EXPECT_NE(text.find("Prepare twinkle 1/30 s"), std::string::npos);
    }
    EXPECT_NE(json.find("cpu/icrs_to_enu/800"), std::string::npos);
}

TEST(BenchReport, KernelUnitsUseEvaluationCountersAndPreserveFractionalRates)
{
    auto run = sample();
    run.run_name.function_name = "gpu/kernel/twinkle";
    run.run_name.args = "800";
    run.counters["gpu_kernel_seconds_per_evaluation"] = 2.5e-9;
    run.counters["operations_per_batch"] = 12800;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto text = plain_console(report);
    for (const auto* value :
         {"GPU ns/eval", "GPU eval/s", "GPU time CV %", "Batch GPU ms", "2.500",
          "400 000 000.000", "0.032"})
        EXPECT_NE(text.find(value), std::string::npos) << value;
    EXPECT_EQ(text.find("ms/frame"), std::string::npos);
}

namespace
{
    void
    add_render_conditions(std::vector<benchmark::BenchmarkReporter::Run>& runs)
    {
        for (const auto* condition :
             {"concentrated", "limitingmag2.5", "resolution"})
        {
            auto run = pass_sample(.004, .002, .001);
            run.run_name.function_name =
                std::string{"gpu/render_workloads/render_passes/"} + condition;
            run.run_name.args = std::string{condition} == "resolution"
                ? "64/1920/1080"
                : "64/1280/720";
            runs.push_back(run);
        }
    }

    std::vector<benchmark::BenchmarkReporter::Run> current_cases()
    {
        std::vector<benchmark::BenchmarkReporter::Run> runs{
            coordinate_sample(64)};
        for (const auto* exposure : {"30", "60"})
        {
            auto run = nanosecond_sample(70);
            run.run_name.function_name = "cpu/scintillation_frame";
            run.run_name.args = exposure;
            runs.push_back(run);
        }
        for (const auto* name :
             {"gpu/production_render", "gpu/production_render_passes",
              "gpu/experiment_render_passes/twinkle_identity",
              "gpu/experiment_render_passes/flat_profile",
              "gpu/experiment_render_passes/flat_profile_twinkle_identity"})
        {
            auto run = pass_sample(.004, .002, .001);
            run.run_name.function_name = name;
            run.run_name.args = "64";
            run.counters["cpu_submission_seconds_per_frame"] = .00001;
            runs.push_back(run);
        }
        for (const auto* rays : {"12", "24"})
        {
            auto run = pass_sample(.004, .002, .001);
            run.run_name.function_name = "gpu/production_render_passes/rays";
            run.run_name.args = std::string{"64/"} + rays;
            runs.push_back(run);
        }
        runs.push_back(startup_sample(true));
        runs.push_back(startup_sample(false));
        return runs;
    }

    void
    add_current_kernels(std::vector<benchmark::BenchmarkReporter::Run>& runs)
    {
        for (const auto* name :
             {"project_visibility", "twinkle", "magnitude_to_flux",
              "perceived_colour", "vertex_light", "core_halo", "rays"})
            for (const auto* count : {"4", "12", "24"})
            {
                if (std::string{name} != "rays" && std::string{count} != "4")
                    continue;
                auto run = sample();
                run.run_name.function_name = std::string{"gpu/kernel/"} + name;
                run.run_name.args = std::string{name} == "rays"
                    ? std::string{count} + "/1280/720"
                    : std::string{name} == "core_halo" ? "1280/720"
                                                       : "64";
                run.run_name.time_type = "manual_time";
                run.counters["gpu_kernel_seconds_per_evaluation"] = 2.5e-9;
                runs.push_back(run);
            }
    }

    std::string between(const std::string& text, const std::string& begin,
                        const std::string& end)
    {
        const auto start = text.find(begin);
        EXPECT_NE(start, std::string::npos) << begin;
        if (start == std::string::npos)
            return {};
        return text.substr(start, text.find(end, start + begin.size()) - start);
    }
    void expect_fixed_workloads(const std::string& text)
    {
        const auto fixed = between(text, "Fixed workloads", "__end__");
        EXPECT_NE(fixed.find("CPU preparation"), std::string::npos);
        for (const auto* label :
             {"ICRS to ENU", "Prepare twinkle 1/30 s", "Prepare twinkle 1/60 s",
              "Core + halo 1280x720", "4 streak sum 1280x720",
              "12 streak sum 1280x720", "24 streak sum 1280x720"})
            EXPECT_NE(fixed.find(label), std::string::npos) << label;
    }
} // namespace

TEST(BenchReport, CurrentCasesHaveDistinctHumanGroupsAndCompleteMembership)
{
    auto runs = current_cases();
    add_current_kernels(runs);
    add_render_conditions(runs);
    ASSERT_EQ(runs.size(), 24);
    msc::bench::Report report;
    report.ReportRuns(runs);
    const auto text = plain_console(report);
    const auto normal =
        between(text, "Normal rendering", "Rendering experiments");
    EXPECT_NE(normal.find("Overall timing"), std::string::npos);
    EXPECT_NE(normal.find("Stage timings"), std::string::npos);
    EXPECT_NE(normal.find("Normal render"), std::string::npos);
    const auto experiment =
        between(text, "Rendering experiments", "GPU calculation");
    for (const auto* label :
         {"12 light streaks", "24 light streaks", "Twinkle off",
          "Uniform star shape", "Uniform + twinkle off",
          "Concentrated positions", "Magnitude limit 2.5", "1920x1080"})
    {
        EXPECT_NE(experiment.find(label), std::string::npos) << label;
        EXPECT_EQ(normal.find(label), std::string::npos) << label;
    }
    expect_fixed_workloads(text);
    const auto counted = between(text, "Count: 64", "Fixed workloads");
    for (const auto* label :
         {"Project + reject", "Per-star twinkle", "Magnitude to flux",
          "Colour adjustment", "Combined star light",
          "GPU calculation throughput", "Pack instances",
          "Instance buffer setup (host wall time)"})
        EXPECT_NE(counted.find(label), std::string::npos) << label;
    EXPECT_EQ(counted.find("Prepare twinkle"), std::string::npos);
    EXPECT_EQ(counted.find("ICRS to ENU"), std::string::npos);
    EXPECT_EQ(counted.find("1280x720"), std::string::npos);
}

namespace
{
    void expect_current_metrics(const std::string& text, int width)
    {
        for (const auto* metric : {"CPU ns/op",
                                   "Elapsed ns/op",
                                   "CPU ops/s",
                                   "Elapsed ops/s",
                                   "CPU time CV %",
                                   "Elapsed time CV %",
                                   "Total render (ms/frame)",
                                   "CPU submission (us/frame)",
                                   "Star rendering (ms/frame)",
                                   "Final image conversion (ms/frame)",
                                   "Render time CV %",
                                   "Submission time CV %",
                                   "Star time CV %",
                                   "Conversion time CV %",
                                   "GPU ns/eval",
                                   "GPU eval/s",
                                   "GPU time CV %",
                                   "Batch GPU ms",
                                   "CPU ns/star",
                                   "Wall ns/star",
                                   "CPU stars/s",
                                   "Wall stars/s",
                                   "Return wall ms/setup",
                                   "Completed wall ms/setup",
                                   "Return time CV %",
                                   "Completed time CV %"})
            EXPECT_NE(text.find(metric), std::string::npos) << width << metric;
    }
} // namespace

TEST(BenchReport, EveryCurrentCaseRetainsUnitsStatisticsAndIdentityAtAllWidths)
{
    auto runs = current_cases();
    add_current_kernels(runs);
    add_render_conditions(runs);
    msc::bench::Report report;
    report.ReportRuns(runs);
    report.ReportRuns(runs);
    const auto json = report.json();
    for (const int width : {40, 80, 120, 240})
    {
        const auto text = std::regex_replace(report.console({}, width),
                                             std::regex{"\033\\[[0-9;]*m"}, "");
        std::istringstream lines{text};
        for (std::string line; std::getline(lines, line);)
            EXPECT_LE(line.size(), static_cast<std::size_t>(width)) << line;
        expect_current_metrics(text, width);
        EXPECT_NE(text.find("Uniform + twinkle off"), std::string::npos);
        EXPECT_NE(text.find("24 streak sum 1280x720"), std::string::npos);
        for (const auto* label :
             {"Magnitude to flux", "Colour adjustment", "Combined star light"})
            EXPECT_NE(text.find(label), std::string::npos) << width << label;
        EXPECT_NE(text.find("2.500"), std::string::npos);
    }
    for (const auto& run : runs)
        EXPECT_NE(json.find(run.run_name.str()), std::string::npos);
}

TEST(BenchReport, FutureNamesKeepNativeLabelsWithoutAssumingRegisteredRoles)
{
    for (const auto* name :
         {"cpu/scintillation_frame/future", "cpu/icrs_to_enu/future",
          "gpu/production_render/future", "gpu/production_render_passes/future",
          "gpu/experiment_render_passes/flat_profile/future",
          "gpu/kernel/future", "cpu/startup/pack_instances/future",
          "renderer/startup/instance_buffer_setup/future",
          "gpu/render_workloads/render_passes/concentrated/future",
          "gpu/render_workloads/render_passes/resolution_extra"})
    {
        auto run = nanosecond_sample(70);
        run.run_name.function_name = name;
        msc::bench::Report report;
        report.ReportRuns({run});
        const auto text = plain_console(report);
        EXPECT_NE(text.find("Other workloads"), std::string::npos) << name;
        EXPECT_NE(text.find(name), std::string::npos) << name;
        for (const auto* group :
             {"CPU preparation", "Normal rendering", "Rendering experiments",
              "GPU calculation throughput"})
            EXPECT_EQ(text.find(group), std::string::npos) << name << group;
    }
}

TEST(BenchReport, NewRenderingConditionsKeepPassUnitsRawTotalsAndNoHostMetric)
{
    std::vector<benchmark::BenchmarkReporter::Run> runs;
    add_render_conditions(runs);
    for (const auto& run : runs)
    {
        msc::bench::Report report;
        report.ReportRuns({run});
        const auto document = nlohmann::json::parse(report.json());
        const auto& sample = document["benchmarks"][0];
        EXPECT_DOUBLE_EQ(sample["gpu_seconds_per_frame"].get<double>(), .004);
        EXPECT_DOUBLE_EQ(
            sample["gpu_star_pass_seconds_per_frame"].get<double>(), .002);
        EXPECT_DOUBLE_EQ(
            sample["gpu_display_pass_seconds_per_frame"].get<double>(), .001);
        EXPECT_EQ(sample["raw_frames"], 16 * run.iterations);
        EXPECT_DOUBLE_EQ(sample["raw_gpu_batch_total_seconds"].get<double>(),
                         .004 * 16 * run.iterations);
        EXPECT_FALSE(sample.contains("cpu_submission_seconds_per_frame"));
        EXPECT_FALSE(sample.contains("cpu_seconds_per_operation"));
        EXPECT_TRUE(document["msc_scaling"]["models"].empty());
        const auto text = plain_console(report);
        EXPECT_NE(text.find("Count: 64"), std::string::npos);
        EXPECT_EQ(text.find("Count: 1 920"), std::string::npos);
        EXPECT_EQ(text.find("Count: 1 280"), std::string::npos);
        EXPECT_NE(text.find("Rendering experiments"), std::string::npos);
        EXPECT_EQ(text.find("CPU submission"), std::string::npos);
        EXPECT_EQ(text.find("Fixed workloads"), std::string::npos);
    }
}

TEST(BenchReport, PackingNormalizesScopedTotalsInsteadOfFrameworkCpuAndWall)
{
    msc::bench::Report report;
    report.ReportRuns({startup_sample(true)});
    const auto row = nlohmann::json::parse(report.json())["benchmarks"][0];
    EXPECT_DOUBLE_EQ(row["cpu_seconds_per_operation"].get<double>(), 50e-9);
    EXPECT_DOUBLE_EQ(row["elapsed_seconds_per_operation"].get<double>(),
                     100e-9);
    EXPECT_EQ(row["raw_native_cpu_total_seconds"], 7);
    EXPECT_EQ(row["raw_reported_elapsed_total_seconds"], 14);
    EXPECT_NE(plain_console(report).find("CPU ns/star"), std::string::npos);
}

TEST(BenchReport, ZeroScopedCpuDurationIsVisibleWithUnavailableReciprocal)
{
    auto run = startup_sample(true);
    run.counters["raw_packing_thread_cpu_total_seconds"] = 0;
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto row = nlohmann::json::parse(report.json())["benchmarks"][0];
    EXPECT_EQ(row["cpu_seconds_per_operation"], 0);
    const auto values = cells(plain_console(report), "Pack instances");
    ASSERT_EQ(values.size(), 7);
    EXPECT_EQ(values[1], "0.000");
    EXPECT_EQ(values[3], "--");
    EXPECT_EQ(values[5], "--");
}

TEST(BenchReport, MissingOrInvalidPackingTotalsNeverFallBackToNativeTimes)
{
    for (const auto* key : {"raw_operations", "raw_packing_wall_total_seconds",
                            "raw_packing_thread_cpu_total_seconds"})
        for (const double value :
             {-1.0, std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::quiet_NaN()})
        {
            auto run = startup_sample(true);
            run.counters[key] = value;
            run.counters["cpu_seconds_per_operation"] = 99;
            msc::bench::Report report;
            report.ReportRuns({run});
            const auto row =
                nlohmann::json::parse(report.json())["benchmarks"][0];
            EXPECT_FALSE(row.contains("cpu_seconds_per_operation")) << key;
            EXPECT_FALSE(row.contains("elapsed_seconds_per_operation")) << key;
        }
    auto run = startup_sample(true);
    run.counters.erase("raw_packing_wall_total_seconds");
    msc::bench::Report report;
    report.ReportRuns({run});
    EXPECT_EQ(plain_console(report).find("50.000"), std::string::npos);
}

TEST(BenchReport, SetupReportsOverlappingHostIntervalsAndKeepsNativeCpuJsonOnly)
{
    auto run = startup_sample(false);
    msc::bench::Report report;
    report.ReportRuns({run});
    const auto row = nlohmann::json::parse(report.json())["benchmarks"][0];
    EXPECT_DOUBLE_EQ(row["setup_return_seconds_per_setup"].get<double>(), .002);
    EXPECT_DOUBLE_EQ(row["setup_completed_seconds_per_setup"].get<double>(),
                     .004);
    EXPECT_EQ(row["raw_native_cpu_total_seconds"], 7);
    EXPECT_FALSE(row.contains("cpu_seconds_per_operation"));
    EXPECT_FALSE(row.contains("gpu_seconds_per_frame"));
    const auto text = plain_console(report);
    EXPECT_NE(text.find("Count: 64"), std::string::npos);
    EXPECT_NE(text.find("Instance buffer setup (host wall time)"),
              std::string::npos);
    EXPECT_EQ(text.find("ms/frame"), std::string::npos);
    EXPECT_EQ(text.find("CPU ns/op"), std::string::npos);
}

TEST(BenchReport, SetupMissingOrReversedIntervalsDoNotInventMeasurements)
{
    for (const auto* key : {"raw_setups", "raw_setup_return_total_seconds",
                            "raw_setup_completed_total_seconds"})
    {
        auto run = startup_sample(false);
        run.counters.erase(key);
        msc::bench::Report report;
        report.ReportRuns({run});
        const auto row = nlohmann::json::parse(report.json())["benchmarks"][0];
        EXPECT_FALSE(row.contains("setup_return_seconds_per_setup"));
        EXPECT_FALSE(row.contains("setup_completed_seconds_per_setup"));
        EXPECT_FALSE(row.contains("cpu_seconds_per_operation"));
    }
    auto run = startup_sample(false);
    run.counters["raw_setup_return_total_seconds"] = .029;
    msc::bench::Report report;
    report.ReportRuns({run});
    EXPECT_FALSE(nlohmann::json::parse(report.json())["benchmarks"][0].contains(
        "setup_completed_seconds_per_setup"));
}

TEST(BenchReport, PackingZeroWallOperationsOrIterationsRemainUnavailable)
{
    for (const auto* key : {"raw_operations", "raw_packing_wall_total_seconds"})
    {
        auto run = startup_sample(true);
        run.counters[key] = 0;
        msc::bench::Report report;
        report.ReportRuns({run});
        const auto row = nlohmann::json::parse(report.json())["benchmarks"][0];
        EXPECT_FALSE(row.contains("cpu_seconds_per_operation"));
        EXPECT_FALSE(row.contains("elapsed_seconds_per_operation"));
    }
    auto run = startup_sample(true);
    run.iterations = 0;
    msc::bench::Report report;
    report.ReportRuns({run});
    EXPECT_FALSE(nlohmann::json::parse(report.json())["benchmarks"][0].contains(
        "cpu_seconds_per_operation"));
}

TEST(BenchReport, InvalidSetupTotalsCannotNormalizeNativeLoopCpu)
{
    for (const auto* key : {"raw_setups", "raw_setup_return_total_seconds",
                            "raw_setup_completed_total_seconds"})
        for (const double value :
             {-1.0, std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::quiet_NaN()})
        {
            auto run = startup_sample(false);
            run.counters[key] = value;
            msc::bench::Report report;
            report.ReportRuns({run});
            const auto row =
                nlohmann::json::parse(report.json())["benchmarks"][0];
            EXPECT_FALSE(row.contains("setup_return_seconds_per_setup"));
            EXPECT_FALSE(row.contains("setup_completed_seconds_per_setup"));
            EXPECT_FALSE(row.contains("cpu_seconds_per_operation"));
        }
}

namespace
{
    benchmark::BenchmarkReporter::Run lighting_sample(const char* family,
                                                      int repetition)
    {
        auto run = sample();
        run.run_name.function_name = family;
        run.run_name.args = "800";
        run.run_name.time_type = "manual_time";
        run.repetition_index = repetition;
        run.iterations = 2;
        run.counters["operations_per_batch"] = 12800;
        run.counters["raw_operations"] = 25600;
        run.counters["raw_gpu_kernel_total_seconds"] =
            .000064 * (repetition + 1);
        return run;
    }
} // namespace

TEST(BenchReport, LightingRowsNormalizeRawTotalsAndKeepLabelsRatesAndDurationCv)
{
    for (const auto& [family, label] : std::array{
             std::pair{"gpu/kernel/magnitude_to_flux", "Magnitude to flux"},
             std::pair{"gpu/kernel/perceived_colour", "Colour adjustment"},
             std::pair{"gpu/kernel/vertex_light", "Combined star light"}})
    {
        msc::bench::Report report;
        report.ReportRuns(
            {lighting_sample(family, 0), lighting_sample(family, 1)});
        const auto text = plain_console(report);
        const auto row = cells(text, label);
        ASSERT_EQ(row.size(), 5);
        EXPECT_EQ(row[1], "3.750");
        EXPECT_EQ(row[2], "300 000 000.000");
        EXPECT_EQ(row[3], "47.140");
        EXPECT_EQ(row[4], "0.048");
        EXPECT_NE(text.find("Count: 800"), std::string::npos);
        EXPECT_EQ(text.find("ms/frame"), std::string::npos);
        const auto document = nlohmann::json::parse(report.json());
        const auto& output = document["benchmarks"][0];
        EXPECT_DOUBLE_EQ(
            output["gpu_kernel_seconds_per_evaluation"].get<double>(),
            .000064 / 25600);
        EXPECT_EQ(output["raw_gpu_kernel_total_seconds"], .000064);
        EXPECT_EQ(output["raw_native_cpu_total_seconds"], 7);
        EXPECT_EQ(output["raw_operations"], 25600);
        EXPECT_FALSE(output.contains("cpu_seconds_per_operation"));
        EXPECT_FALSE(output.contains("elapsed_seconds_per_operation"));
    }
}
