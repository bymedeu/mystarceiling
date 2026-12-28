#pragma once

#include "location.hh"

#include <charconv>
#include <filesystem>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <optional>
#include <string_view>

namespace msc::cli::location_detail
{
    constexpr std::string_view ascii_whitespace = " \t\r\n\f\v";

    struct PlaceQuery
    {
        std::string_view city;
        std::string_view region;
        std::string_view country;
    };

    [[nodiscard]] std::string_view trim(std::string_view text);
    [[nodiscard]] bool equals_folded(std::string_view left,
                                     std::string_view right);
    [[nodiscard]] std::optional<double> parse_number(std::string_view text,
                                                     std::chars_format format);
    [[nodiscard]] std::optional<core::coordinates::ObserverLocation>
    make_observer(double latitude, double longitude);
    [[nodiscard]] std::optional<core::coordinates::ObserverLocation>
    resolve_coordinates(std::string_view input);
    [[nodiscard]] ResolvedLocation
    resolve_place(const PlaceQuery& query, const std::filesystem::path& path);
} // namespace msc::cli::location_detail
