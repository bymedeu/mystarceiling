#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/owned.hh"
#include "bench/owned_fixture_private.hh"
#include "bench/owned_replay_private.hh"
#include "cli/scene_stars.hh"
#include "cli/view_scene.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace
{
    namespace bench = msc::bench;
    namespace trial = msc::render::trial;

    class BenchOwnedReplayGL : public testing::Test
    {
    protected:
        bench::Metadata metadata;
        std::unique_ptr<bench::OffscreenContext> context;
        void SetUp() override
        {
            try
            {
                context =
                    std::make_unique<bench::OffscreenContext>(64, 64, metadata);
            }
            catch (const std::runtime_error& error)
            {
                const std::string message{error.what()};
                if (message.starts_with("GPU unavailable:") ||
                    message.starts_with("GPU unsupported:"))
                    GTEST_SKIP() << message;
                FAIL() << message;
            }
        }
    };

    struct Image
    {
        std::vector<std::array<float, 4>> hdr;
        std::vector<std::array<std::uint8_t, 4>> display;
    };

    Image image(const trial::Resources& resources)
    {
        const auto count =
            static_cast<std::size_t>(resources.width * resources.height);
        Image result{std::vector<std::array<float, 4>>(count),
                     std::vector<std::array<std::uint8_t, 4>>(count)};
        glBindFramebuffer(GL_READ_FRAMEBUFFER, resources.framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, resources.width, resources.height, GL_RGBA, GL_FLOAT,
                     result.hdr.data());
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glReadBuffer(GL_FRONT);
        glReadPixels(0, 0, resources.width, resources.height, GL_RGBA,
                     GL_UNSIGNED_BYTE, result.display.data());
        return result;
    }

    struct FixtureFile
    {
        std::filesystem::path path;
        FixtureFile() :
            path{std::filesystem::temp_directory_path() /
                 ("msc-owned-replay-" + std::to_string(std::random_device{}()))}
        {
            if (!std::filesystem::create_directory(path))
                throw std::runtime_error("Cannot create replay test directory");
        }
        ~FixtureFile()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
        FixtureFile(const FixtureFile&) = delete;
        FixtureFile& operator=(const FixtureFile&) = delete;
    };
} // namespace

