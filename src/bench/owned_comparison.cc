#include "bench/owned_comparison.hh"
#include <nlohmann/json_fwd.hpp>
#include "bench/owned_comparison_private.hh"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace msc::bench
{
    namespace
    {
        using Json = nlohmann::json;
        std::string reason(const std::string& name,
                           const std::vector<Json>& old,
                           const std::vector<Json>& current,
                           const Json& old_report, const Json& new_report)
        {
            if (old.empty())
                return "new only: baseline case missing";
            if (current.empty())
                return "old only: current case missing (selection may differ)";
            if (const auto why =
                    owned_comparison::evidence_reason(name, old, old_report);
                !why.empty())
                return "baseline " + why;
            if (const auto why = owned_comparison::evidence_reason(
                    name, current, new_report);
                !why.empty())
                return "current " + why;
            if (const auto why = owned_comparison::context_reason(
                    old_report.at("context"), new_report.at("context"));
                !why.empty())
                return why;
            return owned_comparison::cohort(name, old_report) ==
                    owned_comparison::cohort(name, new_report)
                ? ""
                : "owned logical input/settings/measurement/environment cohort "
                  "differs";
        }
    } // namespace

    nlohmann::json compare_owned_case(const std::string& name,
                                      const std::vector<Json>& old,
                                      const std::vector<Json>& current,
                                      const Json& old_report,
                                      const Json& new_report)
    {
        const auto why = reason(name, old, current, old_report, new_report);
        return {{"native_case", name},
                {"status", why.empty() ? "available" : "unavailable"},
                {"reason",
                 why.empty()
                     ? "compatible owned task/input/settings/quality cohort"
                     : why},
                {"old_repetitions", old.size()},
                {"new_repetitions", current.size()},
                {"variability_limit",
                 old.size() < 2 || current.size() < 2
                     ? "single repetition: variability unavailable; no "
                       "confidence claim"
                     : "fresh worker repetition ranges/CVs are descriptive; no "
                       "significance claim"},
                {"metrics", owned_comparison::metrics(old, current, why)}};
    }
} // namespace msc::bench
