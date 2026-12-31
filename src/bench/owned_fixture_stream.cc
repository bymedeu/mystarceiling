#include "bench/owned_fixture_private.hh"

#include "bench/fixtures.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/core/astronomy/star.hh>
#include <mystarceiling/core/astronomy/stellar_measurements.hh>
#include <mystarceiling/core/coordinates/declination.hh>
#include <mystarceiling/core/coordinates/icrs_direction.hh>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/coordinates/longitude.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/coordinates/proper_motion.hh>
#include <mystarceiling/core/coordinates/right_ascension.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <mystarceiling/core/time/julian_date.hh>
#include <mystarceiling/core/time/reference_epoch.hh>

#include <cmath>
#include <cstdint>
#include <numbers>

namespace msc::bench
{
    using catalogue::CatalogueStar;
    using core::coordinates::Declination;
    using core::coordinates::IcrsDirection;
    using core::coordinates::ObserverLocation;
    using core::coordinates::RightAscension;
    using core::maths::Angle;

    namespace
    {
        std::uint64_t bits(std::uint64_t& state)
        {
            auto value = (state += 0x9e3779b97f4a7c15ULL);
            value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
            value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
            return value ^ (value >> 31U);
        }

        double unit(std::uint64_t& state)
        {
            return static_cast<double>(bits(state) >> 11U) * 0x1.0p-53;
        }

        IcrsDirection direction(std::uint64_t& state)
        {
            // Uniform RA and sin(dec) give isotropic ICRS directions.
            const auto ra =
                Angle::from_radian(2 * std::numbers::pi * unit(state));
            const auto dec = Angle::from_radian(std::asin(2 * unit(state) - 1));
            return {RightAscension::try_from(ra).value(),
                    Declination::try_from(dec).value()};
        }

        CatalogueStar candidate(std::uint64_t& state)
        {
            const auto position = direction(state);
            const auto magnitude = -1 + 9 * unit(state);
            const core::astronomy::LinearRgb8 colour{
                static_cast<std::uint8_t>(bits(state) & 255U),
                static_cast<std::uint8_t>(bits(state) & 255U),
                static_cast<std::uint8_t>(bits(state) & 255U)};
            const auto id = bits(state);
            const auto source = (bits(state) & 1U) == 0
                ? catalogue::CatalogueSource::GaiaDr3
                : catalogue::CatalogueSource::Hipparcos2;
            const auto motion = core::coordinates::ProperMotion::
                                    try_from_milliarcseconds_per_year(0)
                                        .value();
            return {id, source,
                    core::astronomy::Star{
                        core::time::ReferenceEpoch::try_from_julian_year(2016)
                            .value(),
                        position,
                        {motion, motion},
                        core::astronomy::Parallax::try_from_milliarcseconds(1)
                            .value(),
                        core::astronomy::ApparentMagnitude::try_from_gaia_g(
                            magnitude)
                            .value(),
                        colour}};
        }
    } // namespace

    ObserverLocation owned_observer()
    {
        return {
            core::coordinates::Latitude::try_from(Angle::from_degrees(43.6045))
                .value(),
            core::coordinates::Longitude::try_from(Angle::from_degrees(1.4440))
                .value()};
    }

    Angle owned_rotation()
    {
        return core::time::earth_rotation_angle(
            core::time::JulianDate{2457388.5, 0.0});
    }

    CatalogueStar OwnedFixtureStream::next()
    {
        for (;;)
        {
            auto result = candidate(state_);
            const auto expected =
                reference_enu({result.star().direction(), owned_observer(),
                               owned_rotation()});
            // Certify the sign using the established independent rotation error
            // envelope. This rejection belongs only to fixture generation.
            if (result.source_id() != 0 &&
                std::abs(expected.z()) > owned_coordinate_tolerance)
                return result;
        }
    }
} // namespace msc::bench
