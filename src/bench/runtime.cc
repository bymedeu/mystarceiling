#include "bench/runtime.hh"
#include "bench/config_private.hh"

#include "bench/options.hh"
#include "cli/config.hh"

#include <array>
#include <asm-generic/ioctls.h>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/ioctl.h>
#include <system_error>
#include <toml.hpp>
#include <unistd.h>

namespace msc::bench
{
    namespace
    {
        enum class Type
        {
            text,
            boolean,
            integer,
            seconds,
            counters,
            context
        };
        struct Setting
        {
            const char* key;
            const char* flag;
            const char* environment;
            Type type;
        };
        constexpr std::array settings{
            Setting{"min_time", "benchmark_min_time", "BENCHMARK_MIN_TIME",
                    Type::text},
            Setting{"min_warmup_time", "benchmark_min_warmup_time",
                    "BENCHMARK_MIN_WARMUP_TIME", Type::seconds},
            Setting{"repetitions", "benchmark_repetitions",
                    "BENCHMARK_REPETITIONS", Type::integer},
            Setting{"filter", "benchmark_filter", "BENCHMARK_FILTER",
                    Type::text},
            Setting{"enable_random_interleaving",
                    "benchmark_enable_random_interleaving",
                    "BENCHMARK_ENABLE_RANDOM_INTERLEAVING", Type::boolean},
            Setting{"dry_run", "benchmark_dry_run", "BENCHMARK_DRY_RUN",
                    Type::boolean},
            Setting{"time_unit", "benchmark_time_unit", "BENCHMARK_TIME_UNIT",
                    Type::text},
            Setting{"perf_counters", "benchmark_perf_counters",
                    "BENCHMARK_PERF_COUNTERS", Type::counters},
            Setting{"context", "benchmark_context", "BENCHMARK_CONTEXT",
                    Type::context},
            Setting{"verbosity", "v", "V", Type::integer}};

        std::optional<std::string> command_line(const Arguments& args,
                                                const Setting& setting)
        {
            std::optional<std::string> result;
            const std::string flag = std::string{"--"} + setting.flag;
            for (const auto& value : args.forwarded)
                if (value.starts_with(flag + '='))
                    result = value.substr(flag.size() + 1);
                else if (setting.type == Type::boolean && value == flag)
                    result = "true";
            return result;
        }

        std::runtime_error invalid(const std::string& key)
        {
            return std::runtime_error(
                "Missing or wrong type: benchmarks.framework." + key);
        }

        std::string context_value(const toml::node_view<const toml::node>& node)
        {
            const auto* table = node.as_table();
            if (!table)
                throw invalid("context (table of string values required)");
            std::string result;
            for (const auto& [key, value] : *table)
            {
                const auto text = value.value<std::string>();
                if (!text ||
                    key.str().find_first_of(",=") != std::string_view::npos ||
                    text->contains(','))
                    throw invalid("context entry");
                if (!result.empty())
                    result += ',';
                result += std::string{key.str()} + '=' + *text;
            }
            return result;
        }

        std::string counter_value(const toml::node_view<const toml::node>& node)
        {
            const auto* array = node.as_array();
            if (!array)
                throw invalid("perf_counters (string array required)");
            std::string result;
            for (const auto& value : *array)
            {
                const auto text = value.value<std::string>();
                if (!text || text->empty() || text->contains(','))
                    throw invalid("perf_counters entry");
                if (!result.empty())
                    result += ',';
                result += *text;
            }
            return result;
        }

        std::string decimal(double value)
        {
            std::ostringstream text;
            text << std::setprecision(std::numeric_limits<double>::max_digits10)
                 << value;
            return text.str();
        }

        std::string scalar_config(const toml::node_view<const toml::node>& node,
                                  const Setting& setting)
        {
            switch (setting.type)
            {
            case Type::text:
                if (node.is_string())
                    return *node.value<std::string>();
                break;
            case Type::boolean:
                if (node.is_boolean())
                    return *node.value<bool>() ? "true" : "false";
                break;
            case Type::integer:
                if (node.is_integer())
                    return std::to_string(*node.value<std::int64_t>());
                break;
            default:
                if (node.is_number())
                    return decimal(*node.value<double>());
            }
            throw invalid(setting.key);
        }

