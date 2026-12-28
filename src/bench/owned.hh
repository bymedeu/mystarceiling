#pragma once

#include "bench/gpu.hh"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace msc::bench
{
    struct Workload;
    class Progress;
    enum class OwnedRole
    {
        fixture,
        timing,
        memory
    };
    struct OwnedRequest
    {
        OwnedRole role{OwnedRole::timing};
        std::size_t count{};
        std::filesystem::path fixture_path;
        std::uint32_t fixture_crc32{};
        std::uint64_t fixture_bytes{};
    };
    struct OwnedRecords
    {
        std::vector<nlohmann::json> observations;
    };
    class OwnedMemory
    {
    public:
        explicit OwnedMemory(bool enabled);
        void checkpoint(std::string_view name);
        [[nodiscard]] nlohmann::json finish();

    private:
        bool enabled_{};
        nlohmann::json data_;
    };
    [[nodiscard]] nlohmann::json create_owned_fixture(const OwnedRequest&);
    [[nodiscard]] nlohmann::json run_owned_replay(const OwnedRequest&);
    [[nodiscard]] std::size_t planned_owned_bytes(std::size_t);
    [[nodiscard]] nlohmann::json run_owned_child(const OwnedRequest&);
    [[nodiscard]] std::optional<int> maybe_owned_worker();
    void register_owned_cases(Metadata&, const Workload&, Progress*,
                              OwnedRecords*);
} // namespace msc::bench
