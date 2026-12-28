#include "bench/workload.hh"

#include "bench/config_private.hh"
#include "bench/options.hh"
#include "bench/workload_private.hh"
#include "cli/config.hh"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <toml.hpp>

namespace msc::bench
{
    namespace
    {
        std::string positive(const toml::table& table, std::string_view key)
        {
            const auto value = table[key].value<std::int64_t>();
            if (!table[key].is_integer() || !value || *value <= 0)
                throw std::runtime_error(
                    "Missing or wrong positive integer: benchmarks." +
                    std::string{key});
            return std::to_string(*value);
        }

        std::string counts(const toml::table& table)
        {
            const auto* list = table["counts"].as_array();
            if (!list)
                throw std::runtime_error(
                    "Missing or wrong type: benchmarks.counts");
            if (list->empty())
                return "auto";
            std::string result;
            for (const auto& item : *list)
            {
                const auto value = item.value<std::int64_t>();
                if (!item.is_integer() || !value || *value <= 0)
                    throw std::runtime_error("Invalid benchmarks.counts entry");
                if (!result.empty())
                    result += ',';
                result += std::to_string(*value);
            }
            return result;
        }

        Experiments config_experiments(const toml::table& table)
        {
            const auto* list = table["experiments"].as_array();
            if (!list)
                throw std::runtime_error("Wrong type: benchmarks.experiments "
                                         "must be a string array");
            std::string result;
            for (const auto& item : *list)
            {
                const auto value = item.value<std::string>();
                if (!value || value->empty() || *value == "none" ||
                    value->contains(','))
                    throw std::runtime_error(
                        "Invalid benchmarks.experiments entry");
                if (!result.empty())
                    result += ',';
                result += *value;
            }
            return parse_experiments(result);
        }

        void resolve_experiments(const Arguments& args, Workload& result)
        {
            if (args.experiments)
            {
                result.experiments = parse_experiments(*args.experiments);
                return;
            }
            if (result.defaults_consumed || !args.config)
                return;
            const auto path = cli::configuration_path(args.config);
            toml::table root;
            try
            {
                root = toml::parse_file(path.string());
            }
            catch (const toml::parse_error&)
            {
                // Other settings already suffice. A missing or unreadable
                // optional experiment source leaves the default suite active.
                return;
            }
            const auto* table = root["benchmarks"].as_table();
            if (table && table->contains("experiments"))
            {
                result.experiments = config_experiments(*table);
                result.config_path = path;
                result.config_consumed = true;
            }
        }

        bool needs_reference(const Arguments& args)
        {
            // Only a CLI manual list supplies its first entry as reference.
            return !args.reference && (!args.counts || *args.counts == "auto");
        }

        void read_actions(Arguments& args, Workload& result,
                          const toml::table& table)
        {
            if (!args.prediction && table.contains("predict"))
            {
                args.prediction = positive(table, "predict");
                result.prediction_source = "config";
            }
            if (!args.extrapolation)
            {
                const auto value = table["allow_extrapolation"].value<bool>();
                if (!table["allow_extrapolation"].is_boolean() || !value)
                    throw std::runtime_error("Missing or wrong type: "
                                             "benchmarks.allow_extrapolation");
                args.extrapolation = *value ? "true" : "false";
                result.extrapolation_source = "config";
            }
        }

        void read_defaults(Arguments& args, Workload& result)
        {
            const bool reference_needed = needs_reference(args);
            result.config_path = cli::configuration_path(args.config);
            const auto root = toml::parse_file(result.config_path.string());
            const auto& table = benchmark_config_table(root);
            result.config_consumed = true;
            result.defaults_consumed = true;
            if (!args.experiments && table.contains("experiments"))
                result.experiments = config_experiments(table);
            if (!args.counts)
            {
                args.counts = counts(table);
                result.counts_source = "config";
            }
            if (reference_needed)
            {
                args.reference = positive(table, "reference_count");
                result.reference_source = "config";
            }
            read_actions(args, result, table);
            if (!args.memory_budget_mib)
            {
                args.memory_budget_mib = positive(table, "memory_budget_mib");
                result.budget_source = "config";
            }
        }

        void informational_defaults(Arguments& args, Workload& result)
        {
            if (!args.counts)
            {
                args.counts = "auto";
                result.counts_source = "informational default";
            }
            if (needs_reference(args))
            {
                args.reference = "1000000";
                result.reference_source = "informational default";
            }
            if (!args.memory_budget_mib)
            {
                args.memory_budget_mib = "2048";
                result.budget_source = "informational default";
            }
        }
    } // namespace

    Workload resolve_workload(const Arguments& supplied)
    {
        auto args = supplied;
        Workload result;
        result.reference_source = args.reference ? "CLI" : "first CLI count";
        result.counts_source = "CLI";
        result.budget_source = "CLI";
        result.prediction_source = args.prediction ? "CLI" : "disabled default";
        result.extrapolation_source =
            args.extrapolation ? "CLI" : "informational default";
        if (args.list)
            informational_defaults(args, result);
        else if (args.defaults_consumed || !args.counts ||
                 !args.memory_budget_mib || needs_reference(args) ||
                 !args.extrapolation)
            read_defaults(args, result);
        resolve_experiments(args, result);
        plan_workload(result, args);
        return result;
    }
} // namespace msc::bench
