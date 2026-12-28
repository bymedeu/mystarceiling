#include "bench/model.hh"
#include "bench/report.hh"

#include <benchmark/reporter.h>
#include <benchmark/statistics.h>
#include <benchmark/types.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <nlohmann/json.hpp>
#include <nlohmann/json_fwd.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    using BenchRun = benchmark::BenchmarkReporter::Run;
    using msc::bench::AnalysisOptions;
    using msc::bench::scaling_models;
    using msc::bench::ScalingModel;
    using msc::bench::star_workload;

    constexpr std::array<std::int64_t, 5> counts{250, 500, 1000, 2000, 4000};

    BenchRun sample(std::int64_t count, double seconds,
                    std::int64_t repetition = 0)
    {
        BenchRun run;
        run.run_name.function_name = "cpu/icrs_to_enu";
        run.run_name.args = std::to_string(count);
        run.family_index = 0;
        run.per_family_instance_index = 0;
        run.repetition_index = repetition;
        run.repetitions = 3;
        run.iterations = 7;
        run.threads = 1;
        run.time_unit = benchmark::kSecond;
        run.cpu_accumulated_time = seconds * 7;
        run.real_accumulated_time = seconds * 14;
        run.counters["operations_per_batch"] = static_cast<double>(count);
        run.counters["cpu_seconds_per_operation"] =
            seconds / static_cast<double>(count);
        run.counters["elapsed_seconds_per_operation"] =
            2 * seconds / static_cast<double>(count);
        return run;
    }

    std::vector<BenchRun> affine(double intercept = 0.001,
                                 double slope = 0.000002)
    {
        std::vector<BenchRun> runs;
        for (const auto count : counts)
            for (std::int64_t repeat = 0; repeat < 3; ++repeat)
                runs.push_back(sample(
                    count, intercept + slope * static_cast<double>(count),
                    repeat));
        return runs;
    }

    ScalingModel cpu_model(std::span<const BenchRun> runs,
                           const AnalysisOptions& options = {})
    {
        const auto models = scaling_models(runs, options);
        const auto found =
            std::ranges::find(models, std::string{"cpu_seconds_per_operation"},
                              &ScalingModel::metric);
        EXPECT_NE(found, models.end());
        return found == models.end() ? ScalingModel{} : *found;
    }

    std::vector<BenchRun>
    gpu_runs(std::string_view family = "gpu/production_render_passes")
    {
        auto runs = affine();
        for (auto& run : runs)
        {
            run.run_name.function_name = family;
            run.run_name.time_type = "manual_time";
            run.counters.clear();
            const auto count = static_cast<double>(star_workload(run)->count);
            run.counters["gpu_seconds_per_frame"] = 0.001 + 0.000002 * count;
            run.counters["gpu_star_pass_seconds_per_frame"] = 0.000002 * count;
            run.counters["gpu_display_pass_seconds_per_frame"] = 0.0007;
            run.counters["cpu_submission_seconds_per_frame"] = 0.0001;
        }
        return runs;
    }
} // namespace

TEST(BenchModel, ClassifiesNativeErrorWithoutCountersAndKeepsRayArgument)
{
    auto run = sample(1000, 1);
    run.run_name.function_name = "gpu/production_render_passes/rays";
    run.run_name.args = "1000/12";
    run.run_name.time_type = "manual_time";
    run.skipped = benchmark::internal::SkippedWithError;
    run.counters.clear();
    const auto first = star_workload(run);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->count, 1000);
    run.run_name.args = "4000/12";
    EXPECT_EQ(first->group, star_workload(run)->group);
    run.run_name.args = "1000/24";
    EXPECT_NE(first->group, star_workload(run)->group);
}

