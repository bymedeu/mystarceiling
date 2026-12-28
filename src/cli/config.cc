#include "config.hh"
#include <cstddef>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <mystarceiling/core/astronomy/stellar_measurements.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <toml.hpp>
#include <utility>

#include "logging.hh"

namespace msc::cli
{
    namespace
    {
        using core::astronomy::ApparentMagnitude;
        std::filesystem::path xdg_root(const char* variable,
                                       const char* fallback)
        {
            const auto* value = std::getenv(variable);
            if (value && std::filesystem::path{value}.is_absolute())
                return value;
            const auto* home = std::getenv("HOME");
            if (!home || !std::filesystem::path{home}.is_absolute())
                throw std::runtime_error(
                    std::string{variable} +
                    " needs an absolute path or absolute HOME");
            return std::filesystem::path{home} / fallback;
        }

        std::filesystem::path resolve(const std::filesystem::path& base,
                                      const std::string& value)
        {
            return (base / value).lexically_normal();
        }

        void check_keys(const toml::table& table, std::string_view section,
                        std::span<const std::string_view> allowed)
        {
            for (const auto& [key, node] : table)
                if (std::ranges::find(allowed, key.str()) == allowed.end())
                    throw std::runtime_error(
                        "Unknown setting: " + std::string{section} +
                        std::string{key.str()});
        }

        void check_keys(const toml::table& table, std::string_view section,
                        std::initializer_list<std::string_view> allowed)
        {
            check_keys(table, section,
                       std::span{allowed.begin(), allowed.size()});
        }

        void check_section(const toml::table& table, std::string_view section,
                           std::initializer_list<std::string_view> allowed)
        {
            const auto* child = table[section].as_table();
            if (!child)
                throw std::runtime_error("Missing or wrong type: " +
                                         std::string{section});
            check_keys(*child, std::string{section} + ".", allowed);
        }

        std::string required_string(const toml::table& table,
                                    std::string_view section,
                                    std::string_view key)
        {
            const auto value = table[section][key].value<std::string>();
            if (!value)
                throw std::runtime_error(
                    "Missing or wrong type: " + std::string{section} + "." +
                    std::string{key});
            return *value;
        }

        toml::table parse_config(const std::filesystem::path& path)
        {
            try
            {
                return toml::parse_file(path.string());
            }
            catch (const toml::parse_error& error)
            {
                std::ostringstream message;
                message << "Invalid config " << path << ": " << error;
                throw std::runtime_error(message.str());
            }
        }

        std::size_t required_count(const toml::table& table,
                                   std::string_view section,
                                   std::string_view key)
        {
            const auto node = table[section][key];
            const auto name = std::string{section} + "." + std::string{key};
            if (!node.is_integer())
                throw std::runtime_error("Missing or wrong type: " + name);
            const auto number = *node.value<std::int64_t>();
            if (number < 0 || !std::in_range<std::size_t>(number))
                throw std::runtime_error("Invalid " + name + ": out of range");
            return static_cast<std::size_t>(number);
        }

        void check_benchmark_keys(const toml::table& table)
        {
            if (table.contains("benchmarks"))
                check_section(table, "benchmarks",
                              {"formats", "json_output", "reference_count",
                               "counts", "memory_budget_mib", "predict",
                               "allow_extrapolation", "compare",
                               "compare_threshold_percent", "console_width",
                               "framework", "experiments"});
            if (const auto* framework =
                    table["benchmarks"]["framework"].as_table())
                check_keys(*framework, "benchmarks.framework.",
                           {"min_time", "min_warmup_time", "repetitions",
                            "filter", "enable_random_interleaving", "dry_run",
                            "time_unit", "perf_counters", "context",
                            "verbosity"});
        }

