#include "appearance_trial_benchmark.hh"
#include "appearance_trial_shaders.hh"
#include "bench/cases.hh"
#include "bench/gpu.hh"
#include "bench/options.hh"
#include "bench/owned.hh"
#include "bench/progress.hh"
#include "bench/report.hh"
#include "bench/selection.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr auto legacy_experiments =
        "--benchmark_experiments=rays:12,rays:24,concentrated,magnitude-2.5,"
        "resolution-1920x1080,twinkle-off,uniform-shape,uniform-shape-twinkle-"
        "off";

    msc::bench::Workload legacy_workload()
    {
        return msc::bench::resolve_workload(
            msc::bench::parse_arguments(std::vector<std::string>{
                "--benchmark_list_tests=true", legacy_experiments}));
    }

    class BenchSelection : public testing::Test
    {
    protected:
        void SetUp() override
        {
            benchmark::ClearRegisteredBenchmarks();
            benchmark::SetBenchmarkFilter(".");
        }
        void TearDown() override
        {
            benchmark::ClearRegisteredBenchmarks();
            benchmark::SetBenchmarkFilter(".");
        }
    };
} // namespace

TEST_F(BenchSelection, PublicSelectionGateNeverCallsSetupBodyOrTeardown)
{
    int setup{}, body{}, teardown{};
    benchmark::RegisterBenchmark(
        "selection",
        [&](benchmark::State& state)
        {
            ++body;
            state.SetLabel("Synthetic no-execution selection test");
            for (auto _ : state)
            {
            }
        })
        ->Setup([&](const benchmark::State&) { ++setup; })
        ->Teardown([&](const benchmark::State&) { ++teardown; })
        ->Args({100, 12})
        ->Args({100, 24})
        ->Threads(1)
        ->Threads(2);
    std::ostringstream diagnostics;
    EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 4);
    EXPECT_EQ(setup, 0);
    EXPECT_EQ(body, 0);
    EXPECT_EQ(teardown, 0);
    EXPECT_TRUE(diagnostics.str().empty());
}

TEST_F(BenchSelection, DefaultRegistryKeepsOrdinaryCasesWithoutExecution)
{
    msc::bench::Metadata metadata;
    msc::bench::register_cases(metadata);
    const std::vector<std::pair<std::string, std::size_t>> filters{
        {".", 15},
        {"^cpu/", 4},
        {"^cpu/icrs_to_enu/1000000$", 1},
        {"^owned/star_replay/1000000/iterations:1/manual_time$", 1},
        {"^cpu/startup/pack_instances/1000000/manual_time$", 1},
        {"^renderer/startup/instance_buffer_setup/1000000/manual_time$", 1},
        {"^gpu/render_workloads/render_passes/", 0},
        {"^gpu/kernel/", 7},
        {"^gpu/kernel/magnitude_to_flux/1000000/manual_time$", 1},
        {"^gpu/kernel/perceived_colour/1000000/manual_time$", 1},
        {"^gpu/kernel/vertex_light/1000000/manual_time$", 1},
        {"^gpu/", 9},
        {"^gpu/kernel/rays/4/1280/720/manual_time$", 1},
        {"/rays/", 1},
        {"^gpu/experiment_render_passes/", 0},
        {"^gpu/production_render/1000000/manual_time$", 1},
        {"^gpu/production_render_passes/1000000/manual_time$", 1},
        {"-^gpu/", 6},
        {"/rays/1000000/12/", 0}};
    for (const auto& [filter, expected] : filters)
    {
        benchmark::SetBenchmarkFilter(filter);
        std::ostringstream diagnostics;
        EXPECT_EQ(msc::bench::selected_case_count(diagnostics), expected)
            << filter;
        EXPECT_EQ(diagnostics.str().empty(), expected != 0);
    }
    EXPECT_TRUE(metadata.empty()); // No GL, fixture or renderer ran.
}

TEST_F(BenchSelection, RequestedExperimentsAddOnlyTheirNativeCases)
{
    const auto args = msc::bench::parse_arguments(std::vector<std::string>{
        "--benchmark_counts=32", "--benchmark_memory_budget_mib=32",
        "--benchmark_allow_extrapolation=false",
        "--benchmark_experiments=rays:3,rays:7,uniform-shape-twinkle-off,"
        "resolution-1920x1080"});
    msc::bench::Metadata metadata;
    msc::bench::register_cases(metadata, msc::bench::resolve_workload(args));
    for (const auto& [filter, expected] :
         std::vector<std::pair<std::string, std::size_t>>{
             {".", 19},
             {"^gpu/kernel/rays/", 1},
             {"^gpu/kernel/rays/7/1280/720/manual_time$", 0},
             {"^gpu/production_render_passes/rays/32/3/manual_time$", 1},
             {"^gpu/production_render_passes/rays/32/7/manual_time$", 1},
             {"^gpu/render_workloads/render_passes/", 1},
             {"/resolution/32/1920/1080/manual_time$", 1},
             {"^gpu/experiment_render_passes/", 1},
             {"/flat_profile_twinkle_identity/32/manual_time$", 1}})
    {
        benchmark::SetBenchmarkFilter(filter);
        std::ostringstream diagnostics;
        EXPECT_EQ(msc::bench::selected_case_count(diagnostics), expected)
            << filter;
    }
    EXPECT_TRUE(metadata.empty());
}

