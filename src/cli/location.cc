#include "location.hh"

#include "config.hh"
#include "location_private.hh"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/coordinates/longitude.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace
{
    using msc::cli::location_detail::PlaceQuery;
    using msc::cli::location_detail::trim;

    char ascii_lower(char character)
    {
        if (character >= 'A' && character <= 'Z')
            return static_cast<char>(character - 'A' + 'a');
        return character;
    }

    PlaceQuery parse_place_query(std::string_view input)
    {
        const auto first_comma = input.find(',');
        if (first_comma != std::string_view::npos)
        {
            const auto city = trim(input.substr(0, first_comma));
            const auto rest = input.substr(first_comma + 1);
            const auto second_comma = rest.find(',');
            const auto next = trim(rest.substr(0, second_comma));
            if (!city.empty() && !next.empty())
            {
                if (second_comma == std::string_view::npos)
                    return {city, {}, next};
                const auto country = trim(rest.substr(second_comma + 1));
                if (!country.empty() && !country.contains(','))
                    return {city, next, country};
            }
        }
        throw std::runtime_error(
            "Invalid location: use latitude, longitude or City, [Region,] "
            "Country");
    }
} // namespace

namespace msc::cli::location_detail
{
    using core::coordinates::Latitude;
    using core::coordinates::Longitude;
    using core::coordinates::ObserverLocation;
    using core::maths::Angle;

    std::string_view trim(std::string_view text)
    {
        const auto first = text.find_first_not_of(ascii_whitespace);
        if (first == std::string_view::npos)
            return {};
        return text.substr(first,
                           text.find_last_not_of(ascii_whitespace) - first + 1);
    }

    bool equals_folded(std::string_view left, std::string_view right)
    {
        return std::ranges::equal(trim(left), trim(right), [](char a, char b)
                                  { return ascii_lower(a) == ascii_lower(b); });
    }

    std::optional<double> parse_number(std::string_view text,
                                       std::chars_format format)
    {
        text = trim(text);
        if (text.starts_with('+'))
        {
            text.remove_prefix(1);
            if (text.starts_with('-'))
                return std::nullopt;
        }
        if (text.empty())
            return std::nullopt;
        double result = 0;
        const auto* end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, result, format);
        if (parsed.ec != std::errc{} || parsed.ptr != end ||
            !std::isfinite(result))
            return std::nullopt;
        return result;
    }

    std::optional<ObserverLocation> make_observer(double latitude,
                                                  double longitude)
    {
        if (!std::isfinite(latitude) || !std::isfinite(longitude) ||
            latitude < -90 || latitude > 90 || longitude < -180 ||
            longitude > 180)
            return std::nullopt;
        const auto lat = Latitude::try_from(Angle::from_degrees(latitude));
        const auto lon = Longitude::try_from(
            Angle::from_degrees(longitude == 180 ? -180 : longitude));
        if (!lat || !lon)
            return std::nullopt;
        return ObserverLocation{*lat, *lon};
    }
} // namespace msc::cli::location_detail

namespace msc::cli
{
    ResolvedLocation resolve_location(std::string_view input,
                                      const std::filesystem::path& places_path)
    {
        input = location_detail::trim(input);
        if (const auto observer = location_detail::resolve_coordinates(input))
            return {*observer, std::nullopt};
        const auto query = parse_place_query(input);
        return location_detail::resolve_place(
            query, places_path.empty() ? place_catalogue_path() : places_path);
    }
} // namespace msc::cli
