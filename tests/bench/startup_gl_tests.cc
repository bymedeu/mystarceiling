#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"
#include "bench/gpu.hh"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    namespace bench = msc::bench;
    namespace trial = msc::render::trial;
    using msc::render::TrialSettings;
    using msc::render::TrialStar;
    using trial::Instance;

    class BenchStartupGL : public testing::Test
    {
    protected:
        std::unique_ptr<bench::OffscreenContext> context;
        void SetUp() override
        {
            try
            {
                bench::Metadata metadata;
                context = std::make_unique<bench::OffscreenContext>(128, 96,
                                                                    metadata);
            }
            catch (const std::runtime_error& error)
            {
                const std::string message{error.what()};
                if (message.starts_with("GPU unavailable:") ||
                    message.starts_with("GPU unsupported:"))
                    GTEST_SKIP() << message;
                FAIL() << message;
            }
            ASSERT_NE(glfwGetCurrentContext(), nullptr);
            ASSERT_EQ(glGetError(), GL_NO_ERROR);
        }
    };

    std::array<Instance, 3> buffer_fixture()
    {
        // Independent, already packed records; exercise bytes with the high
        // bit set and both integer key words, not just small float-like keys.
        return {Instance{{.25F, -.5F, .75F},
                         -30.F,
                         {0, 127, 255},
                         {0x80000001U, 0xffffffffU}},
                Instance{{-.125F, .5F, -1.F}, 31.F, {255, 0, 1}, {3, 5}},
                Instance{{0, 0, 1.F}, 1.5F, {19, 251, 128}, {0, 0}}};
    }

    void expect_buffer(const trial::Resources& resources,
                       std::span<const Instance> expected)
    {
        ASSERT_TRUE(glIsVertexArray(resources.vao));
        ASSERT_TRUE(glIsBuffer(resources.buffer));
        EXPECT_EQ(resources.count, static_cast<GLsizei>(expected.size()));
        glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
        GLint64 bytes{};
        GLint usage{};
        glGetBufferParameteri64v(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_USAGE, &usage);
        ASSERT_EQ(bytes, static_cast<GLint64>(expected.size_bytes()));
        EXPECT_EQ(usage, GL_STATIC_DRAW);
        std::vector<Instance> actual(expected.size());
        if (!actual.empty())
            glGetBufferSubData(GL_ARRAY_BUFFER, 0,
                               static_cast<GLsizeiptr>(expected.size_bytes()),
                               actual.data());
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            SCOPED_TRACE(i);
            EXPECT_EQ(actual[i].enu, expected[i].enu);
            EXPECT_EQ(actual[i].magnitude, expected[i].magnitude);
            EXPECT_EQ(actual[i].colour, expected[i].colour);
            EXPECT_EQ(actual[i].key.low, expected[i].key.low);
            EXPECT_EQ(actual[i].key.high, expected[i].key.high);
        }
    }

    struct Attribute
    {
        GLuint index{};
        GLint size{}, type{}, normalized{}, integer{};
        std::size_t offset{};
    };

    void expect_attribute(const trial::Resources& resources,
                          const Attribute& expected)
    {
        glBindVertexArray(resources.vao);
        const auto property = [index = expected.index](GLenum name)
        {
            GLint value{};
            glGetVertexAttribiv(index, name, &value);
            return value;
        };
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_ENABLED), GL_TRUE);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_SIZE), expected.size);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_TYPE), expected.type);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_NORMALIZED),
                  expected.normalized);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_INTEGER), expected.integer);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_DIVISOR), 1);
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_STRIDE),
                  static_cast<GLint>(sizeof(Instance)));
        EXPECT_EQ(property(GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING),
                  static_cast<GLint>(resources.buffer));
        void* pointer{};
        glGetVertexAttribPointerv(expected.index,
                                  GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(pointer), expected.offset);
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
    }

    struct Image
    {
        std::vector<std::array<float, 4>> hdr;
        std::vector<std::array<std::uint8_t, 4>> display;
    };

    Image read_image(const trial::Resources& resources)
    {
        const auto pixels =
            static_cast<std::size_t>(resources.width * resources.height);
        Image result{std::vector<std::array<float, 4>>(pixels),
                     std::vector<std::array<std::uint8_t, 4>>(pixels)};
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

    void expect_nonempty_image(const Image& image)
    {
        bool positive{};
        for (const auto& pixel : image.hdr)
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                ASSERT_TRUE(std::isfinite(pixel[channel]));
                EXPECT_GE(pixel[channel], 0);
                positive = positive || pixel[channel] > 0;
            }
        EXPECT_TRUE(positive);
    }

    void replace_geometry(trial::Resources& resources,
                          std::span<const Instance> expected)
    {
        glFinish();
        glDeleteBuffers(1, &resources.buffer);
        glDeleteVertexArrays(1, &resources.vao);
        resources.buffer = 0;
        resources.vao = 0;
        trial::upload_instances(resources, expected);
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
    }

    void missing_buffer(GLsizei count, GLuint* names)
    {
        std::fill_n(names, count, GLuint{});
    }

    struct FailBufferGeneration
    {
        PFNGLGENBUFFERSPROC previous{glad_glGenBuffers};
        FailBufferGeneration()
        {
            glad_glGenBuffers = missing_buffer;
        }
        ~FailBufferGeneration()
        {
            glad_glGenBuffers = previous;
        }
        FailBufferGeneration(const FailBufferGeneration&) = delete;
        FailBufferGeneration& operator=(const FailBufferGeneration&) = delete;
    };
} // namespace

