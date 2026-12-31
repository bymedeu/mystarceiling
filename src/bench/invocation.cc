#include "bench/invocation.hh"

#include "bench/gpu.hh"
#include "bench/options.hh"
#include "bench/runtime.hh"

#include <benchmark/benchmark_api.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/utsname.h>

namespace msc::bench
{
    namespace
    {
        std::string cpu_model()
        {
            std::ifstream input{"/proc/cpuinfo"};
            for (std::string line; std::getline(input, line);)
            {
                if (!line.starts_with("model name"))
                    continue;
                const auto colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                const auto start = line.find_first_not_of(" \t", colon + 1);
                if (start != std::string::npos)
                    return line.substr(start);
            }
            return "unavailable: no model name in /proc/cpuinfo";
        }

        void host_metadata(Metadata& metadata)
        {
            metadata["msc_cpu_model"] = cpu_model();
            utsname host{};
            if (uname(&host) != 0)
            {
                metadata["msc_os"] = "unavailable: uname failed";
                return;
            }
            metadata["msc_os"] = host.sysname;
            metadata["msc_os_release"] = host.release;
            metadata["msc_architecture"] = host.machine;
        }

        std::string formats(const Formats& value)
        {
            if (value.disabled)
                return "none";
            if (value.console && value.json)
                return "console,json";
            return value.json ? "json" : "console";
        }

        void output_metadata(Metadata& metadata, const Output& output)
        {
            metadata["msc_config_consumed"] =
                output.config_consumed ? "true" : "false";
            if (output.config_consumed)
                metadata["msc_config_path"] = output.config_path.string();
            metadata["msc_output_formats"] = formats(output.formats);
            metadata["msc_output_destination"] = output.destination;
            metadata["msc_output_formats_source"] = output.formats_source;
            metadata["msc_output_destination_source"] =
                output.destination_source;
            metadata["msc_config_identity_scope"] =
                "Consumed config path and effective output/workload defaults "
                "only; "
                "no whole-file identity or unconsumed config contents.";
        }
    } // namespace

    Metadata invocation_metadata(const Arguments& args, const Output& output,
                                 const std::string& executable,
                                 const Runtime& runtime)
    {
        Metadata metadata;
        host_metadata(metadata);
        metadata["msc_invocation_cwd"] =
            std::filesystem::current_path().string();
        metadata["msc_invocation_argc"] =
            std::to_string(args.original.size() + 1);
        metadata["msc_invocation_arg_0"] = args.invoked_as;
        metadata["msc_invocation_executable"] = executable;
        metadata["msc_invocation_arguments_scope"] =
            "Original argv strings, one field per argument; executable is "
            "separately resolved.";
        for (std::size_t i = 0; i < args.original.size(); ++i)
            metadata["msc_invocation_arg_" + std::to_string(i + 1)] =
                args.original[i];
        output_metadata(metadata, output);
        metadata["msc_output_formats_effective"] = formats(output.formats);
        metadata["msc_output_destination_effective"] = output.destination;
        metadata["msc_benchmark_filter_observed"] =
            benchmark::GetBenchmarkFilter();
        metadata.insert(runtime.metadata.begin(), runtime.metadata.end());
        return metadata;
    }
} // namespace msc::bench
