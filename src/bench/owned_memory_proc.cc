#include <ios>
#include <nlohmann/json_fwd.hpp>
#include "bench/owned_memory_private.hh"
#include "bench/startup_clock.hh"


#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

namespace msc::bench::owned_detail
{
    namespace
    {
        ResidentRead parse_value(std::string_view value)
        {
            const auto first = value.find_first_not_of(" \t");
            if (first == std::string_view::npos)
                return {{}, "missing resident value"};
            value.remove_prefix(first);
            std::uint64_t kib{};
            const auto parsed =
                std::from_chars(value.data(), value.data() + value.size(), kib);
            if (parsed.ec != std::errc{})
                return {{}, "invalid resident integer"};
            const std::string_view suffix{parsed.ptr,
                                          value.data() + value.size()};
            if (suffix.empty() ||
                (suffix.front() != ' ' && suffix.front() != '\t'))
                return {{}, "resident value and unit must be separated"};
            if (suffix.find_first_not_of(" \t") == std::string_view::npos)
                return {{}, "missing resident unit"};
            const auto unit = suffix.substr(suffix.find_first_not_of(" \t"));
            if (unit != "kB")
                return {{}, "resident unit must be kB"};
            if (kib > std::numeric_limits<std::uint64_t>::max() / 1024)
                return {{}, "resident byte count overflow"};
            return {kib * 1024, {}};
        }
    } // namespace

    std::uint64_t monotonic_ns()
    {
        const auto value = startup_clock_read(startup_wall_clock);
        return static_cast<std::uint64_t>(value.tv_sec) * 1000000000 +
            static_cast<std::uint64_t>(value.tv_nsec);
    }

    ResidentRead parse_proc_kib(std::string_view text, std::string_view field)
    {
        if (text.empty() || text.size() > 65536 || text.back() != '\n')
            return {{}, "empty, oversized or truncated proc record"};
        ResidentRead result{{}, "resident field missing"};
        bool found = false;
        while (!text.empty())
        {
            const auto end = text.find('\n');
            const auto line = text.substr(0, end);
            text.remove_prefix(end + 1);
            if (!line.starts_with(field) || line.size() <= field.size() ||
                line[field.size()] != ':')
                continue;
            if (found)
                return {{}, "duplicate resident field"};
            found = true;
            result = parse_value(line.substr(field.size() + 1));
        }
        return result;
    }

    ResidentRead read_resident(const std::filesystem::path& path,
                               std::string_view field)
    {
        std::ifstream input{path, std::ios::binary};
        if (!input)
            return {{},
                    "cannot open " + path.string() + ": " +
                        std::strerror(errno)};
        std::array<char, 65537> buffer{};
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        if (input.bad())
            return {{}, "cannot read " + path.string()};
        return parse_proc_kib(
            std::string_view{buffer.data(),
                             static_cast<std::size_t>(input.gcount())},
            field);
    }

    std::string reset_peak(const std::filesystem::path& path)
    {
        std::ofstream output{path};
        if (!output)
            return "cannot open " + path.string() + ": " + std::strerror(errno);
        output << "5\n";
        output.close();
        if (!output)
            return "cannot reset scoped VmHWM via " + path.string();
        return {};
    }

    nlohmann::json resident_json(const ResidentRead& resident,
                                 std::string_view method)
    {
        return {{"available", resident.bytes.has_value()},
                {"bytes",
                 resident.bytes ? nlohmann::json(*resident.bytes)
                                : nlohmann::json(nullptr)},
                {"reason", resident.reason},
                {"method", method},
                {"unit", "bytes"}};
    }

    ResidentRead scoped_peak(std::string_view reset_failure,
                             const std::filesystem::path& status)
    {
        if (!reset_failure.empty())
            return {{}, std::string(reset_failure)};
        return read_resident(status, "VmHWM");
    }
} // namespace msc::bench::owned_detail
