#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/gpu_passes.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>

TEST(BenchPassTimestamps, AccountsForBothPassesAndRetainsGaps)
{
    const std::array<GLuint64, 8> values{100, 110, 120, 140,
                                         180, 210, 250, 300};
    const auto time = msc::bench::validate_pass_timestamps(values, 2);
    EXPECT_DOUBLE_EQ(time.full_seconds, 200e-9);
    EXPECT_DOUBLE_EQ(time.star_seconds, 40e-9);
    EXPECT_DOUBLE_EQ(time.display_seconds, 60e-9);
    EXPECT_GT(time.full_seconds, time.star_seconds + time.display_seconds);
}

TEST(BenchPassTimestamps, AllowsTrueZeroPassesWithPositiveWholeBatch)
{
    const std::array<GLuint64, 5> values{100, 110, 110, 110, 120};
    const auto time = msc::bench::validate_pass_timestamps(values, 1);
    EXPECT_GT(time.full_seconds, 0);
    EXPECT_EQ(time.star_seconds, 0);
    EXPECT_EQ(time.display_seconds, 0);
}

TEST(BenchPassTimestamps, RejectsInvalidCountsAndWholeZeroDuration)
{
    const std::array<GLuint64, 5> values{};
    for (const auto frames :
         {0U, 2U, 17U, std::numeric_limits<unsigned>::max()})
        EXPECT_THROW((void)msc::bench::validate_pass_timestamps(values, frames),
                     std::runtime_error);
    EXPECT_THROW((void)msc::bench::validate_pass_timestamps(values, 1),
                 std::runtime_error);
}

TEST(BenchPassTimestamps, RejectsEveryUnorderedBoundaryBeforeSubtraction)
{
    std::array<GLuint64, msc::bench::pass_query_count> ordered{};
    std::iota(ordered.begin(), ordered.end(), GLuint64{100});
    for (std::size_t i = 1; i < ordered.size(); ++i)
    {
        auto values = ordered;
        values[i] = values[i - 1] - 1;
        EXPECT_THROW((void)msc::bench::validate_pass_timestamps(
                         values, msc::bench::replay_frames),
                     std::runtime_error)
            << i;
    }
}

TEST(BenchPassTimestamps, AcceptsLarge64BitValuesAndRejectsWrapping)
{
    const auto maximum = std::numeric_limits<GLuint64>::max();
    const std::array<GLuint64, 5> valid{0, 1, maximum - 2, maximum - 1,
                                        maximum};
    const auto time = msc::bench::validate_pass_timestamps(valid, 1);
    EXPECT_GT(time.star_seconds, 1);
    EXPECT_DOUBLE_EQ(time.display_seconds, 1e-9);
    const std::array<GLuint64, 5> wrapped{maximum - 3, maximum - 2, 0, 1, 2};
    EXPECT_THROW((void)msc::bench::validate_pass_timestamps(wrapped, 1),
                 std::runtime_error);
}

namespace
{
    struct QueryCalls
    {
        std::array<GLuint, msc::bench::pass_query_count> deleted{};
        GLsizei allocated{}, released{};
        GLint bits{64};
        GLenum error{GL_NO_ERROR};
        bool partial{};
        std::array<GLuint64, 2> timestamps{100, 200};
    };

    QueryCalls calls;

    void counter_bits(GLenum, GLenum, GLint* bits)
    {
        *bits = calls.bits;
    }
    GLenum query_error()
    {
        const auto error = calls.error;
        calls.error = GL_NO_ERROR;
        return error;
    }
    void generate_queries(GLsizei count, GLuint* ids)
    {
        calls.allocated = count;
        for (GLsizei i = 0; i < count; ++i)
            ids[i] = calls.partial && i > 1 ? 0 : static_cast<GLuint>(i + 1);
        if (calls.partial)
            calls.error = GL_OUT_OF_MEMORY;
    }
    void delete_queries(GLsizei count, const GLuint* ids)
    {
        calls.released = count;
        std::copy_n(ids, count, calls.deleted.begin());
    }
    void query_counter(GLuint, GLenum)
    {}
    void query_result(GLuint id, GLenum, GLuint64* value)
    {
        *value = calls.timestamps[id - 1];
    }
    void flush_queries()
    {}

    class BenchQueryLifecycle : public testing::Test
    {
    protected:
        void SetUp() override
        {
            calls = {};
            glad_glGetQueryiv = counter_bits;
            glad_glGetError = query_error;
            glad_glGenQueries = generate_queries;
            glad_glDeleteQueries = delete_queries;
            glad_glQueryCounter = query_counter;
            glad_glGetQueryObjectui64v = query_result;
            glad_glFlush = flush_queries;
        }
        void TearDown() override
        {
            glad_glGetQueryiv = bits_;
            glad_glGetError = error_;
            glad_glGenQueries = generate_;
            glad_glDeleteQueries = delete_;
            glad_glQueryCounter = counter_;
            glad_glGetQueryObjectui64v = result_;
            glad_glFlush = flush_;
        }

