#include "bench/owned_comparison_private.hh"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace msc::bench::owned_comparison
{
    namespace
    {
        std::optional<std::vector<double>>
        samples(const std::vector<Json>& rows, const char* key)
        {
            std::vector<double> values;
            for (const auto& row : rows)
            {
                if (!row.contains(key) || !row[key].is_number())
                    return std::nullopt;
                const auto value = row[key].get<double>();
                if (!std::isfinite(value) || value < 0)
                    return std::nullopt;
                values.push_back(value);
            }
            if (values.empty())
                return std::nullopt;
            std::ranges::sort(values);
            return values;
        }

        double median(const std::vector<double>& values)
        {
            const auto middle = values.size() / 2;
            return values.size() % 2
                ? values[middle]
                : std::midpoint(values[middle - 1], values[middle]);
        }

        std::string unit(std::string_view key)
        {
            if (key == "owned_warm_frame_mean_seconds")
                return "seconds_per_frame";
            if (key.ends_with("_seconds"))
                return "seconds";
            if (key.ends_with("_retained_star"))
                return "bytes_per_retained_star";
            return key.ends_with("_loaded_star") ? "bytes_per_loaded_star"
                                                 : "bytes";
        }

        void delta(Json& result)
        {
            if (result["old"] == 0)
            {
                result["reason"] = "zero baseline: ratio undefined";
                return;
            }
            const auto change = 100 *
                (result["new"].get<double>() / result["old"].get<double>() - 1);
            if (!std::isfinite(change))
            {
                result["reason"] = "nonfinite ratio";
                return;
            }
            result["change_percent"] = change;
            result["status"] = "available";
            result["reason"] = "compatible fresh-worker repetition medians";
        }

        Json metric(const std::vector<Json>& old,
                    const std::vector<Json>& current, const char* key,
                    const std::string& reason)
        {
            Json result{{"id", key},
                        {"unit", unit(key)},
                        {"direction", "lower"},
                        {"status", "unavailable"},
                        {"old", nullptr},
                        {"new", nullptr},
                        {"change_percent", nullptr},
                        {"old_samples", nullptr},
                        {"new_samples", nullptr}};
            const auto before = samples(old, key);
            const auto after = samples(current, key);
            for (const auto& [label, values] :
                 {std::pair{"old", before}, std::pair{"new", after}})
                if (values)
                {
                    result[label] = median(*values);
                    result[std::string{label} + "_samples"] = *values;
                    result[std::string{label} + "_range"] = {values->front(),
                                                             values->back()};
                }
            if (!reason.empty())
                result["reason"] = reason;
            else if (!before || !after)
                result["reason"] = "missing/nonfinite metric or memory "
                                   "observation unavailable";
            else
                delta(result);
            return result;
        }
    } // namespace

    Json metrics(const std::vector<Json>& old, const std::vector<Json>& current,
                 const std::string& reason)
    {
        auto result = Json::array();
        for (const auto* key : {"owned_selection_wall_seconds",
                                "owned_selection_cpu_seconds",
                                "owned_render_prepare_first_frame_seconds",
                                "owned_selection_to_first_frame_seconds",
                                "owned_warm_frame_mean_seconds",
                                "owned_rss_baseline_bytes",
                                "owned_rss_loaded_bytes",
                                "owned_rss_selected_bytes",
                                "owned_rss_released_bytes",
                                "owned_rss_context_bytes",
                                "owned_rss_ready_bytes",
                                "owned_rss_steady_bytes",
                                "owned_scoped_peak_bytes",
                                "owned_input_file_bytes",
                                "owned_input_bytes_per_loaded_star",
                                "owned_catalogue_live_bytes",
                                "owned_catalogue_reserved_bytes",
                                "owned_scene_live_bytes",
                                "owned_scene_reserved_bytes",
                                "owned_packed_host_reserved_bytes",
                                "owned_upload_payload_bytes",
                                "owned_attachment_payload_bytes",
                                "owned_scene_bytes_per_loaded_star",
                                "owned_scene_bytes_per_retained_star",
                                "owned_upload_bytes_per_retained_star"})
            result.push_back(metric(old, current, key, reason));
        return result;
    }
} // namespace msc::bench::owned_comparison
