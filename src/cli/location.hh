#pragma once

#include <filesystem>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <optional>
#include <string>
#include <string_view>

namespace msc::cli
{
    struct ResolvedLocation
    {
        core::coordinates::ObserverLocation observer;
        std::optional<std::string> timezone;
    };

    // An empty path selects the default catalogue for city queries.
    [[nodiscard]] ResolvedLocation
    resolve_location(std::string_view input,
                     const std::filesystem::path& places_path = {});
} // namespace msc::cli
