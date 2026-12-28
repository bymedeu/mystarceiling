#pragma once

#include "bench/fixtures.hh"

#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>

namespace msc::bench
{
    inline constexpr auto owned_coordinate_tolerance =
        128 * std::numeric_limits<double>::epsilon();
    inline constexpr std::size_t owned_header_bytes = 32;
    inline constexpr std::size_t owned_record_bytes = 68;

    [[nodiscard]] core::coordinates::ObserverLocation owned_observer();
    [[nodiscard]] core::maths::Angle owned_rotation();
    class OwnedFixtureStream
    {
    public:
        [[nodiscard]] catalogue::CatalogueStar next();

    private:
        std::uint64_t state_{fixture_seed};
    };
    [[nodiscard]] std::uint32_t owned_file_crc32(const std::filesystem::path&);
    [[nodiscard]] nlohmann::json
    owned_fixture_metadata(const std::filesystem::path&, std::size_t count);
    void validate_owned_input(std::span<const catalogue::CatalogueStar>);
    void validate_owned_survivors(std::size_t count,
                                  std::span<const render::TrialStar>);
} // namespace msc::bench
