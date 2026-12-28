#include "appearance_trial_benchmark.hh"
#include "appearance_trial_shaders.hh"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>

namespace
{
    using msc::render::trial::BenchmarkShader;
    namespace trial = msc::render::trial;
} // namespace

TEST(BenchShaderSelection, FourProgramsPreserveProductionAndExistingIdentities)
{
    EXPECT_EQ(static_cast<int>(BenchmarkShader::production), 0);
    EXPECT_EQ(static_cast<int>(BenchmarkShader::twinkle_identity), 1);
    EXPECT_EQ(static_cast<int>(BenchmarkShader::flat_profile), 2);
    EXPECT_EQ(static_cast<int>(BenchmarkShader::flat_profile_twinkle_identity),
              3);
    const auto production =
        trial::benchmark_vertex_source(BenchmarkShader::production);
    EXPECT_EQ(production, trial::star_vertex);
    EXPECT_EQ(trial::benchmark_vertex_source(BenchmarkShader::flat_profile),
              production);
    std::string expected{trial::star_vertex};
    const std::string_view gain = "catalogue_colour*twinkle()";
    const auto offset = expected.find(gain);
    ASSERT_NE(offset, std::string::npos);
    expected.replace(offset, gain.size(), "catalogue_colour*vec3(1.0)");
    EXPECT_EQ(trial::benchmark_vertex_source(BenchmarkShader::twinkle_identity),
              expected);
    EXPECT_EQ(trial::benchmark_vertex_source(
                  BenchmarkShader::flat_profile_twinkle_identity),
              expected);
    for (const auto variant :
         {BenchmarkShader::production, BenchmarkShader::twinkle_identity})
        EXPECT_EQ(trial::benchmark_fragment_source(variant),
                  trial::star_fragment);
    EXPECT_STREQ(
        trial::benchmark_fragment_source(BenchmarkShader::flat_profile),
        trial::benchmark_fragment_source(
            BenchmarkShader::flat_profile_twinkle_identity));
}

TEST(BenchShaderSelection, FlatFragmentKeepsLightAndParametrizesFullQuadDensity)
{
    const std::string_view source{
        trial::benchmark_fragment_source(BenchmarkShader::flat_profile)};
    EXPECT_NE(source.find("flat in vec3 star_light;"), source.npos);
    EXPECT_NE(source.find("uniform float support_radius;"), source.npos);
    EXPECT_NE(source.find("1.0/(4.0*support_radius*support_radius)"),
              source.npos);
    EXPECT_NE(source.find("vec4(star_light*density,0.0)"), source.npos);
    for (const auto* removed : {"pixel_width(", "gaussian(", "ray_profile(",
                                "discard", "gl_FragCoord"})
        EXPECT_EQ(source.find(removed), source.npos) << removed;
    constexpr std::array names{"production", "twinkle_identity", "flat_profile",
                               "flat_profile_twinkle_identity"};
    for (std::size_t index = 0; index < names.size(); ++index)
        EXPECT_STREQ(
            trial::shader_identity(static_cast<BenchmarkShader>(index)),
            names[index]);
}
