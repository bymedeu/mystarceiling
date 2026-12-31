#include "gpu_kernels_witness.hh"

#include "appearance_trial_private.hh"
#include "bench/gpu.hh"
#include "bench/gpu_kernels.hh"
#include "bench/gpu_lighting.hh"

#include "appearance_trial_shaders.hh"
#include "bench/cases.hh"
#include "bench/options.hh"
#include "bench/selection.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <gtest/gtest.h>
#include <iterator>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    using msc::bench::GpuKernel;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    namespace bench = msc::bench;
    namespace appearance = msc::core::appearance;

    std::string unwrapped_source(std::string source)
    {
        const std::string define = "#define main msc_production_main\n";
        const auto start = source.find(define);
        if (start == std::string::npos)
            return {};
        source.erase(start, define.size());
        const auto end = source.find("\n#undef main\n");
        return source.substr(0, end);
    }

    class BenchKernelRegistration : public testing::Test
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
        static std::size_t selected(const std::string& filter)
        {
            benchmark::SetBenchmarkFilter(filter);
            std::ostringstream diagnostics;
            return bench::selected_case_count(diagnostics);
        }
    };
} // namespace

TEST(BenchKernelSources, ReusesEntireProductionBodiesWithoutChangingMath)
{
    for (const auto kind :
         {GpuKernel::project_visibility, GpuKernel::twinkle,
          GpuKernel::magnitude_to_flux, GpuKernel::perceived_colour,
          GpuKernel::vertex_light})
        EXPECT_EQ(unwrapped_source(bench::kernel_vertex_source(kind)),
                  msc::render::trial::star_vertex);
    for (const auto kind : {GpuKernel::core_halo, GpuKernel::rays})
        EXPECT_EQ(unwrapped_source(bench::kernel_fragment_source(kind)),
                  msc::render::trial::star_fragment);
    const std::string_view production{msc::render::trial::star_fragment};
    const auto start = production.find("float ray_sum=0.0;");
    const auto end = production.find("    colour=", start);
    const std::string loop{production.substr(start, end - start)};
    const auto rays = bench::kernel_fragment_source(GpuKernel::rays);
    const auto first = rays.find(loop);
    ASSERT_NE(first, std::string::npos);
    EXPECT_NE(rays.find(loop, first + loop.size()), std::string::npos);
}

TEST(BenchKernelSources, LightingWrappersCallSharedHelpersBeforeRejection)
{
    const std::string_view production{msc::render::trial::star_vertex};
    const auto expression = production.find("catalogue_colour*twinkle()");
    ASSERT_NE(expression, std::string_view::npos);
    EXPECT_EQ(production.find("catalogue_colour*twinkle()", expression + 1),
              std::string_view::npos);
    EXPECT_NE(
        production.find("return pow(10.0,-0.4*clamp(magnitude,-30.0,30.0));"),
        std::string_view::npos);
    EXPECT_NE(
        production.find(
            "return perceived_colour(catalogue_colour*twinkle())*brightness*\n"
            "        magnitude_flux();"),
        std::string_view::npos);
    EXPECT_LT(production.find("star_light=vertex_light();"),
              production.find("if(enu.z<=0.0"));
    const std::array kinds{GpuKernel::magnitude_to_flux,
                           GpuKernel::perceived_colour,
                           GpuKernel::vertex_light};
    const std::array calls{"kernel_flux=magnitude_flux();",
                           "kernel_light=perceived_colour(catalogue_colour);",
                           "kernel_light=vertex_light();"};
    for (std::size_t i = 0; i < kinds.size(); ++i)
        EXPECT_NE(bench::kernel_vertex_source(kinds[i]).find(calls[i]),
                  std::string::npos);
}

TEST(BenchKernelSources, DescriptorsPreserveLegacyShapesAndDeclareLightingIo)
{
    const std::array kinds{
        GpuKernel::project_visibility, GpuKernel::twinkle,
        GpuKernel::core_halo,          GpuKernel::rays,
        GpuKernel::magnitude_to_flux,  GpuKernel::perceived_colour,
        GpuKernel::vertex_light};
    const std::array<std::size_t, 7> multiplicity{4, 1, 0, 0, 1, 1, 1};
    const std::array<std::size_t, 7> components{6, 3, 4, 4, 1, 3, 3};
    const std::array<std::size_t, 7> varyings{2, 1, 0, 0, 1, 1, 1};
    for (std::size_t i = 0; i < kinds.size(); ++i)
    {
        const auto descriptor = bench::kernel_descriptor(kinds[i]);
        EXPECT_EQ(descriptor.evaluations_per_star, multiplicity[i]);
        EXPECT_EQ(descriptor.output_components, components[i]);
        EXPECT_EQ(descriptor.feedback_varyings.size(), varyings[i]);
        EXPECT_EQ(bench::vertex_kernel(kinds[i]), multiplicity[i] != 0);
        EXPECT_EQ(bench::lighting_kernel(kinds[i]), i >= 4);
    }
    EXPECT_THROW((void)bench::kernel_descriptor(static_cast<GpuKernel>(0)),
                 std::runtime_error);
}