    private:
        decltype(glad_glFlush) flush_{glad_glFlush};
        decltype(glad_glGetQueryiv) bits_{glad_glGetQueryiv};
        decltype(glad_glGetError) error_{glad_glGetError};
        decltype(glad_glGenQueries) generate_{glad_glGenQueries};
        decltype(glad_glDeleteQueries) delete_{glad_glDeleteQueries};
        decltype(glad_glQueryCounter) counter_{glad_glQueryCounter};
        decltype(glad_glGetQueryObjectui64v) result_{
            glad_glGetQueryObjectui64v};
    };
} // namespace

TEST_F(BenchQueryLifecycle, FixedPoolLivesUntilDestructionAndRejectsEarlyReuse)
{
    {
        msc::bench::GpuPassTimer timer;
        EXPECT_EQ(calls.allocated, 50);
        EXPECT_EQ(calls.released, 0);
        EXPECT_THROW((void)timer.end(), std::runtime_error);
        timer.begin();
        EXPECT_THROW(timer.begin(), std::runtime_error);
        EXPECT_THROW((void)timer.end(), std::runtime_error);
    }
    EXPECT_EQ(calls.released, 50);
    EXPECT_EQ(calls.deleted.front(), 1);
    EXPECT_EQ(calls.deleted.back(), 50);
}

TEST_F(BenchQueryLifecycle, PartialAllocationCleansIdsWhenConstructorThrows)
{
    calls.partial = true;
    EXPECT_THROW(msc::bench::GpuPassTimer{}, std::runtime_error);
    EXPECT_EQ(calls.released, 50);
    EXPECT_EQ(calls.deleted[0], 1);
    EXPECT_EQ(calls.deleted[1], 2);
    EXPECT_EQ(calls.deleted[2], 0);
    calls = {};
    calls.partial = true;
    EXPECT_THROW(msc::bench::GpuTimer{}, std::runtime_error);
    EXPECT_EQ(calls.released, 2);
}

TEST_F(BenchQueryLifecycle, UnsupportedCountersAndGlErrorsFailBeforeAllocation)
{
    calls.bits = 32;
    EXPECT_THROW(msc::bench::GpuPassTimer{}, std::runtime_error);
    calls.bits = 64;
    calls.error = GL_INVALID_ENUM;
    EXPECT_THROW(msc::bench::GpuPassTimer{}, std::runtime_error);
    glad_glQueryCounter = nullptr;
    EXPECT_THROW(msc::bench::GpuPassTimer{}, std::runtime_error);
    EXPECT_EQ(calls.allocated, 0);
    EXPECT_EQ(calls.released, 0);
}

TEST_F(BenchQueryLifecycle,
       MixedTimerMetadataPreservesBaselineDescriptionInEitherOrder)
{
    msc::bench::Metadata metadata;
    msc::bench::record_gpu_timer_metadata(metadata, false);
    const auto baseline = metadata.at("gpu_timer");
    msc::bench::record_gpu_timer_metadata(metadata, true);
    EXPECT_EQ(metadata.at("gpu_timer"), baseline);
    EXPECT_NE(metadata.at("gpu_pass_timer").find("50 queries/16 frames"),
              std::string::npos);
    EXPECT_EQ(metadata.at("gpu_timestamp_counter_bits"), "64");
    const auto probed = metadata.at("gpu_pass_timer");
    msc::bench::record_gpu_timer_metadata(metadata, false);
    EXPECT_EQ(metadata.at("gpu_pass_timer"), probed);
    metadata.clear();
    msc::bench::record_gpu_timer_metadata(metadata, true);
    EXPECT_FALSE(metadata.contains("gpu_timer"));
}

TEST_F(BenchQueryLifecycle,
       BaselineTwoQueryTimerRejectsWrapZeroAndRetrievalErrors)
{
    msc::bench::GpuTimer timer;
    EXPECT_EQ(calls.allocated, 2);
    timer.begin();
    EXPECT_DOUBLE_EQ(timer.end_seconds(), 100e-9);
    calls.timestamps = {200, 100};
    timer.begin();
    EXPECT_THROW((void)timer.end_seconds(), std::runtime_error);
    calls.timestamps = {100, 100};
    timer.begin();
    EXPECT_THROW((void)timer.end_seconds(), std::runtime_error);
    calls.timestamps = {100, 200};
    timer.begin();
    calls.error = GL_INVALID_OPERATION;
    EXPECT_THROW((void)timer.end_seconds(), std::runtime_error);
}
