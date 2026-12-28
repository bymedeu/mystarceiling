#include "bench/options.hh"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace msc::bench
{
    namespace
    {
        template <class Number>
        Number number(std::string_view text, std::string_view key)
        {
            Number value{};
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || end != text.data() + text.size() ||
                !std::isfinite(static_cast<double>(value)))
                throw std::runtime_error("Invalid " + std::string{key} + ": " +
                                         std::string{text});
            return value;
        }

        void minimum_time(std::string_view text)
        {
            if (text.empty())
                return; // Upstream accepts an empty minimum as zero seconds.
            if (text.back() == 'x')
            {
                if (number<std::int64_t>(text.substr(0, text.size() - 1),
                                         "benchmark_min_time") <= 0)
                    throw std::runtime_error(
                        "benchmark_min_time iterations must be positive");
                return;
            }
            if (text.back() == 's')
                text.remove_suffix(1);
            if (number<double>(text, "benchmark_min_time") < 0)
                throw std::runtime_error(
                    "benchmark_min_time seconds must be nonnegative");
        }

        void time_unit(std::string_view value)
        {
            constexpr std::array<std::string_view, 5> allowed{"", "s", "ms",
                                                              "us", "ns"};
            if (std::ranges::find(allowed, value) == allowed.end())
                throw std::runtime_error("Invalid benchmark_time_unit");
        }

        constexpr std::array<std::string_view, 13> native_keys{
            "date",
            "host_name",
            "executable",
            "num_cpus",
            "mhz_per_cpu",
            "cpu_scaling_enabled",
            "aslr_enabled",
            "caches",
            "load_avg",
            "library_version",
            "library_build_type",
            "json_schema_version",
            "dry_run"};

        void context_key(std::string_view key)
        {
            if (std::ranges::find(native_keys, key) != native_keys.end())
                throw std::runtime_error(
                    "benchmark_context native identity keys are reserved");
            for (const auto* prefix : {"msc_", "gpu_", "gl_", "glsl_", "glfw_"})
                if (key.starts_with(prefix))
                    throw std::runtime_error("benchmark_context MSC and GPU "
                                             "identity keys are reserved");
        }

        void context_keys(std::string_view value)
        {
            while (!value.empty())
            {
                const auto end = value.find(',');
                const auto entry = value.substr(0, end);
                if (entry.find('=') == std::string_view::npos ||
                    entry.starts_with('='))
                    throw std::runtime_error(
                        "benchmark_context requires key=value entries");
                const auto key = entry.substr(0, entry.find('='));
                context_key(key);
                if (end == std::string_view::npos)
                    break;
                value.remove_prefix(end + 1);
            }
        }

        void validate(std::string_view key, std::string_view value)
        {
            if (key == "--benchmark_context")
                context_keys(value);
            if (key == "--benchmark_min_time")
                minimum_time(value);
            if (key == "--benchmark_min_warmup_time" &&
                number<double>(value, key) < 0)
                throw std::runtime_error(
                    "benchmark_min_warmup_time must be nonnegative");
            if (key == "--benchmark_repetitions" &&
                number<std::int32_t>(value, key) <= 0)
                throw std::runtime_error(
                    "benchmark_repetitions must be positive");
            if (key == "--benchmark_time_unit")
                time_unit(value);
        }
    } // namespace

    void validate_forwarded_flags(const std::vector<std::string>& arguments)
    {
        for (const auto& argument : arguments)
        {
            const std::string_view value{argument};
            const auto split = value.find('=');
            const auto key = value.substr(0, split);
            if (key == "--benchmark_counters_tabular")
                throw std::runtime_error("--benchmark_counters_tabular does "
                                         "not apply to MSC tables");
            if (key == "--benchmark_color")
                throw std::runtime_error(
                    "--benchmark_color was removed; human console results "
                    "always use colour");
            if (key == "--benchmark_repetitions" &&
                split == std::string_view::npos)
                throw std::runtime_error("--benchmark_repetitions requires =N");
            if (split != std::string_view::npos)
                validate(value.substr(0, split), value.substr(split + 1));
        }
    }

} // namespace msc::bench