TEST(BenchKernelReference, ProjectionMatchesIndependentGnomonicPixelGeometry)
{
    TrialSettings settings;
    settings.width = 128;
    settings.height = 64;
    const TrialStar star{{.6, 0, .8}, 6, {}, {}};
    // The production support uniform is packed to float before projection.
    const double support = static_cast<float>(bench::kernel_support(settings));
    for (unsigned corner = 0; corner < 4; ++corner)
    {
        const auto p = bench::reference_projection(star, corner, settings);
        const double sx = corner % 2 == 0 ? -1 : 1;
        const double sy = corner < 2 ? -1 : 1;
        // Centre is 24 pixels right of image centre: f=height/2, x/z=.75.
        EXPECT_NEAR((p[0] / p[3] + 1) * 64, 88 + sx * support,
                    2 * std::numeric_limits<float>::epsilon() * 24);
        EXPECT_NEAR((p[1] / p[3] + 1) * 32, 32 + sy * support, 1e-12);
        EXPECT_EQ(p[2], 0);
        EXPECT_FLOAT_EQ(static_cast<float>(p[3]), .8F);
        EXPECT_FLOAT_EQ(static_cast<float>(p[4]),
                        static_cast<float>(sx * support));
        EXPECT_FLOAT_EQ(static_cast<float>(p[5]),
                        static_cast<float>(sy * support));
    }
}

TEST(BenchKernelReference, RejectsHorizonAndFaintStarsButIncludesLimit)
{
    TrialSettings settings;
    const std::array rejected{TrialStar{{0, 1, 0}, -1, {}, {}},
                              TrialStar{{0, 1, -0x1p-20}, -1, {}, {}},
                              TrialStar{{0, 0, 1}, 6.01, {}, {}}};
    for (const auto& star : rejected)
        for (unsigned corner = 0; corner < 4; ++corner)
        {
            const auto p = bench::reference_projection(star, corner, settings);
            EXPECT_EQ((std::array{p[0], p[1], p[2], p[3]}),
                      (std::array{2., 2., 2., 1.}));
        }
    for (const auto magnitude : {-100., 6.})
    {
        const auto p = bench::reference_projection(
            TrialStar{{0, 1, 0x1p-20}, magnitude, {}, {}}, 0, settings);
        EXPECT_GT(p[3], 0);
        EXPECT_EQ(p[2], 0);
    }
}

TEST(BenchKernelReference, GaussianHasAnalyticPeakSymmetryAndRadialDecay)
{
    TrialSettings settings;
    settings.core_width = settings.halo_width = .5;
    settings.halo_fraction = .25;
    settings.ray_fraction = .25;
    const auto peak = bench::reference_core_halo(0, 0, settings);
    EXPECT_NEAR(peak[0], .75 / std::numbers::pi, 1e-15);
    EXPECT_NEAR(peak[1], .375 / std::numbers::pi, 1e-15);
    const auto axis = bench::reference_core_halo(1, 0, settings);
    const auto rotated = bench::reference_core_halo(0, -1, settings);
    EXPECT_EQ(axis, rotated);
    EXPECT_NEAR(axis[0] / peak[0], std::exp(-1.5), 1e-15);
    EXPECT_NEAR(axis[1] / peak[1], std::exp(-1.5), 1e-15);
}

TEST(BenchKernelReference, RaysAreNormalizedHalfGaussiansWithDirectionAndWeight)
{
    TrialSettings settings;
    settings.ray_length = settings.ray_width = .5;
    const bench::KernelRay east{1, 0, 1, .5};
    const bench::KernelRay north{0, 1, 1, .5};
    const auto peak = bench::reference_ray(0, 0, east, settings);
    EXPECT_NEAR(peak, 1.5 / std::numbers::pi, 1e-15);
    EXPECT_EQ(bench::reference_ray(-1, 0, east, settings), 0);
    EXPECT_NEAR(bench::reference_ray(1, 0, east, settings) / peak,
                std::exp(-1.5), 1e-15);
    EXPECT_EQ(bench::reference_ray(1, .2, east, settings),
              bench::reference_ray(-.2, 1, north, settings));
    const bench::KernelRay twice{1, 0, 1, 1};
    EXPECT_EQ(bench::reference_ray(1, .2, twice, settings),
              2 * bench::reference_ray(1, .2, east, settings));
}

