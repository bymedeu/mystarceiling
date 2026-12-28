#include <nlohmann/json_fwd.hpp>
#include "bench/owned_memory_private.hh"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>

namespace msc::bench::owned_detail
{
    void ResidentSampler::observe(int pid)
    {
        const auto begin = monotonic_ns();
        if (begin < next_ns)
            return;
        next_ns = begin + sample_interval_ns;
        ++opportunities;
        if (samples.size() >= sample_limit)
            return;
        auto resident = read_resident(std::filesystem::path{"/proc"} /
                                          std::to_string(pid) / "status",
                                      "VmRSS");
        samples.push_back({begin, monotonic_ns(), std::move(resident)});
    }

    nlohmann::json ResidentSampler::finish(std::uint64_t begin_ns,
                                           std::uint64_t end_ns) const
    {
        auto values = nlohmann::json::array();
        std::uint64_t maximum{}, previous{}, gap{}, available{};
        for (const auto& sample : samples)
        {
            if (sample.begin_ns < begin_ns || sample.end_ns > end_ns)
                continue;
            auto item =
                resident_json(sample.resident, "linux/proc/status:VmRSS/v1");
            item["monotonic_ns"] = sample.begin_ns;
            item["probe_end_ns"] = sample.end_ns;
            values.push_back(std::move(item));
            if (previous != 0)
                gap = std::max(gap, sample.begin_ns - previous);
            previous = sample.begin_ns;
            if (!sample.resident.bytes)
                continue;
            ++available;
            maximum = std::max(maximum, *sample.resident.bytes);
        }
        const auto dropped = opportunities - samples.size();
        return {
            {"version", 1},
            {"method", "linux/proc/status:VmRSS/v1"},
            {"requested_interval_ns", sample_interval_ns},
            {"available", available != 0},
            {"total_count", opportunities},
            {"raw_count", samples.size()},
            {"count", values.size()},
            {"dropped", dropped},
            {"truncated", dropped != 0},
            {"largest_gap_ns", gap},
            {"maximum_bytes",
             available != 0 ? nlohmann::json(maximum)
                            : nlohmann::json(nullptr)},
            {"reason", available != 0 ? "" : "no available in-epoch samples"},
            {"samples", std::move(values)}};
    }
} // namespace msc::bench::owned_detail
