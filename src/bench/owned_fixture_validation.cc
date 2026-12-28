#include "bench/owned_fixture_private.hh"

#include "bench/fixtures.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/star.hh>
#include <mystarceiling/core/astronomy/stellar_measurements.hh>
#include <mystarceiling/core/coordinates/proper_motion.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace msc::bench
{
    namespace
    {
        bool same_input_fields(const catalogue::CatalogueStar& a,
                               const catalogue::CatalogueStar& b)
        {
            return a.source_id() == b.source_id() &&
                a.source_catalogue() == b.source_catalogue() &&
                a.star().reference_epoch().julian_year() == 2016 &&
                a.star().magnitude().gaia_g() ==
                b.star().magnitude().gaia_g() &&
                a.star().colour() == b.star().colour() &&
                a.star().parallax().milliarcseconds() == 1 &&
                a.star()
                    .proper_motion()
                    .right_ascension_cos_declination
                    .milliarcseconds_per_year() == 0 &&
                a.star()
                    .proper_motion()
                    .declination.milliarcseconds_per_year() == 0;
        }

        void validate_survivor(const catalogue::CatalogueStar& input,
                               const core::maths::Vector3& expected,
                               const render::TrialStar& actual)
        {
            const auto error =
                std::max({std::abs(expected.x() - actual.enu.x()),
                          std::abs(expected.y() - actual.enu.y()),
                          std::abs(expected.z() - actual.enu.z())});
            const auto norm = actual.enu.x() * actual.enu.x() +
                actual.enu.y() * actual.enu.y() +
                actual.enu.z() * actual.enu.z();
            const auto high =
                static_cast<std::uint32_t>(input.source_id() >> 32U) ^
                (0x9e3779b9U *
                 static_cast<std::uint32_t>(input.source_catalogue()));
            if (!std::isfinite(error) || !std::isfinite(norm) ||
                error > owned_coordinate_tolerance ||
                std::abs(norm - 1) > owned_coordinate_tolerance ||
                actual.enu.z() <= 0 ||
                actual.magnitude != input.star().magnitude().gaia_g() ||
                actual.colour != input.star().colour() ||
                actual.animation_key.low !=
                    static_cast<std::uint32_t>(input.source_id()) ||
                actual.animation_key.high != high)
                throw std::runtime_error(
                    "Owned survivor field/order/coordinate mismatch");
        }
    } // namespace

    void validate_owned_input(std::span<const catalogue::CatalogueStar> inputs)
    {
        OwnedFixtureStream stream;
        for (const auto& input : inputs)
        {
            const auto expected = stream.next();
            if (!same_input_fields(input, expected))
                throw std::runtime_error(
                    "Owned fixture input field/order mismatch");
            const auto actual_direction =
                input.star().direction().to_unit_vector();
            const auto expected_direction =
                expected.star().direction().to_unit_vector();
            const auto error = std::max(
                {std::abs(actual_direction.x() - expected_direction.x()),
                 std::abs(actual_direction.y() - expected_direction.y()),
                 std::abs(actual_direction.z() - expected_direction.z())});
            const auto enu = reference_enu(
                {input.star().direction(), owned_observer(), owned_rotation()});
            if (!std::isfinite(error) || error > owned_coordinate_tolerance ||
                std::abs(enu.z()) <= owned_coordinate_tolerance)
                throw std::runtime_error(
                    "Owned fixture coordinate/sign certification failed");
        }
    }

    void validate_owned_survivors(std::size_t count,
                                  std::span<const render::TrialStar> stars)
    {
        OwnedFixtureStream stream;
        std::size_t retained{};
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto input = stream.next();
            const auto expected = reference_enu(
                {input.star().direction(), owned_observer(), owned_rotation()});
            if (expected.z() <= 0)
                continue;
            if (retained == stars.size())
                throw std::runtime_error("Owned survivor count too small");
            validate_survivor(input, expected, stars[retained++]);
        }
        if (retained != stars.size())
            throw std::runtime_error("Owned survivor count too large");
    }
} // namespace msc::bench