TEST(BenchKernelReference, TwinkleValidationUsesProductionKeysAndAllChannels)
{
    const auto stars = bench::kernel_fixture(37);
    TrialSettings settings;
    const auto frame = appearance::scintillation_frame(17.125, 1.0 / 30);
    std::vector<float> output;
    for (const auto& star : stars)
    {
        const auto uploaded_z = static_cast<float>(star.enu.z());
        const auto gains = appearance::sample_twinkle(
            star.animation_key, frame, uploaded_z, settings.twinkle);
        std::ranges::transform(gains, std::back_inserter(output),
                               [](double gain)
                               { return static_cast<float>(gain); });
    }
    EXPECT_NO_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                  settings, output));
    auto different = stars;
    different.back().animation_key.high ^= 0x80000000U;
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, different,
                                               settings, output),
                 std::runtime_error);
    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        auto corrupt = output;
        corrupt[3 * 33 + channel] += .1F;
        EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                   settings, corrupt),
                     std::runtime_error);
    }
}

TEST(BenchKernelReference, AcceptsRecordedFullSceneNativeTwinkleWitnesses)
{
    TrialSettings settings;
    // Actual transform-feedback readback, not outputs generated by the checker.
    const std::array<float, 12> output{
        1.1701678037643433F, 1.1446927785873413F, 1.1206210851669312F,
        .9420672059059143F,  .8949862122535706F,  .8524724841117859F,
        .9031037092208862F,  .9320429563522339F,  .9377661943435669F,
        1.031410813331604F,  .9771409034729004F,  .8819990158081055F};
    EXPECT_NO_THROW(bench::validate_kernel_output(
        GpuKernel::twinkle, bench::test::twinkle_witnesses, settings, output));
    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        auto corrupt = output;
        // A 0.05% gain corruption remains outside the derived default bound.
        corrupt[9 + channel] += .0005F;
        EXPECT_THROW(bench::validate_kernel_output(
                         GpuKernel::twinkle, bench::test::twinkle_witnesses,
                         settings, corrupt),
                     std::runtime_error);
    }
}

TEST(BenchKernelReference, ErrorEnvelopeDoesNotPermitGainsOutsideModelRange)
{
    const auto stars = bench::kernel_fixture(37);
    TrialSettings settings;
    settings.twinkle = {1, 1, 1};
    const auto frame = appearance::scintillation_frame(
        bench::gpu_kernel_time_seconds, bench::gpu_kernel_exposure_seconds);
    std::vector<float> output;
    for (const auto& star : stars)
    {
        const auto uploaded_z = static_cast<float>(star.enu.z());
        const auto gains = appearance::sample_twinkle(
            star.animation_key, frame, uploaded_z, settings.twinkle);
        std::ranges::transform(gains, std::back_inserter(output),
                               [](double gain)
                               { return static_cast<float>(gain); });
    }
    ASSERT_NO_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                  settings, output));
    const auto high =
        std::ranges::find_if(output, [](float gain) { return gain > 1.8999F; });
    ASSERT_NE(high, output.end());
    *high = 1.9001F;
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                               settings, output),
                 std::runtime_error);
    *high = 1.9F;
    const auto low =
        std::ranges::find_if(output, [](float gain) { return gain < .1001F; });
    ASSERT_NE(low, output.end());
    *low = .0999F;
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                               settings, output),
                 std::runtime_error);
}

TEST(BenchKernelReference, TwinkleFailureReportsIndexChannelInputsAndBound)
{
    TrialSettings settings;
    settings.twinkle.strength = 0;
    std::array<float, 12> output;
    output.fill(1);
    output[11] = std::numeric_limits<float>::quiet_NaN();
    try
    {
        bench::validate_kernel_output(GpuKernel::twinkle,
                                      bench::test::twinkle_witnesses, settings,
                                      output);
        FAIL() << "Nonfinite blue gain accepted";
    }
    catch (const std::runtime_error& error)
    {
        const std::string message{error.what()};
        for (const auto* detail :
             {"index=3", "channel=2", "actual=", "expected=1",
              "tolerance=", "key=(1926706914, 37160708)",
              "packed_z=", "strength=0", "zenith_fraction=0.25",
              "colour_delay=", "seconds=17.125", "exposure="})
            EXPECT_NE(message.find(detail), std::string::npos) << message;
    }
}

