#include "cli/scene_stars.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/star.hh>
#include <mystarceiling/core/coordinates/icrs_to_enu.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <cstdint>
#include <span>
#include <vector>

namespace msc::cli
{
    std::vector<render::TrialStar>
    prepare_stars(std::span<const catalogue::CatalogueStar> stars,
                  const core::coordinates::ObserverLocation& observer,
                  core::maths::Angle rotation, HorizonSelection selection)
    {
        std::vector<render::TrialStar> result;
        result.reserve(stars.size());
        for (const auto& entry : stars)
        {
            const auto& star = entry.star();
            const auto enu = icrs_to_enu(star.direction(), observer, rotation);
            if (selection == HorizonSelection::AboveHorizon && enu.z() <= 0)
                continue;
            const auto id = entry.source_id();
            const auto catalogue =
                static_cast<std::uint32_t>(entry.source_catalogue());
            const core::appearance::AnimationKey key{
                static_cast<std::uint32_t>(id),
                static_cast<std::uint32_t>(id >> 32) ^
                    (0x9e3779b9U * catalogue)};
            result.push_back(
                {enu, star.magnitude().gaia_g(), star.colour(), key});
        }
        return result;
    }

    std::vector<render::TrialStar> prepare_above_horizon_stars(
        std::span<const catalogue::CatalogueStar> stars,
        const core::coordinates::ObserverLocation& observer,
        core::maths::Angle rotation)
    {
        return prepare_stars(stars, observer, rotation,
                             HorizonSelection::AboveHorizon);
    }
} // namespace msc::cli
