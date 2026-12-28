#include <nlohmann/json_fwd.hpp>
#include <stdlib.h>
#include <string.h>
#include "bench/owned.hh"

#include "bench/owned_process_private.hh"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace msc::bench
{
    namespace
    {
        std::string exit_description(int status)
        {
            if (WIFSIGNALED(status))
                return "signal " + std::to_string(WTERMSIG(status));
            if (WIFEXITED(status))
                return "exit " + std::to_string(WEXITSTATUS(status));
            return "unexpected wait status " + std::to_string(status);
        }

        std::string take_request(const char* environment)
        {
            const auto length =
                strnlen(environment, owned_detail::request_limit + 1);
            if (length > owned_detail::request_limit)
            {
                unsetenv(owned_detail::worker_variable.data());
                throw std::invalid_argument(
                    "owned environment request exceeds limit");
            }
            const std::string request{environment, length};
            if (unsetenv(owned_detail::worker_variable.data()) != 0)
                throw std::runtime_error(
                    "cannot clear owned worker role environment");
            return request;
        }

        nlohmann::json decode_output(const owned_detail::ChildOutput& output,
                                     const OwnedRequest& request)
        {
            try
            {
                auto result = owned_detail::parse_protocol(
                    output.output, owned_detail::response_limit);
                owned_detail::validate_response(result, request);
                return result;
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(
                    "invalid owned worker response: " +
                    std::string(error.what()) +
                    "; diagnostics: " + output.diagnostics);
            }
        }
    } // namespace

    nlohmann::json run_owned_child(const OwnedRequest& request)
    {
        auto output = owned_detail::execute_worker(
            "/proc/self/exe", owned_detail::encode_request(request),
            request.role == OwnedRole::memory);
        if (!WIFEXITED(output.status) || WEXITSTATUS(output.status) != 0)
            throw std::runtime_error(
                "owned " + owned_detail::role_name(request.role) +
                " worker failed (" + exit_description(output.status) +
                "): " + output.diagnostics + "\n" + output.output);
        auto result = decode_output(output, request);
        if (request.role == OwnedRole::memory)
        {
            auto& memory = result.at("memory");
            memory["sampler"] = output.sampler.finish(
                memory.at("epoch_start_ns").get<std::uint64_t>(),
                memory.at("epoch_end_ns").get<std::uint64_t>());
        }
        result["worker_diagnostics"] = output.diagnostics;
        result["worker_diagnostics_truncated"] = output.diagnostics_truncated;
        return result;
    }

    std::optional<int> maybe_owned_worker()
    {
        const auto* environment =
            std::getenv(owned_detail::worker_variable.data());
        if (!environment)
            return std::nullopt;
        try
        {
            const auto request =
                owned_detail::decode_request(take_request(environment));
            const auto result = request.role == OwnedRole::fixture
                ? create_owned_fixture(request)
                : run_owned_replay(request);
            const auto serialized = result.dump();
            if (serialized.size() > owned_detail::response_limit)
                throw std::runtime_error("owned response exceeds limit");
            std::cout << serialized << '\n';
            std::cout.flush();
            return std::cout.good() ? 0 : 1;
        }
        catch (const std::exception& error)
        {
            std::cerr << "owned worker: "
                      << std::string(error.what()).substr(0, 4096) << '\n';
            return 1;
        }
    }
} // namespace msc::bench
