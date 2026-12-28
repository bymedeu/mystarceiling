#include "bench/owned_process_private.hh"

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

extern char** environ;

namespace msc::bench::owned_detail
{
    std::vector<std::string> worker_environment(const std::string& request)
    {
        if (request.size() > request_limit ||
            request.find('\0') != std::string::npos)
            throw std::invalid_argument("invalid owned environment payload");
        std::vector<std::string> result;
        const auto prefix = std::string(worker_variable) + '=';
        for (auto** entry = environ; *entry != nullptr; ++entry)
            if (!std::string_view{*entry}.starts_with(prefix))
                result.emplace_back(*entry);
        result.push_back(prefix + request);
        return result;
    }
} // namespace msc::bench::owned_detail
