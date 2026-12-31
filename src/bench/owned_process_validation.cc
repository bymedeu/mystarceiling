#include <nlohmann/json_fwd.hpp>
#include "bench/owned_process_private.hh"

#include "bench/owned.hh"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace msc::bench::owned_detail
{
    namespace
    {
        std::uint64_t number(const nlohmann::json& object, std::string_view key)
        {
            const auto& value = object.at(key);
            if (!value.is_number_unsigned())
                throw std::invalid_argument(
                    "invalid unsigned response field: " + std::string(key));
            return value.get<std::uint64_t>();
        }

        void fixture_identity(const nlohmann::json& fixture,
                              const OwnedRequest& request)
        {
            const auto seed = fixture.at("seed").get<std::string>();
            if (seed.empty() ||
                seed.find_first_not_of("0123456789") != std::string::npos ||
                number(fixture, "version") != 1 ||
                number(fixture, "records") != request.count ||
                number(fixture, "crc32") >
                    std::numeric_limits<std::uint32_t>::max() ||
                number(fixture, "bytes") == 0)
                throw std::invalid_argument("invalid owned fixture metadata");
            if (request.role != OwnedRole::fixture &&
                (number(fixture, "crc32") != request.fixture_crc32 ||
                 number(fixture, "bytes") != request.fixture_bytes))
                throw std::invalid_argument(
                    "owned fixture checksum/length mismatch");
        }

        void scalar_durations(const nlohmann::json& timing)
        {
            constexpr std::array fields{
                "selection_wall_seconds", "selection_cpu_seconds",
                "render_prepare_first_frame_seconds",
                "selection_to_first_frame_seconds", "warm_frame_mean_seconds"};
            for (const auto* key : fields)
            {
                const auto& value = timing.at(key);
                if (!value.is_number() || !std::isfinite(value.get<double>()) ||
                    value.get<double>() < 0)
                    throw std::invalid_argument("invalid owned duration");
            }
        }

        void durations(const nlohmann::json& timing)
        {
            scalar_durations(timing);
            const auto& frames = timing.at("warm_frame_seconds");
            if (!frames.is_array() || frames.size() != 16)
                throw std::invalid_argument("owned replay must have 16 frames");
            const auto invalid = std::ranges::any_of(
                frames,
                [](const auto& frame)
                {
                    return !frame.is_number() ||
                        !std::isfinite(frame.template get<double>()) ||
                        frame.template get<double>() <= 0;
                });
            if (invalid)
                throw std::invalid_argument("invalid owned frame duration");
        }

        void resident(const nlohmann::json& value)
        {
            const auto available = value.at("available").get<bool>();
            (void)value.at("reason").get<std::string>();
            (void)value.at("method").get<std::string>();
            if (available)
                (void)number(value, "bytes");
            else if (!value.at("bytes").is_null())
                throw std::invalid_argument(
                    "unavailable resident bytes must be null");
        }

        void checkpoints(const nlohmann::json& points, std::uint64_t begin,
                         std::uint64_t end)
        {
            if (!points.is_array() || points.empty() || points.size() > 32)
                throw std::invalid_argument("invalid owned memory checkpoints");
            auto previous = begin;
            for (const auto& point : points)
            {
                const auto time = number(point, "monotonic_ns");
                if (time < previous || time > end ||
                    point.at("name").get<std::string>().empty())
                    throw std::invalid_argument(
                        "invalid owned memory checkpoint");
                resident(point);
                previous = time;
            }
        }

        void memory_record(const nlohmann::json& memory, OwnedRole role)
        {
            const auto enabled = memory.at("enabled").get<bool>();
            if (enabled != (role == OwnedRole::memory) ||
                number(memory, "version") != 1)
                throw std::invalid_argument(
                    "owned memory role/version mismatch");
            if (!enabled)
                return;
            const auto begin = number(memory, "epoch_start_ns");
            const auto end = number(memory, "epoch_end_ns");
            if (begin == 0 || end < begin)
                throw std::invalid_argument("invalid owned memory epoch");
            checkpoints(memory.at("checkpoints"), begin, end);
            resident(memory.at("baseline"));
            resident(memory.at("scoped_peak"));
        }

        void footprint(const nlohmann::json& value, std::uint64_t count,
                       std::uint64_t retained)
        {
            constexpr std::array fields{"catalogue_size",
                                        "catalogue_capacity",
                                        "catalogue_element_bytes",
                                        "catalogue_alignment_bytes",
                                        "catalogue_live_bytes",
                                        "catalogue_reserved_bytes",
                                        "scene_size",
                                        "scene_capacity",
                                        "scene_element_bytes",
                                        "scene_alignment_bytes",
                                        "scene_live_bytes",
                                        "scene_reserved_bytes",
                                        "packed_size",
                                        "packed_capacity",
                                        "packed_stride_bytes",
                                        "packed_host_reserved_bytes",
                                        "upload_payload_bytes",
                                        "attachment_payload_bytes",
                                        "input_file_bytes"};
            for (const auto* key : fields)
                (void)number(value, key);
            if (number(value, "catalogue_size") != count ||
                number(value, "scene_size") != retained ||
                number(value, "packed_size") != retained ||
                number(value, "catalogue_capacity") < count ||
                number(value, "scene_capacity") < retained ||
                number(value, "packed_capacity") < retained)
                throw std::invalid_argument("owned footprint count mismatch");
        }
        void response_identity(const nlohmann::json& value,
                               const OwnedRequest& request)
        {
            if (number(value, "protocol_version") != 1 ||
                value.at("role").get<std::string>() !=
                    role_name(request.role) ||
                number(value, "count") != request.count ||
                value.at("status").get<std::string>() != "ok")
                throw std::invalid_argument(
                    "owned response identity/status mismatch");
        }
    } // namespace

    void validate_response(const nlohmann::json& value,
                           const OwnedRequest& request)
    {
        response_identity(value, request);
        fixture_identity(value.at("fixture"), request);
        if (request.role == OwnedRole::fixture)
            return;
        const auto retained = number(value, "retained_count");
        if (number(value, "loaded_count") != request.count ||
            number(value, "examined_count") != request.count ||
            retained > request.count ||
            number(value, "submitted_count") != retained ||
            !value.at("settings").is_object() ||
            !value.at("environment").is_object())
            throw std::invalid_argument(
                "owned response replay count/type mismatch");
        durations(value.at("timing"));
        footprint(value.at("footprint"), request.count, retained);
        memory_record(value.at("memory"), request.role);
    }
} // namespace msc::bench::owned_detail
