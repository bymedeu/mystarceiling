#pragma once

#include "appearance_trial_shaders.hh"

#include <stdexcept>
#include <string>
#include <string_view>

namespace msc::render::trial
{
    // Only benchmark and correctness-test callers select this experiment.
    // Production initialization and the default GLSL bytes remain unchanged.
    enum class BenchmarkShader
    {
        production = 0,
        twinkle_identity = 1,
        flat_profile = 2,
        flat_profile_twinkle_identity = 3
    };

    inline const char* shader_identity(BenchmarkShader variant)
    {
        switch (variant)
        {
        case BenchmarkShader::production:
            return "production";
        case BenchmarkShader::twinkle_identity:
            return "twinkle_identity";
        case BenchmarkShader::flat_profile:
            return "flat_profile";
        case BenchmarkShader::flat_profile_twinkle_identity:
            return "flat_profile_twinkle_identity";
        }
        throw std::logic_error("Unknown benchmark shader");
    }

    inline bool flat_profile(BenchmarkShader variant)
    {
        return variant == BenchmarkShader::flat_profile ||
            variant == BenchmarkShader::flat_profile_twinkle_identity;
    }

    inline const char* benchmark_fragment_source(BenchmarkShader variant)
    {
        // Continuous, unclipped square integral equals star_light. Raster
        // coverage and clipping do not guarantee an exact pixel-sum flux.
        static constexpr const char* flat_fragment = R"glsl(
#version 330 core
flat in vec3 star_light;
uniform float support_radius;
out vec4 colour;
void main() {
    float density=1.0/(4.0*support_radius*support_radius);
    colour=vec4(star_light*density,0.0);
}
)glsl";
        return flat_profile(variant) ? flat_fragment : star_fragment;
    }

    inline std::string benchmark_vertex_source(BenchmarkShader variant)
    {
        std::string source{star_vertex};
        if (variant == BenchmarkShader::production ||
            variant == BenchmarkShader::flat_profile)
            return source;
        constexpr std::string_view original = "catalogue_colour*twinkle()";
        const auto offset = source.find(original);
        if (offset == std::string::npos ||
            source.find(original, offset + original.size()) !=
                std::string::npos)
            throw std::logic_error("Expected one production twinkle gain");
        source.replace(offset, original.size(), "catalogue_colour*vec3(1.0)");
        return source;
    }
} // namespace msc::render::trial
