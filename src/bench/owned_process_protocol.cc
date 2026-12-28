#include <nlohmann/json_fwd.hpp>
#include "bench/owned_process_private.hh"

#include "bench/owned.hh"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench::owned_detail
{
    namespace
    {
        std::uint64_t unsigned_field(const nlohmann::json& value,
                                     std::string_view key)
        {
            const auto& field = value.at(key);
            if (!field.is_number_unsigned())
                throw std::invalid_argument("unsigned worker field required: " +
                                            std::string(key));
            return field.get<std::uint64_t>();
        }

        void validate_path(const std::filesystem::path& fixture_path)
        {
            const auto path = fixture_path.string();
            if (!fixture_path.is_absolute() || path.size() > 4096 ||
                path.find('\0') != std::string::npos ||
                fixture_path.filename().empty())
                throw std::invalid_argument("invalid owned fixture path");
            if (fixture_path.lexically_normal() != fixture_path)
                throw std::invalid_argument(
                    "owned fixture path must be normalized");
        }

        void validate_request(const OwnedRequest& request)
        {
            validate_path(request.fixture_path);
            if (request.count == 0)
                throw std::invalid_argument("owned count must be positive");
            if (request.role == OwnedRole::fixture)
            {
                if (request.fixture_crc32 != 0 || request.fixture_bytes != 0)
                    throw std::invalid_argument(
                        "fixture request has replay identity");
            }
            else if (request.fixture_bytes == 0)
                throw std::invalid_argument(
                    "replay fixture byte count missing");
            (void)role_name(request.role);
        }
    } // namespace

    std::string role_name(OwnedRole role)
    {
        switch (role)
        {
        case OwnedRole::fixture:
            return "fixture";
        case OwnedRole::timing:
            return "timing";
        case OwnedRole::memory:
            return "memory";
        }
        throw std::invalid_argument("invalid owned worker role");
    }

    nlohmann::json parse_protocol(std::string_view text, std::size_t limit)
    {
        if (text.empty() || text.size() > limit)
            throw std::invalid_argument("empty or oversized owned JSON");
        std::vector<std::set<std::string>> keys;
        const auto callback = [&keys](int depth,
                                      nlohmann::json::parse_event_t event,
                                      nlohmann::json& value)
        {
            if (depth > 32)
                throw std::invalid_argument("owned JSON nesting exceeds limit");
            if (event == nlohmann::json::parse_event_t::object_start)
                keys.emplace_back();
            if (event == nlohmann::json::parse_event_t::key &&
                !keys.back().insert(value.get<std::string>()).second)
                throw std::invalid_argument("duplicate owned JSON key");
            if (event == nlohmann::json::parse_event_t::object_end)
                keys.pop_back();
            return true;
        };
        auto value = nlohmann::json::parse(text, callback);
        if (!value.is_object())
            throw std::invalid_argument("owned JSON object required");
        return value;
    }

    std::string encode_request(const OwnedRequest& request)
    {
        validate_request(request);
        const nlohmann::json value{
            {"protocol_version", 1},
            {"role", role_name(request.role)},
            {"count", request.count},
            {"fixture_path", request.fixture_path.string()},
            {"fixture_crc32", request.fixture_crc32},
            {"fixture_bytes", request.fixture_bytes}};
        const auto result = value.dump();
        if (result.size() > request_limit)
            throw std::invalid_argument("owned request exceeds limit");
        return result;
    }

    OwnedRequest decode_request(std::string_view text)
    {
        const auto value = parse_protocol(text, request_limit);
        if (value.size() != 6 || unsigned_field(value, "protocol_version") != 1)
            throw std::invalid_argument("unsupported owned request schema");
        const auto role = value.at("role").get<std::string>();
        const auto count = unsigned_field(value, "count");
        const auto crc = unsigned_field(value, "fixture_crc32");
        if (count > std::numeric_limits<std::size_t>::max() ||
            crc > std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("owned request integer overflow");
        OwnedRole kind;
        if (role == "fixture")
            kind = OwnedRole::fixture;
        else if (role == "timing")
            kind = OwnedRole::timing;
        else if (role == "memory")
            kind = OwnedRole::memory;
        else
            throw std::invalid_argument("unknown owned worker role");
        OwnedRequest result{kind, static_cast<std::size_t>(count),
                            value.at("fixture_path").get<std::string>(),
                            static_cast<std::uint32_t>(crc),
                            unsigned_field(value, "fixture_bytes")};
        validate_request(result);
        return result;
    }
} // namespace msc::bench::owned_detail
