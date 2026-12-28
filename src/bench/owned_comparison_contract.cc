#include "bench/fixtures.hh"
#include "bench/owned_comparison_private.hh"


#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace msc::bench::owned_comparison
{
    namespace
    {
        bool numbers(const Json& value, std::initializer_list<const char*> keys)
        {
            for (const auto* key : keys)
                if (!value.contains(key) || !value[key].is_number() ||
                    !std::isfinite(value[key].get<double>()))
                    return false;
            return true;
        }

        bool clocks(const Json& s)
        {
            const auto expected = replay_clocks();
            if (s.at("clocks").size() != expected.size())
                return false;
            for (std::size_t i = 0; i < expected.size(); ++i)
                if (s.at("clocks")[i].at("seconds") != expected[i].seconds() ||
                    s.at("clocks")[i].at("exposure_seconds") !=
                        expected[i].exposure())
                    return false;
            return true;
        }

        bool fixed_settings(const Json& s)
        {
            return s.at("width") == 1280 && s.at("height") == 720 &&
                s.at("ray_count") == 4 && s.at("picture_mode").is_boolean() &&
                s.at("first_frame_clock_index") == 0 &&
                s.at("replay_identity") == "msc-m3-frozen-16-clocks-v1" &&
                s.at("astronomical_julian_date") ==
                Json::array({2457388.5, 0.0});
        }

        bool settings(const Json& s)
        {
            if (!numbers(s,
                         {"brightness", "limiting_magnitude", "core_width",
                          "halo_width", "halo_fraction", "ray_fraction",
                          "ray_length", "ray_width", "support_sigma",
                          "ray_count", "width", "height",
                          "observer_latitude_degrees",
                          "observer_longitude_degrees", "rotation_radians"}) ||
                !numbers(s.at("twinkle"),
                         {"strength", "zenith_fraction", "colour_delay"}))
                return false;
            return fixed_settings(s) && clocks(s);
        }

        bool vector_ledger(const Json& f, const std::string& p,
                           std::uint64_t expected)
        {
            const auto size = f.at(p + "_size").get<std::uint64_t>();
            const auto capacity = f.at(p + "_capacity").get<std::uint64_t>();
            const auto element =
                f.at(p + "_element_bytes").get<std::uint64_t>();
            return size == expected && capacity >= size && element > 0 &&
                f.at(p + "_alignment_bytes").get<std::uint64_t>() > 0 &&
                f.at(p + "_live_bytes").get<double>() ==
                static_cast<double>(size) * static_cast<double>(element) &&
                f.at(p + "_reserved_bytes").get<double>() ==
                static_cast<double>(capacity) * static_cast<double>(element);
        }

        bool packed_ledger(const Json& f, std::uint64_t k)
        {
            const auto stride = f.at("packed_stride_bytes").get<double>();
            return stride > 0 && f.at("packed_size") == k &&
                f.at("packed_capacity").get<double>() >=
                static_cast<double>(k) &&
                f.at("packed_host_reserved_bytes").get<double>() ==
                f.at("packed_capacity").get<double>() * stride &&
                f.at("upload_payload_bytes").get<double>() ==
                static_cast<double>(k) * stride &&
                f.at("attachment_payload_bytes") ==
                1280 * 720 * 4 * sizeof(float);
        }

        bool environment(const Json& value)
        {
            constexpr std::array keys{"gpu_backend",  "gl_vendor",
                                      "gl_renderer",  "gl_version",
                                      "glsl_version", "glfw_version"};
            const auto present = [&value](const char* key)
            {
                return value.contains(key) && value.at(key).is_string() &&
                    !value.at(key).get<std::string>().empty() &&
                    !value.at(key).get<std::string>().starts_with(
                        "unavailable");
            };
            return value.is_object() && std::ranges::all_of(keys, present);
        }

        bool fixture(const Json& worker, std::uint64_t n)
        {
            const auto& f = worker.at("fixture");
            return f.at("version") == 1 && f.at("seed").is_string() &&
                !f.at("seed").get<std::string>().empty() &&
                f.at("crc32").is_number_unsigned() &&
                f.at("crc32").get<std::uint64_t>() <= UINT32_MAX &&
                f.at("bytes").get<std::uint64_t>() == n * 68 + 32 &&
                worker.at("footprint").at("input_file_bytes") == f.at("bytes");
        }
    } // namespace

    bool valid_contract(const Json& worker, std::uint64_t n)
    {
        const auto k = worker.at("retained_count").get<std::uint64_t>();
        const auto& footprint = worker.at("footprint");
        return fixture(worker, n) && settings(worker.at("settings")) &&
            environment(worker.at("environment")) &&
            vector_ledger(footprint, "catalogue", n) &&
            vector_ledger(footprint, "scene", k) && packed_ledger(footprint, k);
    }
} // namespace msc::bench::owned_comparison
