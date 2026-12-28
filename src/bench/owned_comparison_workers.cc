#include "bench/owned_comparison_private.hh"
#include "bench/owned_report.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>

namespace msc::bench::owned_comparison
{
    namespace
    {
        bool nonnegative(const Json& value)
        {
            return value.is_number() && std::isfinite(value.get<double>()) &&
                value.get<double>() >= 0;
        }

        bool counter(const Json& row, const std::string& key, const Json& value)
        {
            return nonnegative(value) && row.contains(key) &&
                nonnegative(row[key]) && row[key] == value;
        }

        bool frames(const Json& timing)
        {
            const auto& raw = timing.at("warm_frame_seconds");
            if (!raw.is_array() || raw.size() != 16)
                return false;
            double sum{};
            for (const auto& frame : raw)
            {
                if (!nonnegative(frame))
                    return false;
                sum += frame.get<double>();
            }
            const auto mean =
                timing.at("warm_frame_mean_seconds").get<double>();
            return std::abs(sum / 16 - mean) <= 16 *
                std::numeric_limits<double>::epsilon() *
                std::max(mean, sum / 16);
        }

        bool worker(const Json& record, const char* role, std::uint64_t n)
        {
            if (record.at("protocol_version") != 1 ||
                record.at("role") != role || record.at("status") != "ok")
                return false;
            for (const auto* key : {"count", "loaded_count", "examined_count"})
                if (record.at(key) != n)
                    return false;
            const auto& retained = record.at("retained_count");
            if (!retained.is_number_unsigned() && !retained.is_number_integer())
                return false;
            return nonnegative(retained) &&
                retained.get<double>() <= static_cast<double>(n) &&
                record.at("submitted_count") == retained;
        }

        bool footprint_counters(const Json& row, const Json& record)
        {
            for (const auto& [key, value] : record.at("footprint").items())
                if (!counter(row, "owned_" + key, value))
                    return false;
            for (const auto& [key, value] :
                 owned_footprint_ratios(record).items())
                if (value.is_number() && key.find("_per_") != std::string::npos)
                    if (!counter(row, "owned_" + key, value))
                        return false;
            return true;
        }

        bool timing_counters(const Json& row, const Json& record)
        {
            for (const auto* key :
                 {"selection_wall_seconds", "selection_cpu_seconds",
                  "render_prepare_first_frame_seconds",
                  "selection_to_first_frame_seconds",
                  "warm_frame_mean_seconds"})
                if (!counter(row, std::string{"owned_"} + key,
                             record.at("timing").at(key)))
                    return false;
            for (const auto* key : {"count", "loaded_count", "examined_count",
                                    "retained_count", "submitted_count"})
                if (!counter(row, std::string{"owned_"} + key, record.at(key)))
                    return false;
            for (const auto* key : {"crc32", "bytes", "version"})
                if (!counter(row, std::string{"owned_input_"} + key,
                             record.at("fixture").at(key)))
                    return false;
            return footprint_counters(row, record) &&
                frames(record.at("timing"));
        }
    } // namespace

    namespace
    {
        bool paired_cohort(const Json& timing, const Json& ram)
        {
            for (const auto* key :
                 {"fixture", "settings", "environment", "retained_count",
                  "submitted_count", "footprint"})
                if (timing.at(key) != ram.at(key))
                    return false;
            return true;
        }

        bool replay_shape(const Json& timing, std::uint64_t n)
        {
            const auto& settings = timing.at("settings");
            if (settings.at("warmup_frames") != 16 ||
                settings.at("timed_frames") != 16 ||
                settings.at("clocks").size() != 16 ||
                timing.at("fixture").at("records") != n)
                return false;
            return true;
        }
    } // namespace

    bool valid_worker(const Json& row, const Json& timing, const Json& ram,
                      std::uint64_t n)
    {
        if (!worker(timing, "timing", n) || !worker(ram, "memory", n))
            return false;
        const auto& intervals = timing.at("timing");
        if (intervals.at("selection_to_first_frame_seconds").get<double>() <
            intervals.at("selection_wall_seconds").get<double>() +
                intervals.at("render_prepare_first_frame_seconds")
                    .get<double>())
            return false;
        return paired_cohort(timing, ram) && replay_shape(timing, n) &&
            valid_contract(timing, n) && timing_counters(row, timing) &&
            valid_memory(row, ram) &&
            counter(row, "owned_input_bytes_per_loaded_star",
                    timing.at("fixture").at("bytes").get<double>() /
                        static_cast<double>(n));
    }
} // namespace msc::bench::owned_comparison
