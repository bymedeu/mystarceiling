#include "bench/options.hh"
#include "bench/config_private.hh"
#include "bench/workload_private.hh"

#include "cli/config.hh"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <toml.hpp>
#include <utility>

namespace msc::bench
{
    namespace
    {
        void add_format(Formats& formats, std::string_view item)
        {
            if (item == "console")
                formats.console = true;
            else if (item == "json")
                formats.json = true;
            else if (item == "none")
                formats.disabled = true;
            else
                throw std::runtime_error("Invalid benchmark format: '" +
                                         std::string{item} + "'");
        }

        std::optional<std::string>* workload_field(Arguments& result,
                                                   std::string_view key)
        {
            if (key == "--benchmark_reference")
                return &result.reference;
            if (key == "--benchmark_counts")
                return &result.counts;
            if (key == "--benchmark_memory_budget_mib")
                return &result.memory_budget_mib;
            if (key == "--benchmark_predict")
                return &result.prediction;
            if (key == "--benchmark_allow_extrapolation")
                return &result.extrapolation;
            if (key == "--benchmark_experiments")
                return &result.experiments;
            return nullptr;
        }

        std::optional<std::string>* field(Arguments& result,
                                          std::string_view key)
        {
            if (auto* target = workload_field(result, key))
                return target;
            if (key == "--benchmark_format")
                return &result.formats;
            if (key == "--benchmark_out")
                return &result.destination;
            if (key == "--benchmark_compare")
                return &result.comparison;
            if (key == "--benchmark_compare_threshold_percent")
                return &result.comparison_threshold;
            if (key == "--benchmark_console_width")
                return &result.console_width;
            if (key == "--config")
                return &result.config;
            return nullptr;
        }

        void assign(std::optional<std::string>& target, std::string value,
                    bool allow_empty)
        {
            if (target)
                throw std::runtime_error("Duplicate benchmark/config option");
            if (value.empty() && !allow_empty)
                throw std::runtime_error(
                    "Benchmark/config option needs a nonempty value");
            target = std::move(value);
        }

        std::string config_formats(const toml::table& table)
        {
            const auto* items = table["formats"].as_array();
            if (!items || items->empty())
                throw std::runtime_error(
                    "Missing or wrong type: benchmarks.formats");
            std::string result;
            for (const auto& item : *items)
            {
                const auto value = item.value<std::string>();
                if (!value || value->empty() || value->contains(','))
                    throw std::runtime_error(
                        "Invalid benchmarks.formats entry");
                if (!result.empty())
                    result += ',';
                result += *value;
            }
            return result;
        }


        std::string config_destination(const toml::table& table,
                                       const std::filesystem::path& config)
        {
            const auto value = table["json_output"].value<std::string>();
            if (!value || value->empty())
                throw std::runtime_error(
                    "Missing or wrong type: benchmarks.json_output");
            if (*value == "stdout" || *value == "none")
                return *value;
            return (config.parent_path() / *value).string();
        }

        void read_needed(Arguments& args, const std::filesystem::path& path)
        {
            const auto root = toml::parse_file(path.string());
            const auto& table = benchmark_config_table(root);
            if (!args.destination &&
                table["json_output"].value<std::string>() == "none")
            {
                args.destination = "none";
                return;
            }
            if (!args.formats)
                args.formats = config_formats(table);
            if (parse_formats(*args.formats).disabled)
                return;
            if (!args.destination)
            {
                args.destination = config_destination(table, path);
            }
        }

        void validate_combination(const Output& output)
        {
            if (output.disabled)
                return;
            if (output.formats.console && output.formats.json &&
                output.destination == "stdout")
                throw std::runtime_error("console,json requires a JSON "
                                         "filename; stdout would mix formats");
            if (output.formats.console && !output.formats.json &&
                output.destination != "stdout")
                throw std::runtime_error("console with a file destination is "
                                         "unsupported; use stdout or add json");
        }

        std::filesystem::path configuration_location(const Arguments& args)
        {
            if (args.config || !args.formats || !args.destination)
                return cli::configuration_path(args.config);
            try
            {
                return cli::configuration_path(args.config);
            }
            catch (const std::runtime_error&)
            {
                // No config is consumed and the environment defines no config
                // location.
                return {};
            }
        }

        bool aliases(const std::filesystem::path& left,
                     const std::filesystem::path& right)
        {
            if (right.empty())
                return false;
            std::error_code error;
            if (std::filesystem::equivalent(left, right, error) && !error)
                return true;
            return std::filesystem::weakly_canonical(left) ==
                std::filesystem::weakly_canonical(right);
        }
    } // namespace

    Formats parse_formats(const std::string& value)
    {
        Formats result;
        std::size_t begin{};
        do
        {
            const auto end = value.find(',', begin);
            add_format(result,
                       std::string_view{value}.substr(begin, end - begin));
            if (end == std::string::npos)
                break;
            begin = end + 1;
        }
        while (true);
        if (result.disabled && value != "none")
            throw std::runtime_error("Format none must be used alone");
        return result;
    }

    namespace
    {
        bool truthy(std::string value)
        {
            if (value.size() == 1)
            {
                const auto c = static_cast<unsigned char>(value.front());
                return std::isalnum(c) && c != '0' && c != 'f' && c != 'F' &&
                    c != 'n' && c != 'N';
            }
            std::ranges::transform(
                value, value.begin(), [](unsigned char c)
                { return static_cast<char>(std::tolower(c)); });
            return value != "false" && value != "no" && value != "off";
        }

