#include <nlohmann/json_fwd.hpp>
#include "bench/owned_report.hh"

#include <nlohmann/json.hpp>

namespace msc::bench
{
    nlohmann::json owned_footprint_ratios(const nlohmann::json& worker)
    {
        using Json = nlohmann::json;
        const auto n = worker.at("loaded_count").get<double>();
        const auto k = worker.at("retained_count").get<double>();
        const auto& footprint = worker.at("footprint");
        const auto scene = footprint.at("scene_reserved_bytes").get<double>();
        const auto upload = footprint.at("upload_payload_bytes").get<double>();
        return {{"loaded_denominator", worker.at("loaded_count")},
                {"retained_denominator", worker.at("retained_count")},
                {"input_bytes_per_loaded_star",
                 footprint.at("input_file_bytes").get<double>() / n},
                {"scene_bytes_per_loaded_star", scene / n},
                {"scene_bytes_per_retained_star",
                 k > 0 ? Json(scene / k) : Json(nullptr)},
                {"upload_bytes_per_retained_star",
                 k > 0 ? Json(upload / k) : Json(nullptr)},
                {"per_retained_status",
                 k > 0 ? "available" : "unavailable: no retained stars"},
                {"encoded_header_treatment",
                 "observed whole-file bytes divided by loaded N"},
                {"scene_capacity_slack_bytes",
                 scene - footprint.at("scene_live_bytes").get<double>()}};
    }
} // namespace msc::bench
