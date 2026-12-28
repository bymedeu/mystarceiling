#include "bench/owned.hh"

#include "bench/owned_memory_private.hh"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace msc::bench
{
    OwnedMemory::OwnedMemory(bool enabled) :
        enabled_{enabled}, data_{{"version", 1},
                                 {"enabled", enabled},
                                 {"clock", "CLOCK_MONOTONIC"},
                                 {"unit", "bytes"},
                                 {"status", enabled ? "pending" : "disabled"},
                                 {"checkpoints", nlohmann::json::array()}}
    {
        if (!enabled_)
            return;
        data_["epoch_start_ns"] = owned_detail::monotonic_ns();
        checkpoint("baseline");
        data_["reset_failure"] =
            owned_detail::reset_peak("/proc/self/clear_refs");
        data_["interpretation"] =
            "process resident mappings including host driver; not VRAM; "
            "Linux RSS accounting is approximate";
    }

    void OwnedMemory::checkpoint(std::string_view name)
    {
        if (!enabled_)
            return;
        if (data_.contains("epoch_end_ns"))
            throw std::logic_error("memory checkpoint after epoch end");
        if (name.empty() || name.size() > 64 ||
            data_["checkpoints"].size() >= 32)
            throw std::invalid_argument("invalid memory checkpoint name/count");
        auto value = owned_detail::resident_json(
            owned_detail::read_resident("/proc/self/smaps_rollup", "Rss"),
            "linux/proc/smaps_rollup:Rss/v1");
        value["name"] = name;
        value["monotonic_ns"] = owned_detail::monotonic_ns();
        data_["checkpoints"].push_back(std::move(value));
    }

    nlohmann::json OwnedMemory::finish()
    {
        if (!enabled_ || data_.contains("epoch_end_ns"))
            return data_;
        const auto failure = data_["reset_failure"].get<std::string>();
        const auto peak =
            owned_detail::scoped_peak(failure, "/proc/self/status");
        data_["scoped_peak"] = owned_detail::resident_json(
            peak, "linux/proc/clear_refs=5+status:VmHWM/v1");
        data_["epoch_end_ns"] = owned_detail::monotonic_ns();
        data_["baseline"] = data_["checkpoints"].front();
        const auto all_available = std::ranges::all_of(
            data_["checkpoints"], [](const auto& value)
            { return value.at("available").template get<bool>(); });
        data_["status"] = peak.bytes && all_available ? "complete" : "partial";
        data_.erase("reset_failure");
        return data_;
    }
} // namespace msc::bench