TEST(BenchKernelReference,
     RejectsWrongLengthsNonfiniteAndInvalidValidationInputs)
{
    const auto stars = bench::kernel_fixture(1);
    TrialSettings settings;
    std::vector<float> output(3, 1);
    settings.twinkle.strength = 0;
    EXPECT_NO_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                  settings, output));
    output.push_back(1);
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                               settings, output),
                 std::runtime_error);
    output.resize(3);
    for (const auto value : {std::numeric_limits<float>::quiet_NaN(),
                             std::numeric_limits<float>::infinity(), -.5F})
    {
        output[1] = value;
        EXPECT_THROW(bench::validate_kernel_output(GpuKernel::twinkle, stars,
                                                   settings, output),
                     std::runtime_error);
    }
    settings.width = -1;
    EXPECT_THROW(bench::validate_kernel_output(GpuKernel::core_halo, {},
                                               settings, output),
                 std::runtime_error);
}

TEST(BenchKernelMemory,
     IncludesFeedbackReadbackAndRejectsOverflowBeforeAllocation)
{
    constexpr std::size_t image = 1280 * 720 * 4 * sizeof(float);
    const auto bytes = bench::planned_kernel_bytes(1000000);
    EXPECT_GE(bytes, 1000000 * (sizeof(TrialStar) + 2 * 24 * sizeof(float)));
    EXPECT_GE(bench::planned_kernel_bytes(1), 2 * image);
    for (const std::size_t count : {1U, 256U, 1000000U})
    {
        const auto lighting_peak = count *
                (sizeof(TrialStar) + msc::render::trial::instance_stride() +
                 2 * 3 * sizeof(float)) +
            image + sizeof(bench::LightingReference);
        EXPECT_GE(bench::planned_kernel_bytes(count), lighting_peak);
    }
    EXPECT_GE(bench::planned_workload_bytes(1000000), bytes);
    EXPECT_THROW((void)bench::planned_kernel_bytes(
                     std::numeric_limits<std::size_t>::max()),
                 std::runtime_error);
    auto args = bench::parse_arguments(std::vector<std::string>{
        "--benchmark_counts=1000000", "--benchmark_memory_budget_mib=128"});
    args.extrapolation = "false";
    EXPECT_THROW((void)bench::resolve_workload(args), std::runtime_error);
    args.counts = "1";
    args.memory_budget_mib = "9223372036854775807";
    EXPECT_THROW((void)bench::resolve_workload(args), std::runtime_error);
    const auto metadata = bench::workload_metadata(bench::default_workload());
    EXPECT_NE(metadata.at("msc_workload_allocation_scope").find("feedback"),
              std::string::npos);
}

TEST_F(BenchKernelRegistration,
       SevenDefaultCasesHaveExactNativeNamesWithoutGlWork)
{
    bench::Metadata metadata;
    bench::register_gpu_kernel_cases(metadata, bench::default_workload(),
                                     nullptr);
    EXPECT_EQ(selected("."), 7);
    for (const auto* name :
         {"project_visibility/1000000", "twinkle/1000000", "core_halo/1280/720",
          "rays/4/1280/720", "magnitude_to_flux/1000000",
          "perceived_colour/1000000", "vertex_light/1000000"})
        EXPECT_EQ(
            selected("^gpu/kernel/" + std::string{name} + "/manual_time$"), 1);
    EXPECT_TRUE(metadata.empty());
}

TEST_F(BenchKernelRegistration, OnlyVertexKernelsScaleWithSelectedCounts)
{
    auto workload = bench::default_workload();
    workload.counts = {16, 32, 64};
    bench::Metadata metadata;
    bench::register_cases(metadata, workload);
    EXPECT_EQ(selected("."), 10 * 3 + 5);
    EXPECT_EQ(selected("^gpu/kernel/project_visibility/"), 3);
    EXPECT_EQ(selected("^gpu/kernel/twinkle/"), 3);
    EXPECT_EQ(selected("^gpu/kernel/magnitude_to_flux/"), 3);
    EXPECT_EQ(selected("^gpu/kernel/perceived_colour/"), 3);
    EXPECT_EQ(selected("^gpu/kernel/vertex_light/"), 3);
    EXPECT_EQ(selected("^gpu/kernel/core_halo/"), 1);
    EXPECT_EQ(selected("^gpu/kernel/rays/"), 1);
    EXPECT_TRUE(metadata.empty());
}