TEST_F(BenchSelection, EmptyAndInvalidSelectionKeepFrameworkDiagnostics)
{
    benchmark::RegisterBenchmark(
        "selection",
        [](benchmark::State& state)
        {
            state.SetLabel("Synthetic selection diagnostics test");
            for (auto _ : state)
            {
            }
        });
    for (const auto* filter : {"^nothing$", "["})
    {
        benchmark::SetBenchmarkFilter(filter);
        std::ostringstream diagnostics;
        EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 0);
        EXPECT_FALSE(diagnostics.str().empty());
    }
}

TEST_F(BenchSelection, RealReportsCompleteAllRepetitionsAndSetupKeepsBothArgs)
{
    std::ostringstream output;
    msc::bench::Progress progress{output, false};
    int setup{};
    benchmark::RegisterBenchmark(
        "synthetic/rays",
        [](benchmark::State& state)
        {
            state.SetLabel("Synthetic repetition completion test");
            for (auto _ : state)
            {
            }
        })
        ->Setup(
            [&](const benchmark::State& state)
            {
                ++setup;
                progress.case_started(state);
            })
        ->Args({100, 12})
        ->Args({100, 24})
        ->Iterations(1)
        ->Repetitions(7);
    std::ostringstream diagnostics;
    progress.start(msc::bench::selected_case_count(diagnostics));
    msc::bench::Report report;
    report.observe(progress);
    benchmark::RunSpecifiedBenchmarks(&report);
    progress.finish(!report.failed());
    msc::bench::Metadata metadata;
    progress.add_metadata(metadata);
    EXPECT_EQ(setup, 14);
    EXPECT_EQ(metadata.at("msc_case_counter_total"), "2");
    EXPECT_EQ(metadata.at("msc_case_counter_started"), "2");
    EXPECT_EQ(metadata.at("msc_case_counter_done"), "2");
    EXPECT_NE(output.str().find("[2/2; 2 done]"), std::string::npos);
}

TEST_F(BenchSelection, NativeFailedRunnerCountsProcessedWithoutSuccessClaim)
{
    std::ostringstream output;
    msc::bench::Progress progress{output, false};
    benchmark::RegisterBenchmark(
        "synthetic/failure", [](benchmark::State& state)
        { state.SkipWithError("intentional failure"); })
        ->Setup([&progress](const benchmark::State& state)
                { progress.case_started(state); })
        ->Args({100, 24})
        ->Iterations(1)
        ->Repetitions(7);
    std::ostringstream diagnostics;
    progress.start(msc::bench::selected_case_count(diagnostics));
    msc::bench::Report report;
    report.observe(progress);
    benchmark::RunSpecifiedBenchmarks(&report);
    progress.finish(!report.failed());
    msc::bench::Metadata metadata;
    progress.add_metadata(metadata);
    EXPECT_TRUE(report.failed());
    EXPECT_EQ(metadata.at("msc_case_counter_started"), "1");
    EXPECT_EQ(metadata.at("msc_case_counter_done"), "1");
    EXPECT_NE(output.str().find("[1/1; 1 done]"), std::string::npos);
    EXPECT_EQ(output.str().find("completed"), std::string::npos);
    EXPECT_NE(report.json().find("intentional failure"), std::string::npos);
    EXPECT_NE(report.json().find("\"real_time\": null"), std::string::npos);
}

TEST(BenchShaderVariant, ChangesOnlyGainExpressionAndPreservesProductionBytes)
{
    using msc::render::trial::benchmark_vertex_source;
    using msc::render::trial::BenchmarkShader;
    const std::string production{msc::render::trial::star_vertex};
    EXPECT_EQ(benchmark_vertex_source(BenchmarkShader::production), production);
    auto identity = benchmark_vertex_source(BenchmarkShader::twinkle_identity);
    const std::string changed = "catalogue_colour*vec3(1.0)";
    const auto offset = identity.find(changed);
    ASSERT_NE(offset, std::string::npos);
    identity.replace(offset, changed.size(), "catalogue_colour*twinkle()");
    EXPECT_EQ(identity, production);
    EXPECT_STREQ(
        msc::render::trial::shader_identity(BenchmarkShader::production),
        "production");
    EXPECT_STREQ(
        msc::render::trial::shader_identity(BenchmarkShader::twinkle_identity),
        "twinkle_identity");
}

