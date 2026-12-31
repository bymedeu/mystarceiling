#include "bench/gpu.hh"
#include "bench/progress.hh"
#include "bench/progress_model.hh"
#include "bench/report.hh"

#include <benchmark/reporter.h>
#include <benchmark/statistics.h>
#include <benchmark/types.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

TEST(BenchProgress, BoundedMessagesAndFinishAreIdempotent)
{
    std::ostringstream output;
    msc::bench::Metadata metadata;
    {
        msc::bench::Progress progress{output, false};
        progress.start(2);
        progress.finish(false);
        progress.add_metadata(metadata);
        const auto finished = output.str();
        progress.finish();
        EXPECT_EQ(output.str(), finished);
    }
    const auto text = output.str();
    EXPECT_TRUE(text.starts_with("MSC benchmark started: MSC [0/2; 0 done] "));
    EXPECT_NE(text.find("MSC benchmark stopped:"), std::string::npos);
    EXPECT_EQ(text.find("completed"), std::string::npos);
    EXPECT_EQ(text.find('\033'), std::string::npos);
    EXPECT_EQ(text.find('\r'), std::string::npos);
    EXPECT_EQ(std::ranges::count(text, '\n'), 2);
    EXPECT_EQ(metadata.at("msc_progress_live_reporting"), "false");
    EXPECT_EQ(metadata.at("msc_progress_refresh_interval_seconds"), "0");
    EXPECT_EQ(metadata.at("msc_case_counter_total"), "2");
}

TEST(BenchProgress, ExceptionUnwindingStopsAndJoinsInteractiveWorkerPromptly)
{
    std::ostringstream output;
    const auto started = std::chrono::steady_clock::now();
    try
    {
        msc::bench::Progress progress{output, true};
        progress.start(1);
        throw std::runtime_error("failure after progress starts");
    }
    catch (const std::runtime_error&)
    {}
    EXPECT_LT(std::chrono::steady_clock::now() - started,
              std::chrono::seconds{5});
    EXPECT_NE(output.str().find(" | stopped\n"), std::string::npos);
    EXPECT_EQ(output.str().find("completed"), std::string::npos);
    EXPECT_TRUE(output.str().starts_with("\r\033[2KMSC [0/1; 0 done] "));
    EXPECT_EQ(std::ranges::count(output.str(), '\n'), 1);
}

TEST(BenchProgress, ZeroSelectionDoesNotStartAnyOutput)
{
    std::ostringstream output;
    {
        msc::bench::Progress progress{output, true};
        progress.start(0);
        progress.finish();
    }
    EXPECT_TRUE(output.str().empty());
}

TEST(BenchProgressModel, OrdinalsPersistAcrossCalibrationAndInterleaving)
{
    msc::bench::ProgressModel model;
    model.select(3);
    EXPECT_TRUE(model.start("rays/1000000/12"));
    EXPECT_FALSE(model.start("rays/1000000/12"));
    EXPECT_EQ(model.counter(), "[1/3; 0 done]");
    EXPECT_TRUE(model.start("rays/1000000/24"));
    EXPECT_EQ(model.counter(), "[2/3; 0 done]");
    model.complete("rays/1000000/24/manual_time");
    EXPECT_TRUE(model.start("rays/1000000/12"));
    EXPECT_EQ(model.counter(), "[1/3; 1 done]");
    model.complete("rays/1000000/24/manual_time");
    EXPECT_EQ(model.done(), 1);
    EXPECT_TRUE(model.start("rays/1000000/12/threads:2"));
    EXPECT_EQ(model.counter(), "[3/3; 1 done]");
    EXPECT_EQ(model.started(), 3);
}

TEST(BenchProgress, NativeRawAndAggregateGroupsCountFailedCaseOnce)
{
    using Run = benchmark::BenchmarkReporter::Run;
    std::ostringstream output;
    msc::bench::Progress progress{output, false};
    progress.start(2);
    msc::bench::Report report;
    report.observe(progress);
    Run failed;
    failed.run_name.function_name = "rays";
    failed.run_name.args = "1000000/12";
    failed.skipped = benchmark::internal::SkippedWithError;
    Run aggregate = failed;
    aggregate.run_type = Run::RT_Aggregate;
    report.ReportRuns(std::vector<Run>(7, failed));
    report.ReportRuns({aggregate, aggregate});
    auto second = failed;
    second.run_name.args = "1000000/24";
    report.ReportRuns({second});
    progress.finish(!report.failed());
    msc::bench::Metadata metadata;
    progress.add_metadata(metadata);
    EXPECT_EQ(metadata.at("msc_case_counter_done"), "2");
    EXPECT_TRUE(report.failed());
    EXPECT_NE(output.str().find("stopped"), std::string::npos);
    EXPECT_EQ(output.str().find("completed"), std::string::npos);
}

TEST(BenchProgress, OwnedStagesRemainDistinctFromNativeRepetitionPosition)
{
    std::ostringstream output;
    msc::bench::Metadata metadata;
    msc::bench::Progress progress{output, true};
    progress.start(1);
    progress.owned_stage("timing replay");
    progress.owned_stage("memory replay");
    progress.finish(false);
    progress.add_metadata(metadata);
    EXPECT_EQ(metadata.at("msc_case_counter_started"), "0");
    EXPECT_EQ(metadata.at("msc_case_counter_done"), "0");
    EXPECT_NE(metadata.at("msc_progress_scope").find("separate memory replay"),
              std::string::npos);
    EXPECT_NE(
        metadata.at("msc_progress_scope").find("without a native position"),
        std::string::npos);
}
