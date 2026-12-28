#include "appearance_trial_benchmark.hh"
#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/gpu_passes.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

TEST(BenchGpu, SmallProductionReplayHasTimerAndDeterministicNonemptyPixels)
{
    std::unique_ptr<msc::bench::OffscreenContext> context;
    try
    {
        msc::bench::Metadata metadata;
        context =
            std::make_unique<msc::bench::OffscreenContext>(64, 64, metadata);
    }
    catch (const std::exception& error)
    {
        GTEST_SKIP() << error.what();
    }
    msc::render::TrialSettings settings;
    settings.width = settings.height = 64;
    const std::array<msc::render::TrialStar, 1> stars{
        msc::render::TrialStar{{0, 0, 1}, 0, {255, 128, 64}, {123, 456}}};
    msc::render::trial::Resources resources;
    ASSERT_TRUE(msc::render::trial::initialize(resources, stars, settings));
    ASSERT_TRUE(msc::render::trial::resize(resources, 64, 64));
    const msc::render::trial::State state{settings,
                                          msc::bench::replay_clocks()[0]};
    ASSERT_TRUE(msc::render::trial::render(resources, state));
    std::array<std::uint8_t, 4> first{}, second{};
    glReadBuffer(GL_FRONT);
    glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, first.data());
    msc::bench::GpuTimer timer;
    timer.begin();
    ASSERT_TRUE(msc::render::trial::render(resources, state));
    EXPECT_GT(timer.end_seconds(), 0);
    glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, second.data());
    EXPECT_EQ(first, second);
    EXPECT_GT(first[0], 0);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

namespace
{
    using msc::bench::GpuPassTimer;
    using msc::render::trial::BenchmarkShader;
    using msc::render::trial::Resources;
    using msc::render::trial::State;

    constexpr std::array shader_variants{
        BenchmarkShader::production, BenchmarkShader::twinkle_identity,
        BenchmarkShader::flat_profile,
        BenchmarkShader::flat_profile_twinkle_identity};

    struct FramePixels
    {
        std::vector<float> accumulation;
        std::vector<std::uint8_t> display;
        bool operator==(const FramePixels&) const = default;
    };

    FramePixels read_frame(const Resources& resources)
    {
        const auto size =
            static_cast<std::size_t>(resources.width * resources.height * 4);
        FramePixels pixels{std::vector<float>(size),
                           std::vector<std::uint8_t>(size)};
        glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(0, 0, resources.width, resources.height, GL_RGBA, GL_FLOAT,
                     pixels.accumulation.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glReadBuffer(GL_FRONT);
        glReadPixels(0, 0, resources.width, resources.height, GL_RGBA,
                     GL_UNSIGNED_BYTE, pixels.display.data());
        return pixels;
    }

    void disturb_draw_state()
    {
        glViewport(7, 9, 3, 5);
        glBindVertexArray(0);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, 0);
        glEnable(GL_BLEND);
    }

    void expect_frame_viewport(const Resources& resources)
    {
        std::array<GLint, 4> viewport{};
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        EXPECT_EQ(
            viewport,
            (std::array<GLint, 4>{0, 0, resources.width, resources.height}));
    }