TEST_F(BenchOwnedReplayGL,
       OrdinarySceneAndSharedSelectionGiveIdenticalCompletedPixels)
{
    bench::OwnedFixtureStream stream;
    std::vector<msc::catalogue::CatalogueStar> input;
    for (std::size_t i = 0; i < 128; ++i)
        input.push_back(stream.next());
    const auto ordinary = msc::cli::make_view_scene(
        input, bench::owned_observer(), bench::owned_rotation());
    const auto selected = msc::cli::prepare_above_horizon_stars(
        input, bench::owned_observer(), bench::owned_rotation());
    msc::render::TrialSettings settings;
    settings.width = settings.height = 64;
    trial::Resources a, b;
    ASSERT_TRUE(trial::initialize(a, ordinary.stars, settings));
    ASSERT_TRUE(trial::initialize(b, selected, settings));
    ASSERT_TRUE(trial::resize(a, 64, 64));
    ASSERT_TRUE(trial::resize(b, 64, 64));
    EXPECT_GE(a.packed_host_capacity, ordinary.stars.size());
    for (const auto& clock : bench::replay_clocks())
    {
        bench::owned_complete_frame(a, {settings, clock});
        const auto before = image(a);
        bench::owned_complete_frame(b, {settings, clock});
        const auto after = image(b);
        EXPECT_EQ(before.hdr, after.hdr);
        EXPECT_EQ(before.display, after.display);
        EXPECT_TRUE(std::ranges::any_of(before.hdr, [](const auto& pixel)
                                        { return pixel[0] > 0; }));
    }
    EXPECT_NO_THROW(bench::validate_owned_gpu(a, ordinary.stars));
    EXPECT_NO_THROW(bench::validate_owned_gpu(b, selected));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchOwnedReplayGL,
       EmptyOutputInitializesCompletesAndValidatesWithoutReadbackRecords)
{
    msc::render::TrialSettings settings;
    settings.width = settings.height = 64;
    trial::Resources resources;
    ASSERT_TRUE(trial::initialize(resources, {}, settings));
    ASSERT_TRUE(trial::resize(resources, 64, 64));
    EXPECT_EQ(resources.count, 0);
    EXPECT_EQ(resources.packed_host_capacity, 0);
    bench::owned_complete_frame(resources, {settings, {}});
    EXPECT_NO_THROW(bench::validate_owned_gpu(resources, {}));
    const auto empty_image = image(resources);
    for (const auto& pixel : empty_image.hdr)
    {
        EXPECT_EQ(pixel[0], 0);
        EXPECT_EQ(pixel[1], 0);
        EXPECT_EQ(pixel[2], 0);
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchOwnedReplayGL,
       PostReplayValidationRejectsActualUploadedFieldCorruption)
{
    const std::array<msc::render::TrialStar, 1> stars{msc::render::TrialStar{
        {0, 0, 1}, 0, {255, 64, 128}, {0x80000001U, 17}}};
    trial::Resources resources;
    msc::render::TrialSettings settings;
    settings.width = settings.height = 64;
    ASSERT_TRUE(trial::initialize(resources, stars, settings));
    ASSERT_TRUE(trial::resize(resources, 64, 64));
    bench::owned_complete_frame(resources, {settings, {}});
    ASSERT_NO_THROW(bench::validate_owned_gpu(resources, stars));
    glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
    const float corrupt = .5F;
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(corrupt), &corrupt);
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    EXPECT_THROW(bench::validate_owned_gpu(resources, stars),
                 std::runtime_error);
}

TEST_F(BenchOwnedReplayGL,
       LinkedWorkerKeepsActualSurvivorsRawIntervalsAndFullLedger)
{
    context.reset(); // The worker must create its own context after selection.
    FixtureFile directory;
    bench::OwnedRequest request{bench::OwnedRole::fixture, 31,
                                directory.path / "input.bin"};
    const auto fixture = bench::create_owned_fixture(request).at("fixture");
    request.role = bench::OwnedRole::timing;
    request.fixture_crc32 = fixture.at("crc32").get<std::uint32_t>();
    request.fixture_bytes = fixture.at("bytes").get<std::uint64_t>();
    const auto result = bench::run_owned_replay(request);
    EXPECT_EQ(result.at("status"), "ok");
    EXPECT_EQ(result.at("loaded_count"), 31);
    EXPECT_EQ(result.at("examined_count"), 31);
    EXPECT_EQ(result.at("retained_count"), result.at("submitted_count"));
    EXPECT_EQ(result.at("retained_count"),
              result.at("footprint").at("scene_size"));
    EXPECT_LT(result.at("retained_count").get<std::size_t>(), 31);
    EXPECT_GT(result.at("retained_count").get<std::size_t>(), 0);
    EXPECT_EQ(result.at("footprint").at("catalogue_size"), 31);
    EXPECT_EQ(result.at("footprint").at("input_file_bytes"), 32 + 31 * 68);
    EXPECT_EQ(result.at("timing").at("warm_frame_seconds").size(), 16);
    EXPECT_GT(result.at("timing").at("selection_wall_seconds").get<double>(),
              0);
    EXPECT_GE(result.at("timing").at("selection_cpu_seconds").get<double>(), 0);
    EXPECT_GT(result.at("timing")
                  .at("selection_to_first_frame_seconds")
                  .get<double>(),
              result.at("timing")
                  .at("render_prepare_first_frame_seconds")
                  .get<double>());
    for (const auto& frame : result.at("timing").at("warm_frame_seconds"))
        EXPECT_GT(frame.get<double>(), 0);
    EXPECT_FALSE(result.at("memory").at("enabled").get<bool>());
}
