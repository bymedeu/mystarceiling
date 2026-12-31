#include <ios>
#include "bench/fixtures.hh"
#include "bench/owned.hh"
#include "bench/owned_fixture_private.hh"
#include "cli/scene_stars.hh"

#include <gtest/gtest.h>
#include <mystarceiling/catalogue/binary_catalogue.hh>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/core/astronomy/star.hh>
#include <mystarceiling/core/coordinates/icrs_to_enu.hh>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
    namespace bench = msc::bench;

    struct FixtureDirectory
    {
        std::filesystem::path path;
        FixtureDirectory() :
            path{
                std::filesystem::temp_directory_path() /
                ("msc-owned-fixture-" + std::to_string(std::random_device{}()))}
        {
            if (!std::filesystem::create_directory(path))
                throw std::runtime_error(
                    "Cannot create fixture test directory");
        }
        ~FixtureDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
        FixtureDirectory(const FixtureDirectory&) = delete;
        FixtureDirectory& operator=(const FixtureDirectory&) = delete;
    };
} // namespace

TEST(BenchOwnedFixture, ExactTinyFileDecodesThroughProductionAndPrefixesMatch)
{
    FixtureDirectory directory;
    const bench::OwnedRequest small{bench::OwnedRole::fixture, 7,
                                    directory.path / "small.bin"};
    const bench::OwnedRequest large{bench::OwnedRole::fixture, 257,
                                    directory.path / "large.bin"};
    const auto first = bench::create_owned_fixture(small);
    const auto second = bench::create_owned_fixture(large);
    ASSERT_EQ(first.at("fixture").at("records"), 7);
    EXPECT_EQ(first.at("fixture").at("bytes"), 32 + 7 * 68);
    EXPECT_EQ(second.at("fixture").at("bytes"),
              std::filesystem::file_size(large.fixture_path));
    const auto a = msc::catalogue::read_binary_catalogue(small.fixture_path);
    const auto b = msc::catalogue::read_binary_catalogue(large.fixture_path);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_EQ(a->size(), 7);
    ASSERT_EQ(b->size(), 257);
    for (std::size_t i = 0; i < a->size(); ++i)
    {
        EXPECT_EQ((*a)[i].source_id(), (*b)[i].source_id());
        EXPECT_EQ((*a)[i].source_catalogue(), (*b)[i].source_catalogue());
        EXPECT_EQ((*a)[i].star().colour(), (*b)[i].star().colour());
        EXPECT_DOUBLE_EQ((*a)[i]
                             .star()
                             .direction()
                             .get_right_ascension()
                             .get_angle()
                             .to_radian(),
                         (*b)[i]
                             .star()
                             .direction()
                             .get_right_ascension()
                             .get_angle()
                             .to_radian());
    }
}

TEST(BenchOwnedFixture, ChecksumIsObservedStableAndDetectsFileMutation)
{
    FixtureDirectory directory;
    bench::OwnedRequest request{bench::OwnedRole::fixture, 31,
                                directory.path / "fixture.bin"};
    const auto first = bench::create_owned_fixture(request);
    const auto second = bench::create_owned_fixture(request);
    EXPECT_EQ(first.at("fixture"), second.at("fixture"));
    const auto original = bench::owned_file_crc32(request.fixture_path);
    {
        std::fstream file{request.fixture_path,
                          std::ios::binary | std::ios::in | std::ios::out};
        file.seekg(-1, std::ios::end);
        char original_byte{};
        file.get(original_byte);
        ASSERT_TRUE(file);
        file.seekp(-1, std::ios::end);
        file.put(static_cast<char>(original_byte ^ 1));
        ASSERT_TRUE(file);
    }
    EXPECT_NE(bench::owned_file_crc32(request.fixture_path), original);
    EXPECT_THROW((void)bench::owned_file_crc32(directory.path / "missing"),
                 std::runtime_error);
}