TEST(BenchModel, NativeSettingsAndRuntimeThreadsRemainSeparate)
{
    const auto run = sample(1000, 1);
    const auto original = star_workload(run)->group;
    using Name = benchmark::BenchmarkName;
    const std::array<std::string Name::*, 7> fields{
        &Name::min_time,     &Name::min_warmup_time, &Name::iterations,
        &Name::repetitions,  &Name::time_type,       &Name::threads,
        &Name::function_name};
    for (const auto field : fields)
    {
        auto changed = run;
        changed.run_name.*field += "different";
        const auto workload = star_workload(changed);
        EXPECT_TRUE(!workload || workload->group != original);
    }
    auto threaded = run;
    threaded.threads = 2;
    EXPECT_NE(star_workload(threaded)->group, original);
    threaded = run;
    threaded.repetitions = 4;
    EXPECT_NE(star_workload(threaded)->group, original);
    threaded = run;
    threaded.time_unit = benchmark::kMillisecond;
    EXPECT_NE(star_workload(threaded)->group, original);
}

TEST(BenchModel, RejectsInvalidCountsAndNonscalableOrAggregateRows)
{
    auto run = sample(1000, 1);
    for (const auto* argument :
         {"", "0", "-1", "+1", "12x", "999999999999999999999999"})
    {
        run.run_name.args = argument;
        EXPECT_FALSE(star_workload(run));
    }
    run.run_name.args = "1000";
    run.run_type = BenchRun::RT_Aggregate;
    EXPECT_FALSE(star_workload(run));
    run.run_type = BenchRun::RT_Iteration;
    run.run_name.function_name = "cpu/scintillation_frame";
    EXPECT_FALSE(star_workload(run));
    EXPECT_TRUE(scaling_models(std::array{run}, {}).empty());
}

TEST(BenchModel, ValidatesBatchSecondsAndCoefficientUnits)
{
    const auto runs = affine();
    const auto model = cpu_model(runs, {1000, 1500, false});
    ASSERT_EQ(model.status, "validated");
    EXPECT_EQ(model.kind, "nonnegative_affine");
    EXPECT_EQ(model.unit, "seconds_per_batch");
    EXPECT_NEAR(model.intercept_seconds, 0.001, 1e-15);
    EXPECT_NEAR(model.slope_seconds_per_star, 0.000002, 1e-18);
    EXPECT_EQ(model.validation_points, 5);
    ASSERT_TRUE(model.max_relative_validation_error);
    EXPECT_LT(*model.max_relative_validation_error, 1e-12);
    ASSERT_TRUE(model.predicted_seconds);
    EXPECT_NEAR(*model.predicted_seconds, 0.004, 1e-15);
    EXPECT_EQ(model.prediction_status, "measured_range");
    EXPECT_EQ(model.sample_counts,
              (std::vector<std::int64_t>{250, 500, 1000, 2000, 4000}));
    EXPECT_EQ(model.min_count, 250);
    EXPECT_EQ(model.max_count, 4000);
}

TEST(BenchModel, UsesMedianOfActualRepetitionDurations)
{
    auto runs = affine();
    for (std::size_t index = 0; index < runs.size(); index += 3)
        runs[index].counters["cpu_seconds_per_operation"].value *= 100;
    const auto model = cpu_model(runs);
    EXPECT_EQ(model.status, "validated");
    EXPECT_NEAR(model.intercept_seconds, 0.001, 1e-15);
    EXPECT_NEAR(model.slope_seconds_per_star, 0.000002, 1e-18);
}

TEST(BenchModel, StableLargeCountsRetainInterceptAndSlope)
{
    std::vector<BenchRun> runs;
    for (const auto count : counts)
        for (std::int64_t repeat = 0; repeat < 2; ++repeat)
        {
            const auto large = 1000000000000000LL + count * 1000000000LL;
            runs.push_back(sample(
                large, 3.0 + static_cast<double>(large) * 1e-12, repeat));
        }
    const auto model = cpu_model(runs);
    ASSERT_EQ(model.status, "validated");
    EXPECT_NEAR(model.intercept_seconds, 3.0, 1e-6);
    EXPECT_NEAR(model.slope_seconds_per_star, 1e-12, 1e-21);
}

