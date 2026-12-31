#include "bench/fixtures.hh"

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/core/astronomy/linear_rgb8.hh>
#include <mystarceiling/core/coordinates/declination.hh>
#include <mystarceiling/core/coordinates/icrs_direction.hh>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/coordinates/longitude.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/coordinates/right_ascension.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <vector>

namespace msc::bench
{
    using core::coordinates::Declination;
    using core::coordinates::IcrsDirection;
    using core::coordinates::Latitude;
    using core::coordinates::Longitude;
    using core::coordinates::ObserverLocation;
    using core::coordinates::RightAscension;
    using core::maths::Angle;
    using core::maths::Vector3;

    namespace
    {
        // Explicit integer generator avoids implementation-defined standard
        // distributions.
        std::uint64_t random_bits(std::uint64_t& state)
        {
            auto value = (state += 0x9e3779b97f4a7c15ULL);
            value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
            value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
            return value ^ (value >> 31U);
        }

        double unit(std::uint64_t& state)
        {
            return static_cast<double>(random_bits(state) >> 11U) * 0x1.0p-53;
        }

        CoordinateInput coordinate(std::uint64_t& state)
        {
            const auto ra = Angle::from_degrees(360 * unit(state));
            const auto dec = Angle::from_degrees(180 * unit(state) - 90);
            const auto lat = Angle::from_degrees(180 * unit(state) - 90);
            const auto lon = Angle::from_degrees(360 * unit(state) - 180);
            return {IcrsDirection{RightAscension::try_from(ra).value(),
                                  Declination::try_from(dec).value()},
                    ObserverLocation{Latitude::try_from(lat).value(),
                                     Longitude::try_from(lon).value()},
                    Angle::from_degrees(360 * unit(state))};
        }

        render::TrialStar star(std::uint64_t& state)
        {
            const auto z = 2 * unit(state) - 1;
            const auto azimuth = 2 * std::numbers::pi * unit(state);
            const auto radius = std::sqrt(std::max(0.0, 1 - z * z));
            const auto magnitude = -1 + 9 * unit(state);
            const core::astronomy::LinearRgb8 colour{
                static_cast<std::uint8_t>(64 + random_bits(state) % 192),
                static_cast<std::uint8_t>(64 + random_bits(state) % 192),
                static_cast<std::uint8_t>(64 + random_bits(state) % 192)};
            const auto key = random_bits(state);
            return {Vector3{radius * std::cos(azimuth),
                            radius * std::sin(azimuth), z},
                    magnitude,
                    colour,
                    {static_cast<std::uint32_t>(key),
                     static_cast<std::uint32_t>(key >> 32U)}};
        }

        bool candidate(const render::TrialStar& value,
                       const render::TrialSettings& settings)
        {
            if (value.enu.z() <= 0 ||
                value.magnitude > settings.limiting_magnitude)
                return false;
            const auto sigma =
                std::max({settings.core_width, settings.halo_width,
                          settings.ray_length, settings.ray_width});
            const auto support =
                settings.support_sigma * std::sqrt(sigma * sigma + 1.0 / 12);
            const auto scale = settings.height / (2 * value.enu.z());
            return std::abs(value.enu.x() * scale) <=
                settings.width / 2.0 + support &&
                std::abs(value.enu.y() * scale) <=
                settings.height / 2.0 + support;
        }
    } // namespace

    std::vector<CoordinateInput> coordinate_fixture(std::size_t count)
    {
        std::vector<CoordinateInput> result;
        result.reserve(count);
        auto state = fixture_seed;
        for (std::size_t i = 0; i < count; ++i)
            result.push_back(coordinate(state));
        return result;
    }

    Vector3 reference_enu(const CoordinateInput& input)
    {
        // Independently rotate an equatorial Cartesian direction onto the local
        // basis.
        const auto v = input.direction.to_unit_vector();
        const auto latitude =
            input.observer.get_latitude().get_angle().to_radian();
        const auto theta = input.sidereal.to_radian() +
            input.observer.get_longitude().get_angle().to_radian();
        const auto meridian = std::cos(theta) * v.x() + std::sin(theta) * v.y();
        return Vector3{
            -std::sin(theta) * v.x() + std::cos(theta) * v.y(),
            -std::sin(latitude) * meridian + std::cos(latitude) * v.z(),
            std::cos(latitude) * meridian + std::sin(latitude) * v.z()};
    }

    void validate_coordinates(std::span<const CoordinateInput> inputs,
                              std::span<const Vector3> outputs)
    {
        if (inputs.size() != outputs.size())
            throw std::runtime_error("Coordinate validation size mismatch");
        // Rotation uses bounded angles and a few trig/products: 128 double eps
        // allows their accumulated roundoff, while rejecting material rotation
        // errors.
        constexpr auto tolerance = 128 * std::numeric_limits<double>::epsilon();
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            const auto expected = reference_enu(inputs[i]);
            const auto& actual = outputs[i];
            const auto norm = actual.x() * actual.x() +
                actual.y() * actual.y() + actual.z() * actual.z();
            const auto error = std::max({std::abs(expected.x() - actual.x()),
                                         std::abs(expected.y() - actual.y()),
                                         std::abs(expected.z() - actual.z())});
            if (!std::isfinite(norm) || error > tolerance ||
                std::abs(norm - 1) > tolerance)
                throw std::runtime_error(
                    "Coordinate reference/unit-norm check failed");
        }
    }

    std::vector<render::TrialStar> render_fixture(std::size_t count)
    {
        std::vector<render::TrialStar> result;
        result.reserve(count);
        auto state = fixture_seed;
        for (std::size_t i = 0; i < count; ++i)
            result.push_back(star(state));
        return result;
    }

    SceneCounts scene_counts(std::span<const render::TrialStar> stars,
                             const render::TrialSettings& settings)
    {
        SceneCounts result{stars.size()};
        for (const auto& value : stars)
        {
            result.above_horizon += value.enu.z() > 0;
            result.magnitude_eligible +=
                value.magnitude <= settings.limiting_magnitude;
            result.geometric_candidates += candidate(value, settings);
        }
        return result;
    }

    std::array<double, scintillation_batch> scintillation_times()
    {
        std::array<double, scintillation_batch> result{};
        auto state = fixture_seed;
        std::ranges::generate(result,
                              [&state] { return 1 + 10000 * unit(state); });
        return result;
    }

    std::array<core::appearance::AnimationClock, replay_frames> replay_clocks()
    {
        std::array<core::appearance::AnimationClock, replay_frames> result{};
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            result[i].advance(1 + 97 * static_cast<double>(i));
            result[i].advance(1.0 / 30);
            result[i].set_picture_mode(true);
        }
        return result;
    }
} // namespace msc::bench