        std::string from_config(const toml::table& root, const Setting& setting)
        {
            const auto node = root["benchmarks"]["framework"][setting.key];
            if (setting.type == Type::context)
                return context_value(node);
            if (setting.type == Type::counters)
                return counter_value(node);
            return scalar_config(node, setting);
        }

        double numeric(std::string_view text, std::string_view key)
        {
            double value{};
            const auto parsed =
                std::from_chars(text.data(), text.data() + text.size(), value);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != text.data() + text.size() ||
                !std::isfinite(value))
                throw std::runtime_error("Invalid " + std::string{key});
            return value;
        }

        void validate_value(const Setting& setting, const std::string& value)
        {
            if (setting.type == Type::boolean && value != "true" &&
                value != "false")
                throw std::runtime_error(std::string{setting.flag} +
                                         " expects true or false");
            if (setting.type == Type::integer)
            {
                std::int32_t integer{};
                const auto parsed = std::from_chars(
                    value.data(), value.data() + value.size(), integer);
                if (parsed.ec != std::errc{} ||
                    parsed.ptr != value.data() + value.size() || integer < 0 ||
                    (std::string_view{setting.key} == "repetitions" &&
                     integer == 0))
                    throw std::runtime_error(std::string{"Invalid "} +
                                             setting.flag + " integer");
            }
            validate_forwarded_flags(
                {std::string{"--"} + setting.flag + '=' + value});
        }

        std::string canonical(const Setting& setting, const std::string& value)
        {
            const std::string_view key{setting.key};
            if (key == "min_warmup_time" || key == "min_time")
            {
                if (key == "min_time" && value.ends_with('x'))
                    return value;
                auto seconds = std::string_view{value};
                if (seconds.ends_with('s'))
                    seconds.remove_suffix(1);
                std::ostringstream text;
                text << std::setprecision(
                            std::numeric_limits<double>::max_digits10)
                     << (seconds.empty() ? 0 : numeric(seconds, key));
                if (key == "min_time")
                    text << 's';
                return text.str();
            }
            return value;
        }

        const toml::table& read_config(std::optional<toml::table>& config,
                                       Runtime& runtime, const Arguments& args)
        {
            if (!config)
            {
                runtime.config_path = cli::configuration_path(args.config);
                config = toml::parse_file(runtime.config_path.string());
                runtime.config_consumed = true;
                (void)benchmark_config_table(*config);
            }
            return *config;
        }

        void resolve_context(Runtime& result, std::string_view entries)
        {
            // Framework context emplaces into a static environment map.
            // Keep the effective map wholly in the output adapter instead.
            std::erase_if(result.forwarded, [](const auto& flag)
                          { return flag.starts_with("--benchmark_context="); });
            while (!entries.empty())
            {
                const auto end = entries.find(',');
                const auto entry = entries.substr(0, end);
                const auto split = entry.find('=');
                result.custom_context[std::string{entry.substr(0, split)}] =
                    entry.substr(split + 1);
                if (end == std::string_view::npos)
                    break;
                entries.remove_prefix(end + 1);
            }
        }

        void record(Runtime& result, const Setting& setting,
                    const std::string& value, const std::string& source)
        {
            const auto effective = canonical(setting, value);
            if (std::string_view{setting.key} == "context")
                resolve_context(result, effective);
            else
                result.forwarded.push_back(std::string{"--"} + setting.flag +
                                           '=' + effective);
            const auto key = std::string{"msc_"} + setting.flag;
            result.metadata[key + "_input"] = value;
            result.metadata[key + "_effective"] = effective;
            result.metadata[key + "_source"] = source;
            if (const auto* environment = std::getenv(setting.environment))
                result.metadata[key + "_environment"] = environment;
        }

        void resolve_setting(Runtime& result,
                             std::optional<toml::table>& config,
                             const Arguments& args, const Setting& setting)
        {
            for (const auto& argument : args.forwarded)
                if (argument.starts_with(std::string{"--"} + setting.flag +
                                         '='))
                    validate_value(
                        setting,
                        argument.substr(std::string{setting.flag}.size() + 3));
            auto value = command_line(args, setting);
            std::string source = "CLI (last value)";
            if (!value)
                if (const auto* environment = std::getenv(setting.environment))
                {
                    value = environment;
                    source = setting.environment;
                }
            if (!value)
            {
                value = from_config(read_config(config, result, args), setting);
                source = "config";
            }
            validate_value(setting, *value);
            record(result, setting, *value, source);
        }