TEST(BenchModel, NonnegativeFitUsesConstantBoundaryForSmallNegativeSlope)
{
    auto runs = affine(1, -0.000001);
    const auto model = cpu_model(runs);
    ASSERT_EQ(model.status, "validated");
    EXPECT_EQ(model.slope_seconds_per_star, 0);
    EXPECT_GT(model.intercept_seconds, 0);
}

TEST(BenchModel, NonnegativeFitUsesOriginBoundaryForNegativeIntercept)
{
    const auto model = cpu_model(affine(-0.00001, 0.000002));
    ASSERT_EQ(model.status, "validated");
    EXPECT_EQ(model.intercept_seconds, 0);
    EXPECT_GT(model.slope_seconds_per_star, 0);
}

TEST(BenchModel, RequiresFourDistinctSizesAndTwoRepetitionsAtEverySize)
{
    auto runs = affine();
    runs.resize(9);
    auto model = cpu_model(runs);
    EXPECT_EQ(model.status, "unavailable");
    EXPECT_NE(model.reason.find("four distinct"), std::string::npos);
    runs = affine();
    runs.erase(runs.begin(), runs.begin() + 2);
    model = cpu_model(runs);
    EXPECT_EQ(model.status, "unavailable");
    EXPECT_NE(model.reason.find("two finite positive"), std::string::npos);
}

TEST(BenchModel, FourDistinctSizesAreEnoughForHeldOutValidation)
{
    auto runs = affine();
    runs.resize(12);
    const auto model = cpu_model(runs);
    EXPECT_EQ(model.status, "validated");
    EXPECT_EQ(model.validation_points, 4);
}

TEST(BenchModel, FailedSourceRowInvalidatesGroupEvenWithoutCounters)
{
    auto runs = affine();
    runs.back().skipped = benchmark::internal::SkippedWithError;
    runs.back().counters.clear();
    const auto model = cpu_model(runs, {1000, 1500, false});
    EXPECT_EQ(model.status, "unavailable");
    EXPECT_NE(model.reason.find("source case failed"), std::string::npos);
    EXPECT_FALSE(model.predicted_seconds);
    EXPECT_EQ(model.prediction_reason, model.reason);
}

TEST(BenchModel, MissingNonpositiveAndNonfiniteDurationsInvalidateModel)
{
    for (const auto invalid :
         {0.0, -1.0, std::numeric_limits<double>::infinity(),
          std::numeric_limits<double>::quiet_NaN()})
    {
        auto runs = affine();
        runs.front().counters["cpu_seconds_per_operation"] = invalid;
        EXPECT_EQ(cpu_model(runs).status, "unavailable");
    }
    auto runs = affine();
    runs.front().counters.erase("cpu_seconds_per_operation");
    EXPECT_EQ(cpu_model(runs).status, "unavailable");
}

TEST(BenchModel, NonlinearCurveFailsHeldOutValidation)
{
    auto runs = affine();
    for (auto& run : runs)
    {
        const auto count = static_cast<double>(star_workload(run)->count);
        run.counters["cpu_seconds_per_operation"] = count * 1e-6;
    }
    const auto model = cpu_model(runs);
    EXPECT_EQ(model.status, "unavailable");
    ASSERT_TRUE(model.max_relative_validation_error);
    EXPECT_GT(*model.max_relative_validation_error, 0.1);
    EXPECT_NE(model.reason.find("exceeds 10%"), std::string::npos);
}

TEST(BenchModel, PredictionsAreOptionalAndRespectBothRangeEndpoints)
{
    const auto runs = affine();
    EXPECT_FALSE(cpu_model(runs).predicted_seconds);
    for (const auto count : {250, 4000})
        EXPECT_EQ(cpu_model(runs, {1000, count, false}).prediction_status,
                  "measured_range");
    for (const auto count : {100, 8000})
    {
        EXPECT_FALSE(cpu_model(runs, {1000, count, false}).predicted_seconds);
        const auto allowed = cpu_model(runs, {1000, count, true});
        EXPECT_EQ(allowed.prediction_status, "extrapolated");
        EXPECT_TRUE(allowed.predicted_seconds);
    }
    EXPECT_FALSE(cpu_model(runs, {1000, 0, true}).predicted_seconds);
}

