#include "location.hh"
#include "location_private.hh"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ios>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <optional>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using msc::cli::ResolvedLocation;
    using msc::cli::location_detail::equals_folded;
    using msc::cli::location_detail::make_observer;
    using msc::cli::location_detail::parse_number;
    using msc::cli::location_detail::PlaceQuery;
    using msc::cli::location_detail::trim;
    using msc::core::coordinates::ObserverLocation;

    enum Column : std::size_t
    {
        id,
        city,
        city_ascii,
        country_code,
        country,
        region_code,
        region,
        region_ascii,
        latitude,
        longitude,
        timezone,
        column_count
    };

    using Columns = std::array<std::string_view, column_count>;

    struct PlaceRecord
    {
        std::uint64_t id{};
        Columns columns;
        ObserverLocation observer;
    };

    struct Match
    {
        std::uint64_t id{};
        std::string label;
        std::string latitude;
        std::string longitude;
        ObserverLocation observer;
        std::optional<std::string> timezone;
    };

    bool is_ascii_letter(char character)
    {
        return (character >= 'A' && character <= 'Z') ||
            (character >= 'a' && character <= 'z');
    }

    std::size_t utf8_sequence_length(unsigned char first)
    {
        if (first < 0x80)
            return 1;
        if (first >= 0xc2 && first <= 0xdf)
            return 2;
        if (first >= 0xe0 && first <= 0xef)
            return 3;
        if (first >= 0xf0 && first <= 0xf4)
            return 4;
        return 0;
    }

    bool valid_utf8_prefix(unsigned char first, unsigned char second)
    {
        switch (first)
        {
        case 0xe0:
            return second >= 0xa0;
        case 0xed:
            return second <= 0x9f;
        case 0xf0:
            return second >= 0x90;
        case 0xf4:
            return second <= 0x8f;
        default:
            return true;
        }
    }

    bool valid_utf8_sequence(std::string_view sequence)
    {
        const auto first = static_cast<unsigned char>(sequence.front());
        if (sequence.size() == 1)
            return (first >= 0x20 && first < 0x7f) || first == '\t';
        const auto second = static_cast<unsigned char>(sequence[1]);
        if (!valid_utf8_prefix(first, second))
            return false;
        return std::ranges::all_of(sequence.substr(1), [](unsigned char byte)
                                   { return byte >= 0x80 && byte <= 0xbf; });
    }

    bool valid_tsv_text(std::string_view text)
    {
        while (!text.empty())
        {
            const auto length =
                utf8_sequence_length(static_cast<unsigned char>(text.front()));
            if (length == 0 || length > text.size() ||
                !valid_utf8_sequence(text.substr(0, length)))
                return false;
            text.remove_prefix(length);
        }
        return true;
    }

    bool read_line(std::ifstream& stream, std::string& line,
                   const std::filesystem::path& path)
    {
        if (!std::getline(stream, line))
        {
            if (!stream.eof() || stream.bad())
                throw std::runtime_error("Cannot read place catalogue: " +
                                         path.string());
            return false;
        }
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        return true;
    }

    std::ifstream open_catalogue(const std::filesystem::path& path)
    {
        std::ifstream stream{path, std::ios::binary};
        if (stream)
            return stream;
        std::error_code status;
        if (!std::filesystem::exists(path, status) && !status)
            throw std::runtime_error("Missing place catalogue: " +
                                     path.string());
        throw std::runtime_error("Cannot open place catalogue: " +
                                 path.string());
    }

    [[noreturn]] void malformed(const std::filesystem::path& path,
                                std::size_t line, std::string_view reason)
    {
        throw std::runtime_error("Malformed place catalogue " + path.string() +
                                 " at line " + std::to_string(line) + ": " +
                                 std::string{reason});
    }

    std::optional<Columns> split_record(std::string_view text,
                                        std::size_t width)
    {
        Columns columns{};
        for (std::size_t index = 0; index + 1 < width; ++index)
        {
            const auto delimiter = text.find('\t');
            if (delimiter == std::string_view::npos)
                return std::nullopt;
            columns[index] = trim(text.substr(0, delimiter));
            text.remove_prefix(delimiter + 1);
        }
        if (text.contains('\t'))
            return std::nullopt;
        columns[width - 1] = width == column_count ? text : trim(text);
        return columns;
    }

    bool valid_zone_component(std::string_view part)
    {
        return !part.empty() && part.front() != '-' && part != "." &&
            part != ".." &&
            std::ranges::all_of(
                part,
                [](char character)
                {
                    return is_ascii_letter(character) ||
                        std::string_view{"0123456789._+-"}.contains(character);
                });
    }

    bool valid_timezone(std::string_view zone)
    {
        return zone.empty() ||
            std::ranges::all_of(
                   zone | std::views::split('/'), [](auto part)
                   { return valid_zone_component(std::string_view{part}); });
    }

    std::optional<std::string> own_timezone(std::string_view zone)
    {
        if (zone.empty())
            return std::nullopt;
        return std::string{zone};
    }

    bool valid_names(const Columns& columns)
    {
        return !columns[city].empty() && !columns[country].empty() &&
            columns[country_code].size() == 2 &&
            std::ranges::all_of(columns[country_code], is_ascii_letter);
    }

    std::optional<std::uint64_t> parse_id(std::string_view text)
    {
        if (text.empty())
            return std::nullopt;
        std::uint64_t value = 0;
        const auto* end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            return std::nullopt;
        return value;
    }

    std::optional<ObserverLocation> parse_observer(const Columns& columns)
    {
        const auto lat =
            parse_number(columns[latitude], std::chars_format::general);
        const auto lon =
            parse_number(columns[longitude], std::chars_format::general);
        if (!lat || !lon)
            return std::nullopt;
        return make_observer(*lat, *lon);
    }

    bool matches_query(const PlaceQuery& query, const Columns& columns)
    {
        return (equals_folded(query.city, columns[city]) ||
                equals_folded(query.city, columns[city_ascii])) &&
            (equals_folded(query.country, columns[country]) ||
             equals_folded(query.country, columns[country_code])) &&
            (query.region.empty() ||
             equals_folded(query.region, columns[region]) ||
             equals_folded(query.region, columns[region_ascii]));
    }

    std::string display_label(const Columns& columns)
    {
        std::string label{columns[city]};
        if (!columns[region].empty())
            label.append(", ").append(columns[region]);
        label.append(", ").append(columns[country]);
        return label;
    }

    PlaceRecord parse_record(std::string_view line, std::size_t width,
                             std::optional<std::uint64_t> previous_id,
                             const std::filesystem::path& path,
                             std::size_t line_number)
    {
        const auto columns = split_record(line, width);
        if (!columns || !valid_names(*columns))
            malformed(path, line_number, "invalid place fields");
        if (!valid_timezone((*columns)[timezone]))
            malformed(path, line_number, "invalid IANA timezone");
        const auto record_id = parse_id((*columns)[id]);
        if (!record_id || (previous_id && *record_id < *previous_id))
            malformed(path, line_number, "invalid or out-of-order place ID");
        const auto observer = parse_observer(*columns);
        if (!observer)
            malformed(path, line_number, "invalid latitude or longitude");
        return {*record_id, *columns, *observer};
    }

    std::size_t catalogue_width(std::ifstream& stream,
                                const std::filesystem::path& path)
    {
        std::string header;
        if (read_line(stream, header, path))
        {
            if (header == "MSC_PLACES\t1")
                return column_count - 1;
            if (header == "MSC_PLACES\t2")
                return column_count;
        }
        malformed(path, 1, "expected MSC_PLACES version 1 or 2 header");
    }

    std::vector<Match> read_matches(const PlaceQuery& query,
                                    const std::filesystem::path& path)
    {
        auto stream = open_catalogue(path);
        const auto width = catalogue_width(stream, path);
        std::string line;

        std::size_t line_number = 1;
        std::optional<std::uint64_t> previous_id;
        std::vector<Match> matches;
        while (read_line(stream, line, path))
        {
            ++line_number;
            if (!valid_tsv_text(line))
                malformed(path, line_number,
                          "invalid UTF-8 or control character");
            if (!previous_id && line.starts_with("# "))
                continue;
            const auto record =
                parse_record(line, width, previous_id, path, line_number);
            previous_id = record.id;
            if (matches_query(query, record.columns) &&
                (matches.empty() || matches.back().id != record.id))
                matches.emplace_back(record.id, display_label(record.columns),
                                     std::string{record.columns[latitude]},
                                     std::string{record.columns[longitude]},
                                     record.observer,
                                     own_timezone(record.columns[timezone]));
        }
        return matches;
    }

    bool repeated_label(const std::vector<Match>& matches, std::size_t index)
    {
        const auto& label = matches[index].label;
        return (index > 0 && label == matches[index - 1].label) ||
            (index + 1 < matches.size() && label == matches[index + 1].label);
    }

    [[noreturn]] void report_ambiguity(std::vector<Match>& matches)
    {
        std::ranges::sort(matches,
                          [](const Match& left, const Match& right)
                          {
                              return std::tie(left.label, left.id) <
                                  std::tie(right.label, right.id);
                          });
        std::ostringstream message;
        message << "Ambiguous location: ";
        for (std::size_t index = 0; index < matches.size(); ++index)
        {
            if (index != 0)
                message << ", ";
            const auto& match = matches[index];
            auto label = match.label;
            if (repeated_label(matches, index))
                label.append(" (")
                    .append(match.latitude)
                    .append(", ")
                    .append(match.longitude)
                    .append(")");
            message << std::quoted(label);
        }
        throw std::runtime_error(message.str());
    }
} // namespace

namespace msc::cli::location_detail
{
    ResolvedLocation resolve_place(const PlaceQuery& query,
                                   const std::filesystem::path& path)
    {
        auto matches = read_matches(query, path);
        if (matches.size() > 1)
            report_ambiguity(matches);
        if (matches.empty())
        {
            std::string name{query.city};
            if (!query.region.empty())
                name.append(", ").append(query.region);
            name.append(", ").append(query.country);
            std::ostringstream message;
            message << "No matching location: " << std::quoted(name);
            throw std::runtime_error(message.str());
        }
        return {matches.front().observer, std::move(matches.front().timezone)};
    }
} // namespace msc::cli::location_detail