    class BenchGpuPasses : public testing::Test
    {
    protected:
        void SetUp() override
        {
            try
            {
                msc::bench::Metadata metadata;
                context_ = std::make_unique<msc::bench::OffscreenContext>(
                    64, 64, metadata);
            }
            catch (const std::exception& error)
            {
                GTEST_SKIP() << error.what();
            }
            initialize(4);
        }
        void initialize(int rays,
                        BenchmarkShader variant = BenchmarkShader::production)
        {
            variant_ = variant;
            settings_.ray_count = rays;
            settings_.width = settings_.height = 64;
            resources_.reset();
            resources_.emplace();
            const auto up = 1 / std::sqrt(1 + 1.04 * 1.04);
            const std::array<msc::render::TrialStar, 7> stars{
                {{{0, 0, 1}, -1, {255, 128, 64}, {123, 456}},
                 {{0, 0, 1}, 2, {64, 255, 128}, {789, 101}},
                 {{1.04 * up, 0, up}, 0, {128, 64, 255}, {12, 34}},
                 {{0, -.70710678, .70710678}, 3, {255, 255, 64}, {56, 78}},
                 {{-.2, .1, .97}, 6, {255, 255, 255}, {90, 12}},
                 {{0, 0, 1}, 7, {255, 255, 255}, {34, 56}},
                 {{0, 0, -1}, -3, {255, 255, 255}, {78, 90}}}};
            const auto source =
                msc::render::trial::benchmark_vertex_source(variant);
            ASSERT_TRUE(msc::render::trial::initialize(
                *resources_, stars, settings_, source.c_str(),
                msc::render::trial::benchmark_fragment_source(variant)));
            ASSERT_TRUE(msc::render::trial::resize(*resources_, 64, 64));
        }
        std::vector<FramePixels> normal_replay()
        {
            std::vector<FramePixels> result;
            for (const auto& clock : msc::bench::replay_clocks())
            {
                disturb_draw_state();
                const auto drawn = msc::render::trial::render(
                    *resources_, State{settings_, clock});
                EXPECT_TRUE(drawn);
                expect_frame_viewport(*resources_);
                result.push_back(read_frame(*resources_));
            }
            return result;
        }
        void compare_replay()
        {
            const auto normal = normal_replay();
            GpuPassTimer timer;
            std::vector<FramePixels> probed;
            timer.begin();
            for (const auto& clock : msc::bench::replay_clocks())
            {
                disturb_draw_state();
                timer.render_frame(*resources_, State{settings_, clock});
                expect_frame_viewport(*resources_);
                probed.push_back(read_frame(*resources_));
            }
            const auto time = timer.end();
            EXPECT_GT(time.full_seconds, 0);
            EXPECT_GE(time.star_seconds, 0);
            EXPECT_GE(time.display_seconds, 0);
            EXPECT_EQ(normal, probed);
            EXPECT_EQ(normal, normal_replay());
            EXPECT_EQ(normal.front() == normal.back(),
                      variant_ == BenchmarkShader::twinkle_identity ||
                          variant_ ==
                              BenchmarkShader::flat_profile_twinkle_identity);
            for (const auto& frame : normal)
                EXPECT_TRUE(
                    std::ranges::all_of(frame.accumulation, [](float value)
                                        { return std::isfinite(value); }));
            EXPECT_TRUE(std::ranges::any_of(normal.front().accumulation,
                                            [](float value)
                                            { return value > 0; }));
            const auto centre = static_cast<std::size_t>(
                (resources_->height / 2 * resources_->width +
                 resources_->width / 2) *
                4);
            EXPECT_GT(normal.front().display[centre], 0);
            EXPECT_EQ(glGetError(), GL_NO_ERROR);
        }
        std::unique_ptr<msc::bench::OffscreenContext> context_;
        std::optional<Resources> resources_;
        msc::render::TrialSettings settings_;
        BenchmarkShader variant_{};
    };
} // namespace

TEST_F(BenchGpuPasses,
       MatchesFloatAccumulationAndFinalPixelsAcrossReplayAndResize)
{
    for (const int rays : {4, 12, 24})
    {
        initialize(rays);
        compare_replay();
        ASSERT_TRUE(msc::render::trial::resize(*resources_, 48, 32));
        compare_replay();
    }
}

TEST_F(BenchGpuPasses, ExperimentsMatchNormalAndProbedReplayAcrossResize)
{
    for (const auto variant :
         {BenchmarkShader::twinkle_identity, BenchmarkShader::flat_profile,
          BenchmarkShader::flat_profile_twinkle_identity})
    {
        initialize(4, variant);
        compare_replay();
        ASSERT_TRUE(msc::render::trial::resize(*resources_, 48, 32));
        compare_replay();
    }
}