TEST(BenchModel, OverflowingPredictionIsUnavailable)
{
    const auto model =
        cpu_model(affine(1e297, 1e296),
                  {1000, std::numeric_limits<std::int64_t>::max(), true});
    EXPECT_EQ(model.status, "validated");
    EXPECT_FALSE(model.predicted_seconds);
    EXPECT_EQ(model.prediction_status, "unavailable");
}

TEST(BenchModel, FitsGpuFullAndStarAffineButFinalImageConstant)
{
    const auto models = scaling_models(gpu_runs(), {1000, 1500, false});
    ASSERT_EQ(models.size(), 3);
    for (const auto& model : models)
    {
        EXPECT_EQ(model.status, "validated");
        EXPECT_EQ(model.unit, "seconds_per_frame");
        const auto display =
            model.metric == "gpu_display_pass_seconds_per_frame";
        EXPECT_EQ(model.kind, display ? "constant" : "nonnegative_affine");
        if (display)
        {
            EXPECT_DOUBLE_EQ(model.intercept_seconds, 0.0007);
            EXPECT_EQ(model.slope_seconds_per_star, 0);
        }
    }
}

TEST(BenchModel, BaselineSubmissionConstantMustAlsoPassHeldOutValidation)
{
    auto runs = gpu_runs("gpu/production_render");
    auto models = scaling_models(runs, {});
    ASSERT_EQ(models.size(), 2);
    EXPECT_EQ(models.front().metric, "cpu_submission_seconds_per_frame");
    EXPECT_EQ(models.front().status, "validated");
    EXPECT_EQ(models.front().kind, "constant");
    runs.back().counters["cpu_submission_seconds_per_frame"] = 1;
    runs[runs.size() - 2].counters["cpu_submission_seconds_per_frame"] = 1;
    models = scaling_models(runs, {});
    EXPECT_EQ(models.front().status, "unavailable");
}

TEST(BenchModel, ZeroGpuPassRemainsRawButMakesOnlyItsModelUnavailable)
{
    auto runs = gpu_runs();
    runs.front().counters["gpu_display_pass_seconds_per_frame"] = 0;
    const auto models = scaling_models(runs, {});
    for (const auto& model : models)
        EXPECT_EQ(model.status,
                  model.metric == "gpu_display_pass_seconds_per_frame"
                      ? "unavailable"
                      : "validated");
    EXPECT_EQ(
        runs.front().counters.at("gpu_display_pass_seconds_per_frame").value,
        0);
}

TEST(BenchModel, AggregatesNeverImproveOrInvalidateRawModel)
{
    auto runs = affine();
    auto aggregate = runs.front();
    aggregate.run_type = BenchRun::RT_Aggregate;
    aggregate.skipped = benchmark::internal::SkippedWithError;
    aggregate.counters.clear();
    runs.push_back(aggregate);
    EXPECT_EQ(cpu_model(runs).status, "validated");
    EXPECT_TRUE(scaling_models(std::array{aggregate}, {}).empty());
}

TEST(BenchModel, SeparatesProductionTwinkleFlatAndRayGroups)
{
    auto runs = gpu_runs();
    auto twinkle = gpu_runs("gpu/experiment_render_passes/twinkle_identity");
    runs.insert(runs.end(), twinkle.begin(), twinkle.end());
    for (const auto rays : {12, 24})
    {
        auto ray_runs = gpu_runs("gpu/production_render_passes/rays");
        for (auto& run : ray_runs)
            run.run_name.args += "/" + std::to_string(rays);
        runs.insert(runs.end(), ray_runs.begin(), ray_runs.end());
    }
    for (const auto* family :
         {"gpu/experiment_render_passes/flat_profile",
          "gpu/experiment_render_passes/flat_profile_twinkle_identity"})
    {
        const auto flat = gpu_runs(family);
        runs.insert(runs.end(), flat.begin(), flat.end());
    }
    const auto models = scaling_models(runs, {});
    EXPECT_EQ(models.size(), 18);
    for (const auto& model : models)
        EXPECT_EQ(model.status, "validated");
}