TEST_F(BenchStartupGL, UploadKeepsExactPayloadFieldsAndByteSize)
{
    const auto expected = buffer_fixture();
    trial::Resources resources;
    trial::upload_instances(resources, expected);
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    expect_buffer(resources, expected);
}

TEST_F(BenchStartupGL, EveryAttributeHasItsOwnFormatOffsetBindingAndDivisor)
{
    trial::Resources resources;
    trial::upload_instances(resources, buffer_fixture());
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    const std::array expected{
        Attribute{0, 3, GL_FLOAT, GL_FALSE, GL_FALSE, offsetof(Instance, enu)},
        Attribute{1, 1, GL_FLOAT, GL_FALSE, GL_FALSE,
                  offsetof(Instance, magnitude)},
        Attribute{2, 3, GL_UNSIGNED_BYTE, GL_TRUE, GL_FALSE,
                  offsetof(Instance, colour)},
        Attribute{3, 2, GL_UNSIGNED_INT, GL_FALSE, GL_TRUE,
                  offsetof(Instance, key)}};
    for (const auto& attribute : expected)
    {
        SCOPED_TRACE(attribute.index);
        ASSERT_NO_FATAL_FAILURE(expect_attribute(resources, attribute));
    }
}

TEST_F(BenchStartupGL, EmptySpanCreatesAnEmptyOwnedBufferAndZeroDrawCount)
{
    trial::Resources resources;
    trial::upload_instances(resources, {});
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    expect_buffer(resources, {});
}

TEST_F(BenchStartupGL, ResourceNamesAreDeletedDuringUnwindWithContextStillLive)
{
    GLuint vao{}, buffer{};
    struct AbortAfterUpload
    {};
    try
    {
        trial::Resources resources;
        trial::upload_instances(resources, buffer_fixture());
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
        vao = resources.vao;
        buffer = resources.buffer;
        ASSERT_TRUE(glIsVertexArray(vao));
        ASSERT_TRUE(glIsBuffer(buffer));
        throw AbortAfterUpload{};
    }
    catch (const AbortAfterUpload&)
    {}
    ASSERT_NE(glfwGetCurrentContext(), nullptr);
    EXPECT_FALSE(glIsVertexArray(vao));
    EXPECT_FALSE(glIsBuffer(buffer));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchStartupGL, PartialBufferAllocationRetainsVaoOwnershipForCleanup)
{
    GLuint vao{};
    {
        const FailBufferGeneration failure;
        trial::Resources resources;
        trial::upload_instances(resources, buffer_fixture());
        vao = resources.vao;
        ASSERT_TRUE(glIsVertexArray(vao));
        EXPECT_EQ(resources.buffer, 0);
        // Deliberately missing a buffer makes GL_BUFFER_DATA invalid. This
        // expected failure must be observed, never treated as provider absence.
        EXPECT_EQ(glGetError(), GL_INVALID_OPERATION);
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
    }
    EXPECT_FALSE(glIsVertexArray(vao));
    EXPECT_EQ(glGetError(), GL_NO_ERROR);
}

TEST_F(BenchStartupGL, OrdinaryInitializationMatchesIndependentSeamGeometry)
{
    TrialSettings settings;
    settings.width = 128;
    settings.height = 96;
    const std::array stars{
        TrialStar{{0, 0, 1}, 0, {255, 64, 128}, {0x80000001U, 7}},
        TrialStar{{0, 0, 1}, 1.5, {16, 255, 64}, {0xffffffffU, 19}},
        TrialStar{{.5, .25, 1}, 2, {128, 32, 255}, {3, 9}},
        TrialStar{{0, 0, -1}, -40, {255, 255, 255}, {5, 6}},
        TrialStar{{0, 0, 1}, 40, {255, 255, 255}, {7, 8}}};
    const std::array expected{
        Instance{{0, 0, 1}, 0, {255, 64, 128}, {0x80000001U, 7}},
        Instance{{0, 0, 1}, 1.5F, {16, 255, 64}, {0xffffffffU, 19}},
        Instance{{.5F, .25F, 1}, 2, {128, 32, 255}, {3, 9}},
        Instance{{0, 0, -1}, -30, {255, 255, 255}, {5, 6}},
        Instance{{0, 0, 1}, 31, {255, 255, 255}, {7, 8}}};
    trial::Resources resources;
    const auto initialized = trial::initialize(resources, stars, settings);
    ASSERT_TRUE(initialized) << initialized.error();
    ASSERT_NO_FATAL_FAILURE(expect_buffer(resources, expected));
    const auto resized = trial::resize(resources, 128, 96);
    ASSERT_TRUE(resized) << resized.error();
    trial::State state{settings, {}};
    state.clock.advance(.25);
    const auto ordinary = trial::render(resources, state);
    ASSERT_TRUE(ordinary) << ordinary.error();
    const auto before = read_image(resources);
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    ASSERT_NO_FATAL_FAILURE(expect_nonempty_image(before));
    ASSERT_NO_FATAL_FAILURE(replace_geometry(resources, expected));
    const auto shared = trial::render(resources, state);
    ASSERT_TRUE(shared) << shared.error();
    const auto after = read_image(resources);
    ASSERT_EQ(glGetError(), GL_NO_ERROR);
    EXPECT_EQ(after.hdr, before.hdr);
    EXPECT_EQ(after.display, before.display);
}