namespace
{
    void expect_neutral_frame(const FramePixels& identity,
                              const FramePixels& neutral)
    {
        ASSERT_EQ(identity.accumulation.size(), neutral.accumulation.size());
        ASSERT_EQ(identity.display.size(), neutral.display.size());
        const auto peak =
            std::max(*std::ranges::max_element(identity.accumulation),
                     *std::ranges::max_element(neutral.accumulation));
        for (std::size_t i = 0; i < identity.accumulation.size(); ++i)
        {
            const auto a = identity.accumulation[i];
            const auto b = neutral.accumulation[i];
            ASSERT_TRUE(std::isfinite(a) && std::isfinite(b));
            // Colour/interpolation/profile/blend rounding is bounded against
            // frame peak: relative error is ill-conditioned in Gaussian tails.
            // The separate vertex-light checks retain their relative bound.
            EXPECT_NEAR(a, b, 64 * std::numeric_limits<float>::epsilon() * peak)
                << i;
            // Two framebuffer LSBs cover float transfer and readback rounding,
            // as in the production display-transfer checks.
            EXPECT_NEAR(identity.display[i], neutral.display[i], 2) << i;
        }
    }
} // namespace

TEST_F(BenchGpuPasses, IdentityMatchesNeutralProductionIncludingOverlapAndEdge)
{
    for (const bool flat : {false, true})
    {
        settings_.twinkle.strength = .12;
        initialize(4,
                   flat ? BenchmarkShader::flat_profile_twinkle_identity
                        : BenchmarkShader::twinkle_identity);
        const auto identity = normal_replay();
        initialize(4,
                   flat ? BenchmarkShader::flat_profile
                        : BenchmarkShader::production);
        const auto animated = normal_replay();
        EXPECT_NE(identity.front(), animated.front());
        settings_.twinkle.strength = 0; // Untimed correctness reference only.
        const auto neutral = normal_replay();
        ASSERT_EQ(identity.size(), neutral.size());
        for (std::size_t i = 0; i < identity.size(); ++i)
            expect_neutral_frame(identity[i], neutral[i]);
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

namespace
{
    float uniform_value(GLuint program, const char* name)
    {
        float value{};
        glGetUniformfv(program, glGetUniformLocation(program, name), &value);
        return value;
    }

    void expect_ray_uniforms(GLuint program, int count)
    {
        GLint actual{};
        glGetUniformiv(program, glGetUniformLocation(program, "ray_count"),
                       &actual);
        EXPECT_EQ(actual, count);
        float sum{};
        for (int i = 0; i < 24; ++i)
        {
            std::array<float, 4> ray{};
            const auto name = "rays[" + std::to_string(i) + ']';
            glGetUniformfv(program, glGetUniformLocation(program, name.c_str()),
                           ray.data());
            EXPECT_TRUE(std::ranges::all_of(ray, [](float value)
                                            { return std::isfinite(value); }));
            if (i < count)
            {
                EXPECT_GT(ray[3], 0);
                EXPECT_NEAR(ray[0] * ray[0] + ray[1] * ray[1], 1,
                            4 * std::numeric_limits<float>::epsilon());
                EXPECT_GE(ray[2], .4F);
                EXPECT_LE(ray[2], 1.F);
            }
            else
                EXPECT_EQ(ray[3], 0);
            sum += ray[3];
        }
        EXPECT_NEAR(sum, 1, count * std::numeric_limits<float>::epsilon());
    }
} // namespace

TEST_F(BenchGpuPasses, RayUniformsNormalizeAtFixedSupportAndProfilesVary)
{
    std::vector<std::vector<float>> profiles;
    float support{};
    for (const int rays : {4, 12, 24})
    {
        initialize(rays);
        auto clock = msc::bench::replay_clocks()[0];
        clock.advance(100); // Replay clocks are frozen.
        ASSERT_TRUE(
            msc::render::trial::render(*resources_, {settings_, clock}));
        expect_ray_uniforms(resources_->stars, rays);
        const auto radius = uniform_value(resources_->stars, "support_radius");
        if (rays == 4)
            support = radius;
        EXPECT_EQ(radius, support);
        EXPECT_EQ(resources_->count, 7);
        EXPECT_FLOAT_EQ(uniform_value(resources_->stars, "ray_length"), 1.5F);
        EXPECT_FLOAT_EQ(uniform_value(resources_->stars, "ray_width"), .2F);
        EXPECT_FLOAT_EQ(uniform_value(resources_->stars, "ray_fraction"), .04F);
        const auto first = read_frame(*resources_);
        ASSERT_TRUE(
            msc::render::trial::render(*resources_, {settings_, clock}));
        EXPECT_EQ(read_frame(*resources_), first);
        profiles.push_back(first.accumulation);
    }
    EXPECT_NE(profiles[0], profiles[1]);
    EXPECT_NE(profiles[1], profiles[2]);
    EXPECT_NE(profiles[0], profiles[2]);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuPasses, SelectedProgramsAcceptUnchangedUniformUploads)
{
    for (const auto variant : shader_variants)
    {
        initialize(4, variant);
        if (!msc::render::trial::flat_profile(variant))
            expect_ray_uniforms(resources_->stars, 4);
        // Optimized-out twinkle/profile/ray uniforms may have location -1.
        // The unchanged production uploads must complete without GL errors.
        ASSERT_TRUE(msc::render::trial::render(
            *resources_, State{settings_, msc::bench::replay_clocks()[0]}));
        const auto radius = uniform_value(resources_->stars, "support_radius");
        EXPECT_TRUE(std::isfinite(radius) && radius > 0);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }
}

TEST_F(BenchGpuPasses, IncompleteAndExcessFramesFailAndCompletedPoolCanBeReused)
{
    GpuPassTimer timer;
    const State frame{settings_, msc::bench::replay_clocks()[0]};
    EXPECT_THROW(timer.render_frame(*resources_, frame), std::runtime_error);
    timer.begin();
    timer.render_frame(*resources_, frame);
    EXPECT_THROW((void)timer.end(), std::runtime_error);
    for (std::size_t i = 1; i < msc::bench::replay_frames; ++i)
        timer.render_frame(*resources_, frame);
    EXPECT_THROW(timer.render_frame(*resources_, frame), std::runtime_error);
    EXPECT_GT(timer.end().full_seconds, 0);
    timer.begin();
    for (std::size_t i = 0; i < msc::bench::replay_frames; ++i)
        timer.render_frame(*resources_, frame);
    EXPECT_GT(timer.end().full_seconds, 0);
}

TEST_F(BenchGpuPasses, DrawErrorsRetainProductionErrorText)
{
    GpuPassTimer timer;
    const State frame{settings_, msc::bench::replay_clocks()[0]};
    timer.begin();
    glEnable(GL_TEXTURE_2D); // Invalid in a core context.
    try
    {
        timer.render_frame(*resources_, frame);
        FAIL() << "Expected production validation failure";
    }
    catch (const std::runtime_error& error)
    {
        EXPECT_STREQ(error.what(), "OpenGL MSC viewer draw failed");
    }
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

namespace
{
    // Scoped GL dispatch interception observes ordering and injects retrieval
    // errors while still executing real queries. No context or renderer state
    // is mocked.
    class QueryTrace
    {
    public:
        QueryTrace()
        {
            active_ = this;
            glad_glQueryCounter = record;
            glad_glGetQueryObjectui64v = retrieve;
            glad_glFinish = finish;
        }
        ~QueryTrace()
        {
            glad_glQueryCounter = counter_;
            glad_glGetQueryObjectui64v = result_;
            glad_glFinish = finish_;
            active_ = nullptr;
        }
        QueryTrace(const QueryTrace&) = delete;
        QueryTrace& operator=(const QueryTrace&) = delete;
        void inject_retrieval_errors(bool enabled)
        {
            inject_error_ = enabled;
        }
        std::vector<GLuint> markers, results;
        std::vector<std::size_t> markers_at_retrieval;
        std::size_t finishes{};

    private:
        bool inject_error_{};
        static void record(GLuint id, GLenum type)
        {
            EXPECT_EQ(type, GL_TIMESTAMP);
            active_->markers.push_back(id);
            active_->counter_(id, type);
        }
        static void retrieve(GLuint id, GLenum type, GLuint64* value)
        {
            EXPECT_EQ(type, GL_QUERY_RESULT);
            active_->results.push_back(id);
            active_->markers_at_retrieval.push_back(active_->markers.size());
            active_->result_(id, type, value);
            if (active_->inject_error_)
                glEnable(GL_TEXTURE_2D);
        }
        static void finish()
        {
            ++active_->finishes;
            active_->finish_();
        }
        inline static QueryTrace* active_{};
        decltype(glad_glQueryCounter) counter_{glad_glQueryCounter};
        decltype(glad_glGetQueryObjectui64v) result_{
            glad_glGetQueryObjectui64v};
        decltype(glad_glFinish) finish_{glad_glFinish};
    };
} // namespace

TEST_F(BenchGpuPasses,
       RecordsExactlyFiftyUniqueMarkersBeforeRetrievalAndDeletesPool)
{
    for (const auto variant : shader_variants)
    {
        initialize(4, variant);
        QueryTrace trace;
        {
            GpuPassTimer timer;
            timer.begin();
            for (const auto& clock : msc::bench::replay_clocks())
                timer.render_frame(*resources_, State{settings_, clock});
            EXPECT_EQ(trace.markers.size(), 49);
            EXPECT_TRUE(trace.results.empty());
            const auto time = timer.end();
            EXPECT_GT(time.full_seconds, 0);
            EXPECT_GE(time.star_seconds, 0);
            EXPECT_GE(time.display_seconds, 0);
            ASSERT_EQ(trace.markers.size(), 50);
            const std::set<GLuint> recorded(trace.markers.begin(),
                                            trace.markers.end());
            EXPECT_EQ(recorded.size(), 50);
            ASSERT_EQ(trace.results.size(), 50);
            EXPECT_EQ(trace.results.front(), trace.markers.back());
            EXPECT_EQ(
                std::set<GLuint>(trace.results.begin(), trace.results.end()),
                recorded);
            EXPECT_TRUE(std::ranges::all_of(trace.markers_at_retrieval,
                                            [](auto count)
                                            { return count == 50; }));
            EXPECT_EQ(trace.finishes, 0);
            EXPECT_EQ(glIsQuery(trace.markers.front()), GL_TRUE);
        }
        for (const auto id : trace.markers)
            EXPECT_EQ(glIsQuery(id), GL_FALSE);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }
}

TEST_F(BenchGpuPasses, FailedDrawPoolIsDeletedBeforeFreshTimerCompletesReplay)
{
    QueryTrace trace;
    {
        GpuPassTimer failed;
        failed.begin();
        glEnable(GL_TEXTURE_2D); // Invalid in a core context.
        EXPECT_THROW(
            failed.render_frame(
                *resources_, State{settings_, msc::bench::replay_clocks()[0]}),
            std::runtime_error);
        ASSERT_EQ(trace.markers.size(), 4);
        for (const auto id : trace.markers)
            EXPECT_EQ(glIsQuery(id), GL_TRUE);
    }
    for (const auto id : trace.markers)
        EXPECT_EQ(glIsQuery(id), GL_FALSE);
    EXPECT_TRUE(trace.results.empty());
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
    GpuPassTimer fresh;
    fresh.begin();
    for (const auto& clock : msc::bench::replay_clocks())
        fresh.render_frame(*resources_, State{settings_, clock});
    const auto time = fresh.end();
    EXPECT_GT(time.full_seconds, 0);
    EXPECT_GE(time.star_seconds, 0);
    EXPECT_GE(time.display_seconds, 0);
    EXPECT_EQ(trace.results.size(), 50);
    EXPECT_EQ(trace.finishes, 0);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchGpuPasses,
       RetrievalErrorsFailWithoutInventedTimingAndPoolCanBeRetrievedAgain)
{
    QueryTrace trace;
    GpuPassTimer timer;
    timer.begin();
    for (const auto& clock : msc::bench::replay_clocks())
        timer.render_frame(*resources_, State{settings_, clock});
    trace.inject_retrieval_errors(true);
    EXPECT_THROW((void)timer.end(), std::runtime_error);
    EXPECT_EQ(trace.results.size(), 50);
    trace.inject_retrieval_errors(false);
    timer.begin();
    for (const auto& clock : msc::bench::replay_clocks())
        timer.render_frame(*resources_, State{settings_, clock});
    EXPECT_GT(timer.end().full_seconds, 0);
    EXPECT_EQ(trace.results.size(), 100);
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}