TEST(BenchModel, JsonEscapesControlsAndIncludesValidationAndPrediction)
{
    auto runs = affine();
    for (auto& run : runs)
        run.run_name.min_time = "quote\" slash\\ control\n\t\001";
    const auto json = msc::bench::scaling_json(runs, {1000, 8000, true});
    EXPECT_NE(json.find("quote\\\" slash\\\\ control\\u000a\\u0009\\u0001"),
              std::string::npos);
    EXPECT_NE(json.find("\"version\":1"), std::string::npos);
    EXPECT_NE(json.find("\"prediction_count\":8000"), std::string::npos);
    EXPECT_NE(json.find("\"status\":\"extrapolated\""), std::string::npos);
    EXPECT_NE(json.find("\"method\":\"leave_one_size_out\""),
              std::string::npos);
    EXPECT_EQ(json.find('\n'), std::string::npos);
}

TEST(BenchModel, JsonUnavailableNumbersAreNullAndEmptyRunsHaveNoModels)
{
    auto runs = affine();
    runs.front().counters["cpu_seconds_per_operation"] =
        std::numeric_limits<double>::infinity();
    const auto json = msc::bench::scaling_json(runs, {});
    EXPECT_NE(json.find("\"intercept_seconds\":null"), std::string::npos);
    EXPECT_NE(json.find("\"seconds\":null"), std::string::npos);
    EXPECT_EQ(json.find(":inf"), std::string::npos);
    EXPECT_NE(msc::bench::scaling_json({}, {}).find("\"models\":[]"),
              std::string::npos);
}

TEST(BenchModel, ReportAddsNamespacedAnalysisWithoutReplacingNativeRows)
{
    msc::bench::Report report;
    report.set_analysis({1000, 1500, false});
    const auto runs = affine();
    report.ReportRuns(runs);
    const auto json = report.json();
    EXPECT_NE(json.find("\"context\""), std::string::npos);
    EXPECT_NE(json.find("\"benchmarks\""), std::string::npos);
    EXPECT_NE(json.find("\"msc_scaling\""), std::string::npos);
    EXPECT_NE(json.find("\"prediction_count\":1500"), std::string::npos);
    EXPECT_NE(json.find("\"status\":\"measured_range\""), std::string::npos);
    EXPECT_NE(json.find("\"raw_iterations\""), std::string::npos);
    EXPECT_NE(json.find("cpu/icrs_to_enu/4000"), std::string::npos);
    EXPECT_FALSE(report.failed());
}

TEST(BenchModel, CpuAndElapsedBatchMetricsAreFitIndependently)
{
    const auto models = scaling_models(affine(), {1000, 1000, false});
    ASSERT_EQ(models.size(), 2);
    EXPECT_EQ(models[0].metric, "cpu_seconds_per_operation");
    EXPECT_EQ(models[1].metric, "elapsed_seconds_per_operation");
    EXPECT_NEAR(models[1].intercept_seconds, 2 * models[0].intercept_seconds,
                1e-15);
    EXPECT_NEAR(models[1].slope_seconds_per_star,
                2 * models[0].slope_seconds_per_star, 1e-18);
}

TEST(BenchModel, FailedGpuSourceClassifiesAllMetricsWithoutCounters)
{
    auto runs = gpu_runs();
    runs.front().skipped = benchmark::internal::SkippedWithError;
    runs.front().skip_message = "unavailable";
    runs.front().counters.clear();
    const auto models = scaling_models(runs, {});
    ASSERT_EQ(models.size(), 3);
    for (const auto& model : models)
    {
        EXPECT_EQ(model.status, "unavailable");
        EXPECT_NE(model.reason.find("source case failed"), std::string::npos);
    }
}