        void information(Arguments& result, const std::string& value)
        {
            result.help = result.help || value == "--help" || value == "-h";
            result.version = result.version || value == "--version";
            if (value == "--benchmark_list_tests")
                result.list = true;
            if (value.starts_with("--benchmark_list_tests="))
                result.list = truthy(value.substr(23));
        }

        std::string option_value(std::span<const std::string> values,
                                 std::size_t& index, std::size_t split,
                                 const std::string& key)
        {
            if (split != std::string::npos)
                return values[index].substr(split + 1);
            if (key == "--benchmark_allow_extrapolation")
                return "true";
            if (index + 1 == values.size() ||
                values[index + 1].starts_with("--"))
                throw std::runtime_error("Missing value for " + key);
            return values[++index];
        }

        bool consume(Arguments& result, std::span<const std::string> values,
                     std::size_t& index)
        {
            const auto split = values[index].find('=');
            const auto key = values[index].substr(0, split);
            auto* target = field(result, key);
            const bool out_format = key == "--benchmark_out_format";
            if (!target && !out_format)
                return false;
            auto value = option_value(values, index, split, key);
            if (out_format && value != "json")
                throw std::runtime_error("--benchmark_out_format must be json");
            if (target)
                assign(*target, std::move(value),
                       target == &result.experiments);
            return true;
        }
        bool legend_requested(std::span<const std::string> values)
        {
            const auto positional =
                !values.empty() && values.front() == "legend";
            const auto alias = std::ranges::any_of(
                values,
                [](const auto& value)
                {
                    return value == "--benchmark_legend" ||
                        value.starts_with("--benchmark_legend=");
                });
            if (!positional && !alias)
                return false;
            if (values.size() != 1 ||
                (!positional && values.front() != "--benchmark_legend"))
                throw std::runtime_error(
                    "msc_bench legend must be used alone, without a value");
            return true;
        }
    } // namespace

    Arguments parse_arguments(std::span<const std::string> values)
    {
        Arguments result;
        result.original.assign(values.begin(), values.end());
        result.legend = legend_requested(values);
        if (result.legend)
            return result;
        if (const auto* value = std::getenv("BENCHMARK_LIST_TESTS"))
            result.list = truthy(value);
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            information(result, values[i]);
            if (!consume(result, values, i))
                result.forwarded.push_back(values[i]);
        }
        if (result.formats)
            (void)parse_formats(*result.formats);
        if (result.console_width)
            (void)parse_console_width(*result.console_width);
        validate_workload_arguments(result);
        validate_forwarded_flags(result.forwarded);
        // Pin this one effective boolean after upstream's environment and CLI
        // parsing so its information-only branch agrees with ours.
        result.forwarded.push_back(result.list
                                       ? "--benchmark_list_tests=true"
                                       : "--benchmark_list_tests=false");
        return result;
    }

    namespace
    {
        void output_environment(Arguments& args, Output& result)
        {
            if (!args.formats)
                if (const auto* value = std::getenv("BENCHMARK_FORMAT"))
                {
                    args.formats = value;
                    result.formats_source = "BENCHMARK_FORMAT";
                }
            if (!args.destination)
                if (const auto* value = std::getenv("BENCHMARK_OUT"))
                {
                    args.destination = value;
                    result.destination_source = "BENCHMARK_OUT";
                }
        }
    } // namespace

    int parse_console_width(const std::string& text)
    {
        int width{};
        const auto parsed =
            std::from_chars(text.data(), text.data() + text.size(), width);
        if (parsed.ec != std::errc{} ||
            parsed.ptr != text.data() + text.size() || width < 0)
            throw std::runtime_error("Invalid benchmark_console_width integer");
        return width;
    }

    Output resolve_output(const Arguments& supplied)
    {
        auto args = supplied;
        Output result;
        result.formats_source = args.formats ? "CLI" : "config";
        result.destination_source = args.destination ? "CLI" : "config";
        output_environment(args, result);
        if (args.formats)
            result.formats = parse_formats(*args.formats);
        if (result.formats.disabled || args.destination == "none")
        {
            result.disabled = true;
            return result;
        }
        result.config_path = configuration_location(args);
        result.formats_from_config = !args.formats;
        result.destination_from_config = !args.destination;
        result.config_consumed =
            result.formats_from_config || result.destination_from_config;
        if (result.config_consumed)
            read_needed(args, result.config_path);
        if (args.destination == "none")
        {
            result.disabled = true;
            return result;
        }
        result.formats = parse_formats(*args.formats);
        result.destination = args.destination.value_or("");
        result.disabled =
            result.formats.disabled || result.destination == "none";
        validate_combination(result);
        return result;
    }

    void validate_output_path(const Output& output,
                              const std::filesystem::path& executable,
                              std::span<const std::filesystem::path> inputs)
    {
        if (output.disabled || output.destination == "stdout")
            return;
        const std::filesystem::path target{output.destination};
        if (aliases(target, output.config_path) || aliases(target, executable))
            throw std::runtime_error(
                "Benchmark output aliases the configuration or executable");
        if (std::ranges::any_of(output.protected_inputs,
                                [&target](const auto& input)
                                { return aliases(target, input); }))
            throw std::runtime_error(
                "Benchmark output aliases comparison baseline");
        if (std::ranges::any_of(inputs, [&target](const auto& input)
                                { return aliases(target, input); }))
            throw std::runtime_error(
                "Benchmark output aliases a benchmark input");
        if (std::filesystem::exists(target) &&
            !std::filesystem::is_regular_file(target))
            throw std::runtime_error("Benchmark output must be a regular file");
    }
} // namespace msc::bench
