#include "cli/view_scene.hh"
#include "cli/scene_stars.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <span>

namespace msc::cli
{
    ViewScene
    make_view_scene(std::span<const catalogue::CatalogueStar> stars,
                    const core::coordinates::ObserverLocation& observer,
                    core::maths::Angle earth_rotation,
                    HorizonSelection selection)
    {
        ViewScene scene;
        scene.settings.twinkle.strength *= 1.15;
        scene.stars = prepare_stars(stars, observer, earth_rotation, selection);
        return scene;
    }
} // namespace msc::cli