TEST(BenchModel, AnalysisEnrichmentKeepsNativeRawAggregateAndErrorData)
{
    auto runs = affine();
    auto aggregate = runs.front();
    aggregate.run_type = BenchRun::RT_Aggregate;
    aggregate.aggregate_name = "mean";
    runs.push_back(aggregate);
    auto failed = runs.front();
    failed.skipped = benchmark::internal::SkippedWithError;
    failed.skip_message = "failed source";
    failed.counters.clear();
    runs.push_back(failed);
    msc::bench::Report report;
    report.ReportRuns(runs);
    const auto original = report.json();
    report.set_analysis({1000, 1500, true});
    const auto enriched = report.json();
    ASSERT_NE(original.find("\"msc_scaling\""), std::string::npos);
    EXPECT_EQ(nlohmann::json::parse(original).at("benchmarks"),
              nlohmann::json::parse(enriched).at("benchmarks"));
    EXPECT_NE(enriched.find("\"run_type\": \"aggregate\""), std::string::npos);
    EXPECT_NE(enriched.find("\"real_time\": null"), std::string::npos);
    EXPECT_NE(enriched.find("failed source"), std::string::npos);
    EXPECT_TRUE(report.failed());
}

TEST(BenchModel, FlatFamiliesFitIndependentlyAndMissingSizesPromiseNoValidation)
{
    for (const auto* family :
         {"gpu/experiment_render_passes/flat_profile",
          "gpu/experiment_render_passes/flat_profile_twinkle_identity"})
    {
        auto runs = gpu_runs(family);
        const auto models = scaling_models(runs, {1000, 1500, false});
        ASSERT_EQ(models.size(), 3);
        for (const auto& model : models)
        {
            EXPECT_EQ(model.family, family);
            EXPECT_EQ(model.status, "validated");
            EXPECT_EQ(model.kind,
                      model.metric == "gpu_display_pass_seconds_per_frame"
                          ? "constant"
                          : "nonnegative_affine");
            EXPECT_NE(model.metric, "cpu_submission_seconds_per_frame");
        }
        runs.resize(3); // A configured singleton cannot validate a count fit.
        for (const auto& model : scaling_models(runs, {250, 500, true}))
        {
            EXPECT_EQ(model.status, "unavailable");
            EXPECT_FALSE(model.predicted_seconds);
        }
        runs.front().skipped = benchmark::internal::SkippedWithError;
        runs.front().counters.clear();
        for (const auto& model : scaling_models(runs, {}))
        {
            EXPECT_EQ(model.family, family);
            EXPECT_NE(model.reason.find("source case failed"),
                      std::string::npos);
        }
    }
}

TEST(BenchModels, KernelsGroupByStarInputWithoutInventingFrameScaling)
{
    auto run = sample(1000, 0.001);
    for (const auto* family :
         {"gpu/kernel/project_visibility", "gpu/kernel/twinkle"})
    {
        run.run_name.function_name = family;
        run.run_name.time_type = "manual_time";
        ASSERT_TRUE(star_workload(run));
        EXPECT_EQ(star_workload(run)->count, 1000);
        run.counters["gpu_kernel_seconds_per_evaluation"] = 1e-8;
        EXPECT_TRUE(scaling_models(std::span{&run, 1}, {}).empty());
    }
    run.run_name.function_name = "gpu/kernel/core_halo";
    run.run_name.args = "1280/720";
    EXPECT_FALSE(star_workload(run));
    run.run_name.function_name = "gpu/kernel/rays";
    run.run_name.args = "4/1280/720";
    EXPECT_FALSE(star_workload(run));
}

