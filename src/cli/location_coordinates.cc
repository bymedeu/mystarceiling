#include "location_private.hh"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace
{
    using msc::cli::location_detail::equals_folded;
    using msc::cli::location_detail::parse_number;
    using msc::cli::location_detail::trim;
    using msc::core::coordinates::ObserverLocation;

    constexpr std::string_view degree = "°";
    constexpr std::string_view prime = "′";
    constexpr std::string_view double_prime = "″";
    constexpr std::string_view hemisphere_letters = "NSEWnsew";

    struct CoordinateDegrees
    {
        std::optional<double> latitude;
        std::optional<double> longitude;
    };

    bool is_digit(char character)
    {
        return character >= '0' && character <= '9';
    }

    bool has_sign(std::string_view text)
    {
        return text.starts_with('+') || text.starts_with('-');
    }

    bool starts_unsigned_decimal(std::string_view text)
    {
        return !text.empty() && (is_digit(text.front()) || text.front() == '.');
    }

    bool starts_decimal(std::string_view text)
    {
        if (has_sign(text))
            text.remove_prefix(1);
        return starts_unsigned_decimal(text);
    }

    bool is_decimal_token(std::string_view text)
    {
        return starts_decimal(text) &&
            text.find_first_not_of("0123456789.+-") == std::string_view::npos;
    }

    bool is_nonfinite_token(std::string_view text)
    {
        if (has_sign(text))
            text.remove_prefix(1);
        return equals_folded(text, "nan") || equals_folded(text, "inf") ||
            equals_folded(text, "infinity");
    }

    bool has_decimal_hemisphere(std::string_view text)
    {
        return !text.empty() && hemisphere_letters.contains(text.back()) &&
            is_decimal_token(trim(text.substr(0, text.size() - 1)));
    }

    bool is_coordinate_pair(std::string_view first, std::string_view second)
    {
        return is_decimal_token(first) || is_decimal_token(second) ||
            (has_decimal_hemisphere(first) && has_decimal_hemisphere(second)) ||
            (((starts_decimal(first) &&
               first.find_first_of(
                   msc::cli::location_detail::ascii_whitespace) ==
                   std::string_view::npos) ||
              is_nonfinite_token(first)) &&
             (starts_decimal(second) || is_nonfinite_token(second)));
    }

    std::optional<double> parse_decimal(std::string_view text)
    {
        return parse_number(text, std::chars_format::fixed);
    }

    std::optional<double> parse_iso_axis(std::string_view text,
                                         std::size_t degree_width)
    {
        if (!has_sign(text))
            return std::nullopt;
        const auto magnitude = text.substr(1);
        const auto whole = magnitude.substr(0, magnitude.find('.'));
        if (whole.size() != degree_width ||
            !std::ranges::all_of(whole, is_digit))
            return std::nullopt;
        return parse_decimal(text);
    }

    CoordinateDegrees parse_iso_pair(std::string_view text)
    {
        if (!text.ends_with('/'))
            return {};
        text.remove_suffix(1);
        const auto second_sign = text.find_first_of("+-", 1);
        if (second_sign == std::string_view::npos ||
            text.find_first_of(msc::cli::location_detail::ascii_whitespace) !=
                std::string_view::npos)
            return {};
        return {parse_iso_axis(text.substr(0, second_sign), 2),
                parse_iso_axis(text.substr(second_sign), 3)};
    }

    std::optional<double> parse_dms_seconds(std::string_view text)
    {
        if (text.ends_with(double_prime))
            text.remove_suffix(double_prime.size());
        else if (text.ends_with('"'))
            text.remove_suffix(1);
        else
            return std::nullopt;
        text = trim(text);
        if (!starts_unsigned_decimal(text))
            return std::nullopt;
        const auto seconds = parse_decimal(text);
        if (seconds && *seconds < 60)
            return seconds;
        return std::nullopt;
    }

    std::optional<double> parse_whole_number(std::string_view text)
    {
        if (!std::ranges::all_of(text, is_digit))
            return std::nullopt;
        return parse_decimal(text);
    }

    std::optional<double> parse_dms(std::string_view whole_degrees,
                                    std::string_view remainder, double limit)
    {
        const auto unicode_mark = remainder.find(prime);
        const auto mark = unicode_mark == std::string_view::npos
            ? std::string_view{"'"}
            : prime;
        const auto split = remainder.find(mark);
        if (split == std::string_view::npos)
            return std::nullopt;
        const auto degrees = parse_whole_number(whole_degrees);
        const auto minutes =
            parse_whole_number(trim(remainder.substr(0, split)));
        const auto seconds =
            parse_dms_seconds(trim(remainder.substr(split + mark.size())));
        if (!degrees || !minutes || !seconds || *minutes >= 60)
            return std::nullopt;
        if (*degrees == limit && (*minutes != 0 || *seconds != 0))
            return std::nullopt;
        return *degrees + *minutes / 60 + *seconds / 3600;
    }

    std::optional<double> parse_hemisphere_axis(std::string_view text,
                                                std::string_view hemispheres,
                                                double limit)
    {
        text = trim(text);
        if (text.empty() || !hemispheres.contains(text.back()))
            return std::nullopt;
        const bool negative = std::string_view{"SsWw"}.contains(text.back());
        text.remove_suffix(1);
        const auto split = text.find(degree);
        if (split == std::string_view::npos)
            return std::nullopt;
        auto degrees = trim(text.substr(0, split));
        if (has_sign(degrees))
        {
            if (degrees.starts_with('-') != negative)
                return std::nullopt;
            degrees.remove_prefix(1);
        }
        if (!starts_unsigned_decimal(degrees))
            return std::nullopt;
        const auto remainder = trim(text.substr(split + degree.size()));
        auto magnitude = remainder.empty()
            ? parse_decimal(degrees)
            : parse_dms(degrees, remainder, limit);
        if (magnitude && negative)
            *magnitude = -*magnitude;
        return magnitude;
    }

    CoordinateDegrees parse_hemisphere_pair(std::string_view text)
    {
        const auto latitude_end = text.find_first_of(hemisphere_letters);
        if (latitude_end == std::string_view::npos)
            return {};
        auto longitude = trim(text.substr(latitude_end + 1));
        if (longitude.starts_with(','))
            longitude.remove_prefix(1);
        return {
            parse_hemisphere_axis(text.substr(0, latitude_end + 1), "NSns", 90),
            parse_hemisphere_axis(longitude, "EWew", 180)};
    }

    ObserverLocation checked_observer(const CoordinateDegrees& degrees)
    {
        if (degrees.latitude && degrees.longitude)
            if (const auto observer = msc::cli::location_detail::make_observer(
                    *degrees.latitude, *degrees.longitude))
                return *observer;
        throw std::runtime_error(
            "Invalid coordinates: supply latitude then longitude within "
            "[-90, 90] and [-180, 180] in a supported coordinate format");
    }
} // namespace

namespace msc::cli::location_detail
{
    std::optional<ObserverLocation> resolve_coordinates(std::string_view input)
    {
        if (starts_decimal(input) && input.contains(degree))
            return checked_observer(parse_hemisphere_pair(input));
        const auto comma = input.find(',');
        if (comma != std::string_view::npos)
        {
            const auto first = trim(input.substr(0, comma));
            const auto second = trim(input.substr(comma + 1));
            if (is_coordinate_pair(first, second))
                return checked_observer(
                    {parse_decimal(first), parse_decimal(second)});
            return std::nullopt;
        }
        if (starts_decimal(input) || is_nonfinite_token(input))
            return checked_observer(parse_iso_pair(input));
        return std::nullopt;
    }
} // namespace msc::cli::location_detail
