#pragma once

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/coordinates/icrs_direction.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace msc::bench
{
    inline constexpr std::uint64_t fixture_seed = 0x4d53434d330001ULL;
    inline constexpr const char* fixture_identity = "msc-m3-splitmix-sphere-v1";
    inline constexpr std::size_t replay_frames = 16;
    inline constexpr std::size_t scintillation_batch = 256;

    struct CoordinateInput
    {
        core::coordinates::IcrsDirection direction;
        core::coordinates::ObserverLocation observer;
        core::maths::Angle sidereal;
    };

    struct SceneCounts
    {
        std::size_t submitted{};
        std::size_t above_horizon{};
        std::size_t magnitude_eligible{};
        std::size_t geometric_candidates{};
    };

    [[nodiscard]] std::vector<CoordinateInput> coordinate_fixture(std::size_t);
    [[nodiscard]] core::maths::Vector3 reference_enu(const CoordinateInput&);
    void validate_coordinates(std::span<const CoordinateInput>,
                              std::span<const core::maths::Vector3>);
    [[nodiscard]] std::vector<render::TrialStar> render_fixture(std::size_t);
    [[nodiscard]] SceneCounts scene_counts(std::span<const render::TrialStar>,
                                           const render::TrialSettings&);
    [[nodiscard]] std::array<double, scintillation_batch> scintillation_times();
    [[nodiscard]] std::array<core::appearance::AnimationClock, replay_frames>
    replay_clocks();
} // namespace msc::bench