        std::optional<std::string>
        comparison_path(const Arguments& args,
                        const std::optional<toml::table>& config,
                        const Runtime& runtime)
        {
            if (args.comparison)
                return args.comparison;
            if (!config ||
                !(*config)["benchmarks"].as_table()->contains("compare"))
                return std::nullopt;
            const auto node = (*config)["benchmarks"]["compare"];
            if (!node.is_string())
                throw std::runtime_error(
                    "Invalid benchmarks.compare: expected string");
            const auto path = *node.value<std::string>();
            return path.empty()
                ? path
                : (runtime.config_path.parent_path() / path).string();
        }

        void resolve_console_width(Runtime& result,
                                   const std::optional<toml::table>& config,
                                   const Arguments& args)
        {
            auto input = args.console_width;
            std::string source = input ? "CLI" : "auto default";
            if (!input && config)
            {
                const auto node = (*config)["benchmarks"]["console_width"];
                if (node)
                {
                    if (!node.is_integer())
                        throw std::runtime_error(
                            "Wrong type: benchmarks.console_width");
                    input = std::to_string(*node.value<std::int64_t>());
                    source = "config";
                }
            }
            const auto width = parse_console_width(input.value_or("0"));
            result.console_width =
                width == 0 ? terminal_console_width() : width;
            result.metadata["msc_console_width_input"] = input.value_or("0");
            result.metadata["msc_console_width_effective"] =
                std::to_string(result.console_width);
            result.metadata["msc_console_width_source"] = source;
        }

        void resolve_comparison(Runtime& result,
                                std::optional<toml::table>& config,
                                const Arguments& args)
        {
            const auto baseline = comparison_path(args, config, result);
            result.metadata["msc_comparison_baseline_effective"] =
                baseline.value_or("");
            result.metadata["msc_comparison_baseline_source"] = args.comparison
                ? "CLI"
                : baseline ? "config"
                           : "disabled default";
            if (!baseline || baseline->empty())
                return;
            result.baseline = *baseline;
            auto threshold = args.comparison_threshold;
            if (!threshold)
            {
                const auto node = read_config(
                    config, result,
                    args)["benchmarks"]["compare_threshold_percent"];
                if (!node.is_number())
                    throw std::runtime_error(
                        "Missing or wrong type: "
                        "benchmarks.compare_threshold_percent");
                threshold = decimal(*node.value<double>());
            }
            result.comparison_threshold_percent =
                numeric(*threshold, "comparison threshold");
            if (result.comparison_threshold_percent < 0 ||
                result.comparison_threshold_percent > 100)
                throw std::runtime_error(
                    "Comparison threshold must be in [0,100]");
            result.metadata["msc_comparison_threshold_effective"] =
                decimal(result.comparison_threshold_percent);
            result.metadata["msc_comparison_threshold_source"] =
                args.comparison_threshold ? "CLI" : "config";
        }
    } // namespace

    int terminal_console_width()
    {
        winsize size{};
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0)
            return size.ws_col;
        if (const auto* columns = std::getenv("COLUMNS"))
        {
            int width{};
            const std::string_view text{columns};
            const auto parsed =
                std::from_chars(text.data(), text.data() + text.size(), width);
            if (parsed.ec == std::errc{} &&
                parsed.ptr == text.data() + text.size() && width > 0)
                return width;
        }
        return 80;
    }

    Runtime resolve_runtime(const Arguments& args)
    {
        Runtime result;
        result.forwarded = args.forwarded;
        std::optional<toml::table> config;
        if (args.defaults_consumed)
            (void)read_config(config, result, args);
        for (const auto& setting : settings)
            resolve_setting(result, config, args, setting);
        resolve_comparison(result, config, args);
        resolve_console_width(result, config, args);
        result.metadata["msc_runtime_settings_version"] = "1";
        result.metadata["msc_scheduling_scope"] =
            "Validated effective global flags: CLI > corresponding framework "
            "environment > consumed TOML. "
            "Case overrides, dry-run, warmup and calibration may change actual "
            "iterations/repetitions; values are not observed iterations. "
            "All native repetitions retained; aggregate-only flags normalized "
            "off.";
        return result;
    }
} // namespace msc::bench
