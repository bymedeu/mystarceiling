#include "bench/gpu_kernels.hh"

#include "appearance_trial_shaders.hh"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace msc::bench
{
    namespace
    {
        constexpr auto grid_vertex = R"glsl(
#version 330 core
uniform float support_radius;
out vec2 pixel_offset;
void main() {
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2)*2.0-1.0;
    pixel_offset=p*support_radius;
    gl_Position=vec4(p,0.0,1.0);
}
)glsl";
        constexpr auto unused_fragment = R"glsl(
#version 330 core
out vec4 colour;
void main() { colour=vec4(0.0); }
)glsl";
        constexpr auto twinkle_main = R"glsl(
out vec3 kernel_gain;
void main() {
    kernel_gain=twinkle();
    gl_Position=vec4(0.0,0.0,0.0,1.0);
}
)glsl";
        constexpr auto flux_main = R"glsl(
out float kernel_flux;
void main() {
    kernel_flux=magnitude_flux();
    gl_Position=vec4(0.0,0.0,0.0,1.0);
}
)glsl";
        constexpr auto colour_main = R"glsl(
out vec3 kernel_light;
void main() {
    kernel_light=perceived_colour(catalogue_colour);
    gl_Position=vec4(0.0,0.0,0.0,1.0);
}
)glsl";
        constexpr auto light_main = R"glsl(
out vec3 kernel_light;
void main() {
    kernel_light=vertex_light();
    gl_Position=vec4(0.0,0.0,0.0,1.0);
}
)glsl";
        constexpr auto gaussian_main = R"glsl(
void main() {
    float core=(1.0-halo_fraction-ray_fraction)*gaussian(core_width);
    float halo=halo_fraction*gaussian(halo_width);
    colour=vec4(core,halo,core+halo,1.0);
}
)glsl";

        std::string renamed_main(std::string_view production)
        {
            std::string result{production};
            const auto version = result.find("#version 330 core\n");
            if (version == std::string::npos)
                throw std::runtime_error("Kernel source version unavailable");
            result.insert(version +
                              std::string_view{"#version 330 core\n"}.size(),
                          "#define main msc_production_main\n");
            result += "\n#undef main\n";
            return result;
        }

        std::string ray_main()
        {
            const std::string_view source{render::trial::star_fragment};
            const auto begin = source.find("float ray_sum=0.0;");
            const auto end = source.find("    colour=", begin);
            if (begin == std::string_view::npos ||
                end == std::string_view::npos)
                throw std::runtime_error("Production ray loop unavailable");
            // Reuse the production loop as well as ray_profile(), rather than
            // maintaining a second implementation of its calculation.
            return "void main() {\n" +
                std::string{source.substr(begin, end - begin)} +
                "colour=vec4(ray_sum,0.0,0.0,1.0);\n}\n";
        }
    } // namespace

    KernelDescriptor kernel_descriptor(GpuKernel kernel)
    {
        static constexpr std::array projection{"gl_Position", "pixel_offset"};
        static constexpr std::array twinkle{"kernel_gain"};
        static constexpr std::array flux{"kernel_flux"};
        static constexpr std::array light{"kernel_light"};
        switch (kernel)
        {
        case GpuKernel::project_visibility:
            return {4, 6, projection};
        case GpuKernel::twinkle:
            return {1, 3, twinkle};
        case GpuKernel::core_halo:
        case GpuKernel::rays:
            return {0, 4, {}};
        case GpuKernel::magnitude_to_flux:
            return {1, 1, flux};
        case GpuKernel::perceived_colour:
        case GpuKernel::vertex_light:
            return {1, 3, light};
        }
        throw std::runtime_error("Invalid GPU kernel kind");
    }

    bool lighting_kernel(GpuKernel kernel) noexcept
    {
        return kernel >= GpuKernel::magnitude_to_flux &&
            kernel <= GpuKernel::vertex_light;
    }

    bool vertex_kernel(GpuKernel kernel) noexcept
    {
        return kernel == GpuKernel::project_visibility ||
            kernel == GpuKernel::twinkle || lighting_kernel(kernel);
    }

    std::string kernel_vertex_source(GpuKernel kernel)
    {
        if (!vertex_kernel(kernel))
            return grid_vertex;
        auto source = renamed_main(render::trial::star_vertex);
        if (kernel == GpuKernel::twinkle)
            return source + twinkle_main;
        if (kernel == GpuKernel::magnitude_to_flux)
            return source + flux_main;
        if (kernel == GpuKernel::perceived_colour)
            return source + colour_main;
        if (kernel == GpuKernel::vertex_light)
            return source + light_main;
        // Only position/offset are captured. Unused stellar-light calculations
        // are removable, while projection and shader rejection remain exact.
        return source + "void main() { msc_production_main(); }\n";
    }

    std::string kernel_fragment_source(GpuKernel kernel)
    {
        if (vertex_kernel(kernel))
            return unused_fragment;
        return renamed_main(render::trial::star_fragment) +
            (kernel == GpuKernel::core_halo ? gaussian_main : ray_main());
    }
} // namespace msc::bench
