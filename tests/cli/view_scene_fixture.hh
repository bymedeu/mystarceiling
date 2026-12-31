#pragma once

#include "cli/view_scene.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/coordinates/longitude.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <mystarceiling/core/time/julian_date.hh>
#include <span>

namespace msc::cli::test
{
    inline ViewScene
    toulouse_scene(std::span<const catalogue::CatalogueStar> stars)
    {
        using core::coordinates::Latitude;
        using core::coordinates::Longitude;
        using core::coordinates::ObserverLocation;
        using core::maths::Angle;
        const ObserverLocation observer{
            Latitude::try_from(Angle::from_degrees(43.6045)).value(),
            Longitude::try_from(Angle::from_degrees(1.4440)).value()};
        const auto rotation = core::time::earth_rotation_angle(
            core::time::JulianDate{2457388.5, 0.0});
        return make_view_scene(stars, observer, rotation);
    }
} // namespace msc::cli::test
