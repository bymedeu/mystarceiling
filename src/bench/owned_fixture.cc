#include <ios>
#include <nlohmann/json_fwd.hpp>
#include <zconf.h>
#include "bench/fixtures.hh"
#include "bench/owned.hh"

#include "bench/owned_fixture_private.hh"

#include <mystarceiling/catalogue/binary_catalogue.hh>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <zlib.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace msc::bench
{
    std::uint32_t owned_file_crc32(const std::filesystem::path& path)
    {
        std::ifstream input{path, std::ios::binary};
        if (!input)
            throw std::runtime_error("Cannot open owned fixture for CRC32");
        auto checksum = crc32(0, Z_NULL, 0);
        std::array<unsigned char, 32768> buffer{};
        while (input)
        {
            input.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
            checksum = crc32(checksum, buffer.data(),
                             static_cast<uInt>(input.gcount()));
        }
        if (!input.eof())
            throw std::runtime_error("Cannot read owned fixture for CRC32");
        return static_cast<std::uint32_t>(checksum);
    }

    nlohmann::json owned_fixture_metadata(const std::filesystem::path& path,
                                          std::size_t count)
    {
        const auto info = catalogue::read_binary_catalogue_info(path);
        if (!info || info->records != count)
            throw std::runtime_error("Owned fixture header/count mismatch");
        return {
            {"version", 1},
            {"seed", std::to_string(fixture_seed)},
            {"identity", "msc-owned-icrs-splitmix-v1"},
            {"crc32", owned_file_crc32(path)},
            {"bytes", std::filesystem::file_size(path)},
            {"records", count},
            {"header_bytes", owned_header_bytes},
            {"record_bytes", owned_record_bytes},
            {"format", "MSC binary catalogue v3; prepared J2016"},
            {"order", "accepted deterministic stream order; count prefixes"},
            {"field_definition",
             "uniform RA and sin(dec); G in [-1,8); RGB8 0..255; SplitMix64 "
             "ID; GaiaDR3/Hipparcos2; zero proper motion; parallax 1 mas"},
            {"horizon_sign_envelope", owned_coordinate_tolerance}};
    }

    nlohmann::json create_owned_fixture(const OwnedRequest& request)
    {
        (void)planned_owned_bytes(request.count);
        std::vector<catalogue::CatalogueStar> stars;
        stars.reserve(request.count);
        OwnedFixtureStream stream;
        for (std::size_t i = 0; i < request.count; ++i)
            stars.push_back(stream.next());
        const auto written =
            catalogue::write_binary_catalogue(request.fixture_path, stars);
        if (!written)
            throw std::runtime_error(written.error().detail);
        std::vector<catalogue::CatalogueStar>{}.swap(stars);
        const auto decoded =
            catalogue::read_binary_catalogue(request.fixture_path);
        if (!decoded || decoded->size() != request.count)
            throw std::runtime_error("Owned fixture round-trip decode failed");
        validate_owned_input(*decoded);
        return {{"protocol_version", 1},
                {"role", "fixture"},
                {"count", request.count},
                {"status", "ok"},
                {"fixture",
                 owned_fixture_metadata(request.fixture_path, request.count)}};
    }
} // namespace msc::bench