        std::optional<std::string>
        view_string(const toml::table& table, std::string_view key,
                    const std::optional<std::string>& override)
        {
            if (override)
                return override;
            const auto node = table["view"][key];
            if (!node)
                return std::nullopt;
            if (const auto value = node.value_exact<std::string>())
                return value;
            throw std::runtime_error("Invalid view." + std::string{key} +
                                     ": expected a string");
        }

        std::size_t cli_count(const std::string& text, std::string_view setting)
        {
            std::size_t number{};
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), number);
            if (error != std::errc{} || end != text.data() + text.size())
                throw std::runtime_error("Invalid " + std::string{setting} +
                                         ": expected unsigned integer");
            return number;
        }

        ApparentMagnitude cli_magnitude(std::string_view text)
        {
            if (text.starts_with('+') && !text.starts_with("+-"))
                text.remove_prefix(1);
            double number{};
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), number);
            const auto magnitude = ApparentMagnitude::try_from_gaia_g(number);
            if (error != std::errc{} || end != text.data() + text.size() ||
                !magnitude)
                throw std::runtime_error(
                    "Invalid --magnitude: expected a finite number");
            return *magnitude;
        }

        std::optional<ApparentMagnitude>
        view_magnitude(const toml::table& table, const Overrides& overrides)
        {
            if (overrides.magnitude)
                return cli_magnitude(*overrides.magnitude);
            const auto node = table["view"]["magnitude"];
            if (!node)
                return std::nullopt;
            if (const auto integer = node.value_exact<std::int64_t>())
                return *ApparentMagnitude::try_from_gaia_g(
                    static_cast<double>(*integer));
            if (const auto value = node.value_exact<double>())
                if (const auto magnitude =
                        ApparentMagnitude::try_from_gaia_g(*value))
                    return *magnitude;
            throw std::runtime_error(
                "Invalid view.magnitude: expected a finite integer or float");
        }

        bool read_pause(const toml::table& table, const Overrides& overrides)
        {
            if (overrides.time_paused)
            {
                if (*overrides.time_paused == "true")
                    return true;
                if (*overrides.time_paused == "false")
                    return false;
                throw std::runtime_error(
                    "Invalid --time-paused: expected true or false");
            }
            const auto node = table["view"]["time_paused"];
            if (!node)
                return default_view_playback.paused;
            if (const auto paused = node.value_exact<bool>())
                return *paused;
            throw std::runtime_error(
                "Invalid view.time_paused: expected a boolean");
        }

        std::uint32_t read_speed(const toml::table& table,
                                 const Overrides& overrides)
        {
            const auto name =
                overrides.time_speed ? "--time-speed" : "view.time_speed";
            auto count = std::size_t{100};
            if (overrides.time_speed)
                count = cli_count(*overrides.time_speed, name);
            else if (table["view"]["time_speed"])
                count = required_count(table, "view", "time_speed");
            if (count == 0 || !std::in_range<std::uint32_t>(count))
                throw std::runtime_error(
                    "Invalid " + std::string{name} +
                    ": expected a positive 32-bit percentage");
            return static_cast<std::uint32_t>(count);
        }

        char playback_key(const toml::table& table, std::string_view action)
        {
            const auto value = table[action].value_exact<std::string>();
            if (value)
            {
                if (*value == "Space")
                    return ' ';
                if (*value == "Escape")
                    return 0x1b;
                if (value->size() == 1)
                {
                    const char key = value->front();
                    if (key >= 'A' && key <= 'Z')
                        return key;
                    if (key >= 'a' && key <= 'z')
                        return static_cast<char>(key - 'a' + 'A');
                }
            }
            throw std::runtime_error(
                "Invalid view.keys." + std::string{action} +
                ": expected one ASCII letter, Space or Escape");
        }

        struct Action
        {
            std::string_view name;
            char render::PlaybackKeys::* key{};
        };
        using Keys = render::PlaybackKeys;
        constexpr std::array playback_actions{
            Action{"pause_time", &Keys::pause},
            Action{"slower_time", &Keys::slower},
            Action{"faster_time", &Keys::faster},
            Action{"reverse_time", &Keys::reverse},
            Action{"picture_mode", &Keys::picture},
            Action{"close", &Keys::close},
            Action{"look_up", &Keys::up},
            Action{"look_left", &Keys::left},
            Action{"look_down", &Keys::down},
            Action{"look_right", &Keys::right},
            Action{"zoom_out", &Keys::zoom_out},
            Action{"zoom_in", &Keys::zoom_in}};

        void validate_playback_keys(const Keys& keys)
        {
            for (std::size_t i = 0; i < playback_actions.size(); ++i)
                for (std::size_t j = 0; j < i; ++j)
                    if (keys.*(playback_actions[i].key) ==
                        keys.*(playback_actions[j].key))
                        throw std::runtime_error(
                            "Conflicting view.keys actions: " +
                            std::string{playback_actions[j].name} + " and " +
                            std::string{playback_actions[i].name});
        }

        void read_playback_keys(Keys& keys, const toml::table& table)
        {
            const auto node = table["view"]["keys"];
            if (!node)
                return;
            constexpr auto names = []
            {
                std::array<std::string_view, playback_actions.size()> result{};
                std::ranges::transform(playback_actions, result.begin(),
                                       &Action::name);
                return result;
            }();
            const auto* bindings = node.as_table();
            if (!bindings)
                throw std::runtime_error("Missing or wrong type: keys");
            check_keys(*bindings, "keys.", names);
            for (const auto& action : playback_actions)
                if (bindings->contains(action.name))
                    keys.*(action.key) = playback_key(*bindings, action.name);
            validate_playback_keys(keys);
        }


        void read_view_settings(Settings& settings, const toml::table& table,
                                const Overrides& overrides)
        {
            settings.location =
                view_string(table, "location", overrides.location);
            settings.time = view_string(table, "time", overrides.time);
            settings.timezone =
                view_string(table, "timezone", overrides.timezone);
            settings.playback = {read_pause(table, overrides),
                                 read_speed(table, overrides)};
            read_playback_keys(settings.playback_keys, table);
            settings.magnitude = view_magnitude(table, overrides);
        }

        Settings read_settings(const std::filesystem::path& path,
                               const Overrides& overrides, bool viewing)
        {
            const auto table = parse_config(path);
            check_keys(
                table, "",
                {"catalogue", "sources", "view", "logging", "benchmarks"});
            check_benchmark_keys(table);
            check_section(table, "catalogue", {"path", "capacity"});
            check_section(table, "view",
                          {"quantity", "magnitude", "location", "time",
                           "timezone", "time_paused", "time_speed", "keys"});
            check_section(table, "logging", {"file", "level"});
            check_section(table, "sources", {"gaia", "hipparcos"});
            const auto base = path.parent_path();
            Settings settings;
            settings.catalogue =
                resolve(base, required_string(table, "catalogue", "path"));
            if (viewing)
                read_view_settings(settings, table, overrides);
            if (!settings.magnitude || table["view"]["quantity"])
                settings.quantity = required_count(table, "view", "quantity");
            settings.capacity = required_count(table, "catalogue", "capacity");
            settings.gaia =
                resolve(base, required_string(table, "sources", "gaia"));
            settings.hipparcos =
                resolve(base, required_string(table, "sources", "hipparcos"));
            const auto file = required_string(table, "logging", "file");
            settings.log_file =
                file.empty() ? std::filesystem::path{} : resolve(base, file);
            settings.log_level = required_string(table, "logging", "level");
            settings.config_file = path;
            logging_level(settings.log_level);
            return settings;
        }

        toml::table framework_defaults()
        {
            return toml::table{{"min_time", "0.5s"},
                               {"min_warmup_time", 0.0},
                               {"repetitions", 7},
                               {"filter", ""},
                               {"enable_random_interleaving", false},
                               {"dry_run", false},
                               {"time_unit", ""},
                               {"perf_counters", toml::array{}},
                               {"context", toml::table{}},
                               {"verbosity", 0}};
        }

        toml::table benchmark_defaults()
        {
            return toml::table{
                {"formats", toml::array{"console", "json"}},
                {"reference_count", 1000000},
                {"counts", toml::array{}},
                {"experiments", toml::array{}},
                {"memory_budget_mib", 2048},
                {"allow_extrapolation", false},
                {"compare_threshold_percent", 2.0},
                {"console_width", 0},
                {"framework", framework_defaults()},
                {"json_output",
                 (std::filesystem::temp_directory_path() / "latest.json")
                     .string()}};
        }

        void create_defaults(const std::filesystem::path& path)
        {
            const auto data =
                xdg_root("XDG_DATA_HOME", ".local/share") / "mystarceiling";
            const auto count =
                static_cast<std::int64_t>(default_catalogue_count);
            const toml::table table{
                {"catalogue",
                 toml::table{{"path", (data / "catalogue.bin").string()},
                             {"capacity", count}}},
                {"sources",
                 toml::table{
                     {"gaia", (data / "sources/gaia-dr3.csv.gz").string()},
                     {"hipparcos",
                      (data / "sources/hipparcos2-supplement.csv.gz")
                          .string()}}},
                {"view",
                 toml::table{{"quantity", count},
                             {"time_paused", default_view_playback.paused},
                             {"time_speed", default_view_playback.speed}}},
                {"benchmarks", benchmark_defaults()},
                {"logging",
                 toml::table{{"file", "/tmp/mystarceiling.log"},
                             {"level", "warning"}}}};
            std::filesystem::create_directories(path.parent_path());
            std::ofstream output{path, std::ios::out | std::ios::noreplace};
            if (!output)
            {
                if (std::filesystem::exists(path))
                    return; // A concurrent creator won; read and validate its
                            // file.
                throw std::runtime_error("Cannot create config: " +
                                         path.string());
            }
            output << table << '\n';
            output.close();
            if (!output)
                throw std::runtime_error("Cannot write config: " +
                                         path.string());
        }

        void apply_overrides(Settings& settings, const Overrides& overrides)
        {
            const auto cwd = std::filesystem::current_path();
            if (overrides.catalogue)
                settings.catalogue = resolve(cwd, *overrides.catalogue);
            if (overrides.quantity)
                settings.quantity =
                    cli_count(*overrides.quantity, "view.quantity");
            if (overrides.gaia)
                settings.gaia = resolve(cwd, *overrides.gaia);
            if (overrides.hipparcos)
                settings.hipparcos = resolve(cwd, *overrides.hipparcos);
            if (overrides.capacity)
                settings.capacity =
                    cli_count(*overrides.capacity, "catalogue.capacity");
            if (overrides.log_file)
                settings.log_file = overrides.log_file->empty()
                    ? std::filesystem::path{}
                    : resolve(cwd, *overrides.log_file);
            if (overrides.log_level)
                settings.log_level = *overrides.log_level;
            logging_level(settings.log_level);
        }
    } // namespace

    std::filesystem::path
    configuration_path(const std::optional<std::string>& override_path)
    {
        if (override_path && override_path->empty())
            throw std::runtime_error("Invalid --config: empty path");
        return override_path ? std::filesystem::absolute(*override_path)
                             : xdg_root("XDG_CONFIG_HOME", ".config") /
                "mystarceiling/config.toml";
    }

    std::filesystem::path place_catalogue_path()
    {
        return xdg_root("XDG_DATA_HOME", ".local/share") /
            "mystarceiling/locations/places.tsv";
    }

    Settings load_settings(const Overrides& overrides, bool viewing)
    {
        const auto path = configuration_path(overrides.config);
        if (!std::filesystem::exists(path))
            create_defaults(path);
        auto settings = read_settings(path, overrides, viewing);
        apply_overrides(settings, overrides);
        return settings;
    }
} // namespace msc::cli
