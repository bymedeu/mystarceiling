#pragma once

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <span>
#include <vector>

namespace msc::cli
{
    enum class HorizonSelection
    {
        AboveHorizon,
        AllDirections
    };

    [[nodiscard]] std::vector<render::TrialStar>
    prepare_above_horizon_stars(std::span<const catalogue::CatalogueStar>,
                                const core::coordinates::ObserverLocation&,
                                core::maths::Angle rotation);

    [[nodiscard]] std::vector<render::TrialStar>
    prepare_stars(std::span<const catalogue::CatalogueStar>,
                  const core::coordinates::ObserverLocation&,
                  core::maths::Angle rotation, HorizonSelection);
} // namespace msc::cli
