#pragma once

#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/owned.hh"

#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace msc::bench
{
    struct OwnedFootprint
    {
        std::size_t catalogue_size{}, catalogue_capacity{};
        std::size_t scene_size{}, scene_capacity{}, packed_capacity{};
    };
    struct OwnedTiming
    {
        double selection_wall{}, selection_cpu{}, preparation{}, outer{};
        std::array<double, replay_frames> frames{};
    };
    [[nodiscard]] nlohmann::json
    owned_settings_json(const render::TrialSettings&);
    [[nodiscard]] nlohmann::json
    owned_footprint_json(const OwnedFootprint&, const render::TrialSettings&,
                         std::uint64_t file_bytes);
    [[nodiscard]] nlohmann::json owned_timing_json(const OwnedTiming&);
    void validate_owned_gpu(const render::trial::Resources&,
                            std::span<const render::TrialStar>);
    void owned_complete_frame(render::trial::Resources&,
                              const render::trial::State&);
} // namespace msc::bench
