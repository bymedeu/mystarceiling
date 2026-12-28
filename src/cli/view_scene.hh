#pragma once

#include "cli/scene_stars.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <span>
#include <vector>

namespace msc::cli
{
    struct ViewScene
    {
        std::vector<render::TrialStar> stars;
        render::TrialSettings settings;
        render::PlaybackView playback{};
    };

    [[nodiscard]] ViewScene
    make_view_scene(std::span<const catalogue::CatalogueStar> stars,
                    const core::coordinates::ObserverLocation& observer,
                    core::maths::Angle earth_rotation,
                    HorizonSelection = HorizonSelection::AboveHorizon);
} // namespace msc::cli