TEST(BenchOwnedFixture, SphereHasCertifiedHorizonSignsAndVariedSourceFields)
{
    bench::OwnedFixtureStream stream;
    std::array<std::size_t, 2> sources{};
    std::size_t above{}, faint{}, high_ids{};
    double sum_z{}, sum_z2{};
    for (std::size_t i = 0; i < 4096; ++i)
    {
        const auto input = stream.next();
        const auto reference = bench::reference_enu({input.star().direction(),
                                                     bench::owned_observer(),
                                                     bench::owned_rotation()});
        const auto actual = msc::core::coordinates::icrs_to_enu(
            input.star().direction(), bench::owned_observer(),
            bench::owned_rotation());
        EXPECT_GT(std::abs(reference.z()), bench::owned_coordinate_tolerance);
        EXPECT_EQ(reference.z() > 0, actual.z() > 0);
        EXPECT_DOUBLE_EQ(input.star().reference_epoch().julian_year(), 2016);
        ++sources[static_cast<std::size_t>(input.source_catalogue())];
        above += reference.z() > 0;
        faint += input.star().magnitude().gaia_g() > 6;
        high_ids += (input.source_id() >> 32U) != 0;
        const auto z = input.star().direction().to_unit_vector().z();
        sum_z += z;
        sum_z2 += z * z;
    }
    EXPECT_GT(sources[0], 1024);
    EXPECT_GT(sources[1], 1024);
    EXPECT_GT(above, 1024);
    EXPECT_LT(above, 3072);
    EXPECT_GT(faint, 512);
    EXPECT_EQ(high_ids, 4096);
    // Distribution smoke check: a uniform sphere has E[z]=0,E[z²]=1/3.
    // Broad deterministic bounds reject uniform declination without fitting
    // noise.
    EXPECT_LT(std::abs(sum_z / 4096), .05);
    EXPECT_GT(sum_z2 / 4096, .30);
    EXPECT_LT(sum_z2 / 4096, .37);
}

TEST(BenchOwnedFixture,
     StreamedValidationRejectsLostReorderedOrModifiedSurvivors)
{
    bench::OwnedFixtureStream stream;
    std::vector<msc::catalogue::CatalogueStar> input;
    for (std::size_t i = 0; i < 257; ++i)
        input.push_back(stream.next());
    const auto selected = msc::cli::prepare_above_horizon_stars(
        input, bench::owned_observer(), bench::owned_rotation());
    ASSERT_GT(selected.size(), 2);
    EXPECT_NO_THROW(bench::validate_owned_survivors(input.size(), selected));
    auto modified = selected;
    ++modified[1].animation_key.high;
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
    modified = selected;
    std::swap(modified[0], modified[1]);
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
    modified = selected;
    modified.pop_back();
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
    modified = selected;
    modified.push_back(selected.back());
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
}

TEST(BenchOwnedFixture, PreparationValidatesAllInputFieldsAndNotOnlySurvivors)
{
    bench::OwnedFixtureStream stream;
    std::vector<msc::catalogue::CatalogueStar> input;
    for (std::size_t i = 0; i < 31; ++i)
        input.push_back(stream.next());
    EXPECT_NO_THROW(bench::validate_owned_input(input));
    std::swap(input[0], input[1]);
    EXPECT_THROW(bench::validate_owned_input(input), std::runtime_error);
    std::swap(input[0], input[1]);
    const auto original = input[0];
    const auto& star = original.star();
    input[0] = msc::catalogue::CatalogueStar{
        original.source_id(), original.source_catalogue(),
        msc::core::astronomy::Star{star.reference_epoch(),
                                   star.direction(),
                                   star.proper_motion(),
                                   star.parallax(),
                                   star.magnitude(),
                                   {1, 2, 3}}};
    EXPECT_THROW(bench::validate_owned_input(input), std::runtime_error);
}

TEST(BenchOwnedFixture,
     StreamedValidationRejectsCoordinateMagnitudeAndColourDamage)
{
    bench::OwnedFixtureStream stream;
    std::vector<msc::catalogue::CatalogueStar> input;
    for (std::size_t i = 0; i < 31; ++i)
        input.push_back(stream.next());
    const auto selected = msc::cli::prepare_above_horizon_stars(
        input, bench::owned_observer(), bench::owned_rotation());
    ASSERT_FALSE(selected.empty());
    auto modified = selected;
    modified[0].enu = {0, 0, 0};
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
    modified = selected;
    modified[0].magnitude += .01;
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
    modified = selected;
    modified[0].colour = {1, 2, 3};
    EXPECT_THROW(bench::validate_owned_survivors(input.size(), modified),
                 std::runtime_error);
}
