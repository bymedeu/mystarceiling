#include "bench/legend.hh"

#include <gtest/gtest.h>

#include <initializer_list>
#include <string>

TEST(BenchLegend, DefinesStatisticsUnitsAndUnavailableResults)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term :
         {"CPU ns/op", "Elapsed ns/op", "CPU ops/s", "Elapsed ops/s",
          "CPU time CV %", "Elapsed time CV %", "sample standard deviation",
          "before taking", "zero duration", "failed repetition",
          "7 repetitions"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
    EXPECT_EQ(text.find('\033'), std::string::npos);
}

TEST(BenchLegend, ExplainsSharedWavesExposureAndOffscreenStages)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term :
         {"24 shared waves", "frequency (Hz) = oscillation speed",
          "phase (cycles) = current position", "amplitude =", "256 frames",
          "not achieved FPS", "offscreen HDR", "tone mapping", "sRGB",
          "not Qt UI", "formerly Full", "submission starvation"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, DefinesCountSelectionPredictionsAndHistoryDirection)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term :
         {"--benchmark_reference", "--benchmark_counts",
          "--benchmark_memory_budget_mib", "--benchmark_predict",
          "--benchmark_allow_extrapolation", "leave-one-size-out", "<=10%",
          "every selected size", "msc_scaling", "Lower duration",
          "higher throughput", "rate CVs differ", "no other arguments"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, DefinesKernelAndResponsiveComparisonBoundaries)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term : {"ns/evaluation", "four vertices", "one 24-wave",
                             "--benchmark_console_width", "COLUMNS",
                             "absent baseline", "Other workloads"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, ExplainsHumanGroupsStreakFluxAndTwinkleLabels)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term : {"CPU preparation",
                             "Normal rendering",
                             "Overall timing",
                             "Stage timings",
                             "Rendering experiments",
                             "GPU calculation throughput",
                             "isolated kernels",
                             "Normal render",
                             "12 light streaks",
                             "24 light streaks",
                             "Twinkle off",
                             "Uniform star shape",
                             "Uniform + twinkle off",
                             "Project + reject",
                             "Per-star twinkle",
                             "Core + halo 1280x720",
                             "streak sum 1280x720",
                             "Prepare twinkle 1/30 s",
                             "Prepare twinkle 1/60 s",
                             "seconds (s)",
                             "one-sided elongated light spokes",
                             "not light paths",
                             "4 arms",
                             "4% ray light fraction",
                             "normalized ray weights",
                             "3/6 times",
                             "fraction settings are unchanged",
                             "130.0s",
                             "no bar or ETA"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
    for (const auto* obsolete : {"Prod=", "Gain=1=", "exposure_1_"})
        EXPECT_EQ(text.find(obsolete), std::string::npos) << obsolete;
}

TEST(BenchLegend, DefinesOptionalRenderingConditionsAndScientificBoundary)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term : {"Concentrated positions",
                             "Magnitude limit 2.5",
                             "1920x1080",
                             "--benchmark_experiments=LIST",
                             "10*C+5 cases (15",
                             "18*C+7",
                             "105 ordinary timing records",
                             "175",
                             "rays:N, concentrated, magnitude-2.5, "
                             "resolution-1920x1080, twinkle-off",
                             "uniform-shape, uniform-shape-twinkle-off",
                             "defaults to []",
                             "without CPU submission",
                             "40x40-pixel",
                             "not measured fragments",
                             "no fitted",
                             "first argument N",
                             "legacy cases",
                             "new only",
                             "3..24",
                             "calibrated diffraction"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, StartupExplainsScopedCpuAndOverlappingCompletedHostWallSetup)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term :
         {"CPU instance packing", "Return wall ms/setup",
          "Completed wall ms/setup", "CPU ns/star", "Wall ns/star",
          "CPU stars/s", "Wall stars/s", "Zero CPU duration", "do not add them",
          "GL_STATIC_DRAW", "19 overlaps/53 metrics",
          "2 new-only cases/6 metrics", "M3 attribution remains incomplete"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, DefinesAllLightingCasesTheirIdentitiesAndMeasurementLimits)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term : {"Magnitude to flux",
                             "Colour adjustment",
                             "Combined star light",
                             "gpu/kernel/magnitude_to_flux/{N}/manual_time",
                             "gpu/kernel/perceived_colour/{N}/manual_time",
                             "gpu/kernel/vertex_light/{N}/manual_time",
                             "pow(10.0,-0.4*clamp(magnitude,-30.0,30.0))",
                             "1-smoothstep(1,5,magnitude)",
                             "(0.2126,0.7152,0.0722)",
                             "(perceived_colour(catalogue_colour*twinkle())*"
                             "brightness)*magnitude_flux()",
                             "one scalar float",
                             "one RGB triplet",
                             "brightness and flux scaling",
                             "before projection/rejection",
                             "below-horizon",
                             "normalized RGB8 is linear",
                             "16N evaluations",
                             "17.125 s",
                             "overwriting scalar/RGB feedback",
                             "GPU ns/eval",
                             "GPU eval/s",
                             "GPU time CV %",
                             "Batch GPU ms",
                             "<=256",
                             "<=128",
                             "untimed",
                             "Finite unsampled",
                             "Native-pow",
                             "failed qualification",
                             "fingerprints may differ",
                             "all 21 overlaps",
                             "three new-only rows",
                             "24-case reports"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}

TEST(BenchLegend, OwnedReplaySeparatesTimeMemoryAndRepresentationContracts)
{
    const auto text = msc::bench::benchmark_legend();
    for (const auto* term : {"stars/selection_to_render/v1",
                             "Stars only",
                             "clear_refs=5",
                             "10 ms",
                             "above-horizon output submitted to the renderer",
                             "16 independent",
                             "Observed process RAM",
                             "resident set size",
                             "Before loading",
                             "Catalogue loaded",
                             "After selection",
                             "First frame ready",
                             "After warmed frames",
                             "Peak during replay",
                             "Declared data footprint",
                             "Reserved scene capacity",
                             "Requested upload payload",
                             "Bytes/loaded star",
                             "Bytes/retained star",
                             "same N",
                             "no historical RAM"})
        EXPECT_NE(text.find(term), std::string::npos) << term;
}