TEST(BenchModel, RenderConditionsGroupFirstArgumentButNeverFitOrPredict)
{
    const auto legacy = gpu_runs();
    const auto original = scaling_models(legacy, {1000, 1500, true});
    auto mixed = legacy;
    for (const auto* condition :
         {"concentrated", "limitingmag2.5", "resolution"})
    {
        auto added = legacy;
        for (auto& run : added)
        {
            const auto count = star_workload(run)->count;
            run.run_name.function_name =
                std::string{"gpu/render_workloads/render_passes/"} + condition;
            run.run_name.args += std::string{condition} == "resolution"
                ? "/1920/1080"
                : "/1280/720";
            ASSERT_TRUE(star_workload(run));
            EXPECT_EQ(star_workload(run)->count, count);
        }
        EXPECT_TRUE(scaling_models(added, {1000, 1500, true}).empty());
        mixed.insert(mixed.end(), added.begin(), added.end());
    }
    const auto models = scaling_models(mixed, {1000, 1500, true});
    ASSERT_EQ(models.size(), original.size());
    for (std::size_t i = 0; i < models.size(); ++i)
    {
        EXPECT_EQ(models[i].group, original[i].group);
        EXPECT_EQ(models[i].predicted_seconds, original[i].predicted_seconds);
        EXPECT_EQ(models[i].sample_counts, original[i].sample_counts);
    }
}

TEST(BenchModel, RenderConditionGroupingPreservesDimensionsAndExactFamily)
{
    auto run = sample(64, .001);
    run.run_name.function_name =
        "gpu/render_workloads/render_passes/resolution";
    run.run_name.args = "64/1920/1080";
    const auto workload = star_workload(run);
    ASSERT_TRUE(workload);
    EXPECT_EQ(workload->count, 64);
    run.run_name.args = "128/1920/1080";
    EXPECT_EQ(star_workload(run)->group, workload->group);
    run.run_name.args = "64/1280/720";
    EXPECT_NE(star_workload(run)->group, workload->group);
    run.run_name.args = "invalid/1920/1080";
    EXPECT_FALSE(star_workload(run));
    run.run_name.args = "64/1920/1080";
    run.run_name.function_name += "/future";
    EXPECT_FALSE(star_workload(run));
    EXPECT_TRUE(scaling_models(std::array{run}, {64, 128, true}).empty());
}

TEST(BenchModel, StartupFirstArgumentGroupsCountsWithoutChangingLegacyModels)
{
    const auto legacy = affine();
    const auto original = scaling_models(legacy, {1000, 1500, true});
    auto mixed = legacy;
    for (const auto* family : {"cpu/startup/pack_instances",
                               "renderer/startup/instance_buffer_setup"})
    {
        auto added = legacy;
        for (auto& run : added)
        {
            const auto count = star_workload(run)->count;
            run.run_name.function_name = family;
            run.run_name.time_type = "manual_time";
            const auto workload = star_workload(run);
            ASSERT_TRUE(workload);
            EXPECT_EQ(workload->count, count);
        }
        EXPECT_TRUE(scaling_models(added, {1000, 1500, true}).empty());
        mixed.insert(mixed.end(), added.begin(), added.end());
    }
    const auto models = scaling_models(mixed, {1000, 1500, true});
    ASSERT_EQ(models.size(), original.size());
    for (std::size_t i = 0; i < models.size(); ++i)
    {
        EXPECT_EQ(models[i].group, original[i].group);
        EXPECT_EQ(models[i].predicted_seconds, original[i].predicted_seconds);
        EXPECT_EQ(models[i].sample_counts, original[i].sample_counts);
    }
}

TEST(BenchModel, OwnedCountsAreRecognizedWithoutFitsOrPredictions)
{
    BenchRun run;
    run.run_name.function_name = "owned/star_replay";
    run.run_name.args = "250000";
    run.run_name.time_type = "manual_time";
    run.run_name.iterations = "iterations:1";
    run.run_type = BenchRun::RT_Iteration;
    const auto workload = msc::bench::star_workload(run);
    ASSERT_TRUE(workload);
    EXPECT_EQ(workload->count, 250000);
    run.counters["owned_selection_wall_seconds"] = 0.1;
    EXPECT_TRUE(
        scaling_models(std::vector{run}, {250000, 4000000, true}).empty());
}
