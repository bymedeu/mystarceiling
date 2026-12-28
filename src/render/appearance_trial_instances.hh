#pragma once

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <span>
#include <vector>

namespace msc::render::trial
{
    struct Resources;

    // Production instance ABI; keep field types and ordering unchanged.
    struct Instance
    {
        std::array<float, 3> enu{};
        float magnitude{};
        core::astronomy::LinearRgb8 colour;
        core::appearance::AnimationKey key;
    };

    [[nodiscard]] std::vector<Instance>
        pack_instances(std::span<const TrialStar>);
    [[nodiscard]] bool valid_stars(std::span<const TrialStar>);
    // Requires fresh Resources and a live context. The caller checks GL errors;
    // Resources owns any names allocated before a partial failure.
    void upload_instances(Resources&, std::span<const Instance>);
} // namespace msc::render::trial
