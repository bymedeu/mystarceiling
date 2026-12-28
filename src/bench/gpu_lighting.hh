#pragma once

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cstddef>
#include <span>

namespace msc::bench
{
    enum class GpuKernel;

    inline constexpr std::size_t lighting_reference_limit = 256;

    // Bounded, owning expectations computed once from production-packed inputs.
    // validate scans every component, then checks evenly spaced cached samples.
    class LightingReference
    {
    public:
        LightingReference(GpuKernel, std::span<const render::TrialStar>,
                          const render::TrialSettings&);
        // Correctness-only frame seam; timed workloads use the fixed-frame
        // constructor above. No frame or source lifetime escapes construction.
        LightingReference(GpuKernel, std::span<const render::TrialStar>,
                          const render::TrialSettings&,
                          const core::appearance::ScintillationFrame&);
        void validate(std::span<const float>) const;
        [[nodiscard]] std::size_t sample_count() const noexcept;

    private:
        struct Sample
        {
            std::size_t index{};
            std::array<double, 3> expected{}, tolerance{};
        };
        GpuKernel kernel_;
        std::size_t count_{}, components_{}, samples_{};
        double upper_bound_{};
        std::array<Sample, lighting_reference_limit> reference_{};
    };
} // namespace msc::bench
