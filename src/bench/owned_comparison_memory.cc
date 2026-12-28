#include "bench/owned_comparison_private.hh"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace msc::bench::owned_comparison
{
    namespace
    {
        bool resident(const Json& value, const char* method)
        {
            if (!value.at("available").is_boolean() ||
                value.at("method") != method || value.at("unit") != "bytes")
                return false;
            if (!value.at("available").get<bool>())
                return value.at("bytes").is_null() &&
                    !value.at("reason").get<std::string>().empty();
            return value.at("bytes").is_number() &&
                std::isfinite(value.at("bytes").get<double>()) &&
                value.at("bytes").get<double>() >= 0;
        }

        bool observed(const Json& row, const Json& value,
                      const std::string& key, const char* method)
        {
            if (!resident(value, method))
                return false;
            return value.at("available").get<bool>() ? row.contains(key) &&
                    row[key].is_number() && row[key] == value.at("bytes")
                                                     : !row.contains(key);
        }

        bool epoch(const Json& value)
        {
            return value.at("enabled") == true && value.at("version") == 1 &&
                value.at("epoch_start_ns").is_number_unsigned() &&
                value.at("epoch_end_ns").is_number_unsigned() &&
                value.at("epoch_start_ns") <= value.at("epoch_end_ns");
        }

        bool checkpoints(const Json& row, const Json& value)
        {
            const std::vector<std::string> expected{
                "baseline", "loaded", "selected", "released",
                "context",  "ready",  "steady"};
            const auto& points = value.at("checkpoints");
            if (points.size() != expected.size() ||
                value.at("baseline") != points.at(0))
                return false;
            auto previous = value.at("epoch_start_ns").get<std::uint64_t>();
            for (std::size_t i = 0; i < expected.size(); ++i)
            {
                const auto& point = points[i];
                const auto time = point.at("monotonic_ns").get<std::uint64_t>();
                if (point.at("name") != expected[i] || time < previous ||
                    time > value.at("epoch_end_ns").get<std::uint64_t>() ||
                    !observed(row, point, "owned_rss_" + expected[i] + "_bytes",
                              "linux/proc/smaps_rollup:Rss/v1"))
                    return false;
                previous = time;
            }
            return true;
        }

        bool sampler_shape(const Json& sampler)
        {
            const auto& samples = sampler.at("samples");
            if (sampler.at("version") != 1 ||
                sampler.at("requested_interval_ns") != 10000000 ||
                sampler.at("method") != "linux/proc/status:VmRSS/v1" ||
                !samples.is_array() || sampler.at("count") != samples.size() ||
                samples.size() > 4096)
                return false;
            return sampler.at("total_count").get<std::uint64_t>() >=
                sampler.at("raw_count").get<std::uint64_t>() &&
                sampler.at("raw_count").get<std::uint64_t>() >= samples.size();
        }

        bool sampler(const Json& value)
        {
            const auto& s = value.at("sampler");
            if (!sampler_shape(s))
                return false;
            const auto begin = value.at("epoch_start_ns").get<std::uint64_t>();
            const auto end = value.at("epoch_end_ns").get<std::uint64_t>();
            const auto valid = [begin, end](const Json& sample)
            {
                return resident(sample, "linux/proc/status:VmRSS/v1") &&
                    sample.at("monotonic_ns").get<std::uint64_t>() >= begin &&
                    sample.at("probe_end_ns").get<std::uint64_t>() <= end &&
                    sample.at("monotonic_ns") <= sample.at("probe_end_ns");
            };
            if (!std::ranges::all_of(s.at("samples"), valid))
                return false;
            return s.at("available").get<bool>()
                ? s.at("maximum_bytes").is_number()
                : s.at("maximum_bytes").is_null() &&
                    !s.at("reason").get<std::string>().empty();
        }
    } // namespace

    bool valid_memory(const Json& row, const Json& record)
    {
        const auto& value = record.at("memory");
        return epoch(value) &&
            observed(row, value.at("scoped_peak"), "owned_scoped_peak_bytes",
                     "linux/proc/clear_refs=5+status:VmHWM/v1") &&
            checkpoints(row, value) && sampler(value);
    }
} // namespace msc::bench::owned_comparison
