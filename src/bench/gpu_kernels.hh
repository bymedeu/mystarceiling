#pragma once

#include "appearance_trial_private.hh"
#include "bench/gpu.hh"
#include "bench/gpu_lighting.hh"

#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace msc::bench
{
    struct Workload;
    class Progress;

    enum class GpuKernel
    {
        project_visibility = 1,
        twinkle = 2,
        core_halo = 3,
        rays = 4,
        magnitude_to_flux = 5,
        perceived_colour = 6,
        vertex_light = 7
    };

    inline constexpr std::size_t gpu_kernel_dispatches = 16;
    inline constexpr double gpu_kernel_time_seconds = 17.125;
    inline constexpr double gpu_kernel_exposure_seconds = 1.0 / 30;
    using KernelRay = std::array<float, 4>;

    struct KernelDescriptor
    {
        std::size_t evaluations_per_star{};
        std::size_t output_components{};
        std::span<const char* const> feedback_varyings{};
    };

    [[nodiscard]] KernelDescriptor kernel_descriptor(GpuKernel);
    [[nodiscard]] bool lighting_kernel(GpuKernel) noexcept;
    [[nodiscard]] bool vertex_kernel(GpuKernel) noexcept;
    [[nodiscard]] std::string kernel_vertex_source(GpuKernel);
    [[nodiscard]] std::string kernel_fragment_source(GpuKernel);
    [[nodiscard]] std::vector<render::TrialStar> kernel_fixture(std::size_t);
    [[nodiscard]] std::size_t planned_kernel_bytes(std::size_t);
    [[nodiscard]] double kernel_support(const render::TrialSettings&);
    [[nodiscard]] std::array<double, 6>
    reference_projection(const render::TrialStar&, unsigned corner,
                         const render::TrialSettings&);
    [[nodiscard]] std::array<double, 2>
    reference_core_halo(double x, double y, const render::TrialSettings&);
    [[nodiscard]] double reference_ray(double x, double y, const KernelRay&,
                                       const render::TrialSettings&);
    void validate_kernel_output(GpuKernel, std::span<const render::TrialStar>,
                                const render::TrialSettings&,
                                std::span<const float>,
                                std::span<const KernelRay> = {});

    // Owns one observable output buffer/attachment. Dispatch includes the GL
    // harness and IO; it is not an exclusive shader-instruction timer.
    class KernelWork
    {
    public:
        KernelWork(GpuKernel, std::span<const render::TrialStar>,
                   const render::TrialSettings&);
        KernelWork(const KernelWork&) = delete;
        KernelWork& operator=(const KernelWork&) = delete;
        void dispatch() const;
        [[nodiscard]] std::size_t evaluations() const noexcept;
        [[nodiscard]] std::vector<float> readback() const;
        [[nodiscard]] std::array<KernelRay, 24> ray_inputs() const;
        void validate(std::span<const render::TrialStar>) const;

    private:
        struct Feedback
        {
            GLuint buffer{};
            Feedback() = default;
            Feedback(const Feedback&) = delete;
            Feedback& operator=(const Feedback&) = delete;
            ~Feedback();
        };
        void initialize(std::span<const render::TrialStar>);
        void prepare_feedback();
        void uniforms() const;
        GpuKernel kernel_;
        render::TrialSettings settings_;
        std::size_t evaluations_{}, scalar_count_{};
        GLsizei vertices_per_star_{};
        std::optional<LightingReference> lighting_reference_;
        render::trial::Resources resources_;
        Feedback feedback_;
    };

    void register_gpu_kernel_cases(Metadata&, const Workload&, Progress*);
} // namespace msc::bench