TEST_F(BenchSelection,
       ExplicitSmallSweepHasEighteenCasesPerCountAndSevenFixedWorkloads)
{
    const auto args = msc::bench::parse_arguments(std::vector<std::string>{
        "--benchmark_counts=96,32,64", "--benchmark_memory_budget_mib=32",
        "--benchmark_allow_extrapolation=false", legacy_experiments});
    const auto workload = msc::bench::resolve_workload(args);
    msc::bench::Metadata metadata;
    msc::bench::register_cases(metadata, workload);
    for (const auto& [filter, expected] :
         std::vector<std::pair<std::string, std::size_t>>{
             {".", 61},
             {"^cpu/icrs_to_enu/", 1},
             {"^owned/star_replay/", 3},
             {"^gpu/kernel/magnitude_to_flux/", 3},
             {"^gpu/kernel/perceived_colour/", 3},
             {"^gpu/kernel/vertex_light/", 3},
             {"^cpu/startup/pack_instances/", 3},
             {"^renderer/startup/instance_buffer_setup/", 3},
             {"^gpu/render_workloads/render_passes/", 9},
             {"/concentrated/32/1280/720/manual_time$", 1},
             {"/limitingmag2.5/64/1280/720/manual_time$", 1},
             {"/resolution/96/1920/1080/manual_time$", 1},
             {"^cpu/scintillation_frame/", 2},
             {"^cpu/scintillation_frame/30$", 1},
             {"^cpu/scintillation_frame/60$", 1},
             {"/rays/32/12/manual_time$", 1},
             {"/rays/32/24/manual_time$", 1},
             {"^gpu/experiment_render_passes/twinkle_identity/64/manual_time$",
              1},
             {"/96/", 18}})
    {
        benchmark::SetBenchmarkFilter(filter);
        std::ostringstream diagnostics;
        EXPECT_EQ(msc::bench::selected_case_count(diagnostics), expected)
            << filter;
    }
    EXPECT_TRUE(metadata.empty());
}

TEST_F(BenchSelection, ExplicitHistoricalCountsKeepAllNativeIdentities)
{
    const auto args = msc::bench::parse_arguments(std::vector<std::string>{
        "--benchmark_counts=1000000,4000000",
        "--benchmark_memory_budget_mib=2048",
        "--benchmark_allow_extrapolation=false", legacy_experiments});
    const auto workload = msc::bench::resolve_workload(args);
    msc::bench::Metadata metadata;
    msc::bench::register_cases(metadata, workload);
    std::ostringstream diagnostics;
    EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 43);
    benchmark::SetBenchmarkFilter(
        "^gpu/production_render_passes/rays/4000000/24/manual_time$");
    EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 1);
    EXPECT_TRUE(metadata.empty());
}

TEST_F(BenchSelection, FiveCountsAndOneExcludedFixedCaseHaveExactTotals)
{
    auto workload = legacy_workload();
    workload.counts = {32, 64, 128, 256, 512};
    msc::bench::Metadata metadata;
    msc::bench::register_cases(metadata, workload);
    std::ostringstream diagnostics;
    EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 97);
    benchmark::SetBenchmarkFilter("-^cpu/scintillation_frame/60$");
    EXPECT_EQ(msc::bench::selected_case_count(diagnostics), 96);
    EXPECT_TRUE(metadata.empty());
}

TEST_F(BenchSelection, PositiveNativeWarmupRejectsOwnedBeforeAnyFixtureOrWorker)
{
    msc::bench::Metadata metadata{
        {"msc_benchmark_min_warmup_time_effective", "0.01"}};
    msc::bench::OwnedRecords records;
    auto workload = msc::bench::default_workload();
    workload.counts = {16};
    msc::bench::register_owned_cases(metadata, workload, nullptr, &records);
    benchmark::SetBenchmarkFilter("^owned/star_replay/");
    msc::bench::Report report;
    benchmark::RunSpecifiedBenchmarks(&report);
    EXPECT_TRUE(report.failed());
    EXPECT_TRUE(records.observations.empty());
    EXPECT_FALSE(metadata.contains("gl_renderer"));
    EXPECT_NE(report.json().find(
                  "positive native warmup would add unreported replays"),
              std::string::npos);
}
