#include <nlohmann/json_fwd.hpp>
#include <stdlib.h>
#include "bench/owned.hh"
#include "bench/owned_memory_private.hh"
#include "bench/owned_process_private.hh"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace
{
    using msc::bench::OwnedRequest;
    using msc::bench::OwnedRole;
    using msc::bench::owned_detail::decode_request;
    using msc::bench::owned_detail::encode_request;
    using msc::bench::owned_detail::execute_worker;
    using msc::bench::owned_detail::parse_protocol;

    OwnedRequest request()
    {
        return {OwnedRole::fixture, 3, "/tmp/msc-owned-protocol-fixture.bin"};
    }

    nlohmann::json fixture_response()
    {
        return parse_protocol(R"({"protocol_version":1,"role":"fixture",
            "count":3,"status":"ok","fixture":{"version":1,"seed":"123",
            "crc32":42,"bytes":236,"records":3}})",
                              4096);
    }

    std::string children()
    {
        std::ifstream input{"/proc/self/task/" + std::to_string(getpid()) +
                            "/children"};
        return {std::istreambuf_iterator<char>{input}, {}};
    }

    void expect_reaped(int pid)
    {
        int status{};
        errno = 0;
        EXPECT_EQ(waitpid(pid, &status, WNOHANG), -1);
        EXPECT_EQ(errno, ECHILD);
    }

    class RoleEnvironment
    {
    public:
        explicit RoleEnvironment(const char* value)
        {
            const auto* previous = std::getenv("MSC_OWNED_WORKER_REQUEST_JSON");
            if (previous)
                previous_ = previous;
            if (value)
                setenv("MSC_OWNED_WORKER_REQUEST_JSON", value, 1);
            else
                unsetenv("MSC_OWNED_WORKER_REQUEST_JSON");
        }
        ~RoleEnvironment()
        {
            if (previous_)
                setenv("MSC_OWNED_WORKER_REQUEST_JSON", previous_->c_str(), 1);
            else
                unsetenv("MSC_OWNED_WORKER_REQUEST_JSON");
        }
        RoleEnvironment(const RoleEnvironment&) = delete;
        RoleEnvironment& operator=(const RoleEnvironment&) = delete;

    private:
        std::optional<std::string> previous_;
    };
} // namespace

TEST(OwnedProcessProtocol, RoundTripsEveryInternalRole)
{
    for (const auto role :
         {OwnedRole::fixture, OwnedRole::timing, OwnedRole::memory})
    {
        auto value = request();
        value.role = role;
        if (role != OwnedRole::fixture)
        {
            value.fixture_crc32 = 123;
            value.fixture_bytes = 236;
        }
        const auto decoded = decode_request(encode_request(value));
        EXPECT_EQ(decoded.role, role);
        EXPECT_EQ(decoded.count, value.count);
        EXPECT_EQ(decoded.fixture_path, value.fixture_path);
        EXPECT_EQ(decoded.fixture_crc32, value.fixture_crc32);
        EXPECT_EQ(decoded.fixture_bytes, value.fixture_bytes);
    }
}

TEST(OwnedProcessProtocol, RejectsInvalidFieldTypesOverflowAndUnknownFields)
{
    const auto valid = parse_protocol(encode_request(request()), 16384);
    for (const auto key : {"protocol_version", "role", "count", "fixture_path",
                           "fixture_crc32", "fixture_bytes"})
    {
        auto invalid = valid;
        invalid[key] = nullptr;
        EXPECT_THROW((void)decode_request(invalid.dump()), std::exception)
            << key;
    }
    auto invalid = valid;
    invalid["fixture_crc32"] = std::uint64_t{4294967296};
    EXPECT_THROW((void)decode_request(invalid.dump()), std::exception);
    invalid = valid;
    invalid["unknown"] = true;
    EXPECT_THROW((void)decode_request(invalid.dump()), std::exception);
    invalid = valid;
    invalid["count"] = -1;
    EXPECT_THROW((void)decode_request(invalid.dump()), std::exception);
}

TEST(OwnedProcessProtocol, RejectsRolesPathsMissingChecksumsAndZeroCounts)
{
    auto invalid = request();
    invalid.count = 0;
    EXPECT_THROW((void)encode_request(invalid), std::exception);
    invalid = request();
    invalid.fixture_path = "relative.bin";
    EXPECT_THROW((void)encode_request(invalid), std::exception);
    invalid.fixture_path = "/tmp/../tmp/fixture.bin";
    EXPECT_THROW((void)encode_request(invalid), std::exception);
    invalid.fixture_path = std::string{"/tmp/fi\0xture.bin", 17};
    EXPECT_THROW((void)encode_request(invalid), std::exception);
    invalid = request();
    invalid.role = OwnedRole::memory;
    EXPECT_THROW((void)encode_request(invalid), std::exception);
    auto json = parse_protocol(encode_request(request()), 16384);
    json["role"] = "public";
    EXPECT_THROW((void)decode_request(json.dump()), std::exception);
}

TEST(OwnedProcessProtocol, RejectsDuplicateTruncatedDeepAndOversizedJson)
{
    EXPECT_THROW((void)parse_protocol("{\"x\":1,\"x\":2}", 100),
                 std::exception);
    EXPECT_THROW((void)parse_protocol("{\"x\":1", 100), std::exception);
    EXPECT_THROW((void)parse_protocol("{} {}", 100), std::exception);
    EXPECT_THROW((void)parse_protocol("[]", 100), std::exception);
    EXPECT_THROW((void)parse_protocol(std::string(101, ' '), 100),
                 std::exception);
    const auto deep =
        "{\"x\":" + std::string(40, '[') + "0" + std::string(40, ']') + "}";
    EXPECT_THROW((void)parse_protocol(deep, 1000), std::exception);
}

TEST(OwnedProcessProtocol, ValidatesFixtureReplyIdentityCountAndChecksum)
{
    const auto valid = fixture_response();
    EXPECT_NO_THROW(
        msc::bench::owned_detail::validate_response(valid, request()));
    for (const auto key : {"protocol_version", "role", "count", "status"})
    {
        auto invalid = valid;
        invalid[key] = nullptr;
        EXPECT_THROW(
            msc::bench::owned_detail::validate_response(invalid, request()),
            std::exception);
    }
    auto invalid = valid;
    invalid["fixture"]["crc32"] = std::uint64_t{4294967296};
    EXPECT_THROW(
        msc::bench::owned_detail::validate_response(invalid, request()),
        std::exception);
    invalid = valid;
    invalid["fixture"]["records"] = 4U;
    EXPECT_THROW(
        msc::bench::owned_detail::validate_response(invalid, request()),
        std::exception);
}

TEST(OwnedProcessProtocol, ReplacesInheritedRoleRatherThanDuplicatingIt)
{
    const RoleEnvironment guard{"old-role"};
    const auto values =
        msc::bench::owned_detail::worker_environment("new-role");
    const auto count = std::ranges::count_if(
        values, [](const auto& value)
        { return value.starts_with("MSC_OWNED_WORKER_REQUEST_JSON="); });
    EXPECT_EQ(count, 1);
    EXPECT_EQ(values.back(), "MSC_OWNED_WORKER_REQUEST_JSON=new-role");
    EXPECT_STREQ(std::getenv("MSC_OWNED_WORKER_REQUEST_JSON"), "old-role");
}

TEST(OwnedProcessProtocol, ReplayRejectsFixtureChecksumAndByteMismatches)
{
    auto response = fixture_response();
    response["role"] = "timing";
    const OwnedRequest wrong_crc{OwnedRole::timing, 3, request().fixture_path,
                                 43, 236};
    EXPECT_THROW(
        msc::bench::owned_detail::validate_response(response, wrong_crc),
        std::invalid_argument);
    const OwnedRequest wrong_bytes{OwnedRole::timing, 3, request().fixture_path,
                                   42, 237};
    EXPECT_THROW(
        msc::bench::owned_detail::validate_response(response, wrong_bytes),
        std::invalid_argument);
}

TEST(OwnedProcessWorker, AbsentRoleLeavesNormalMainUntouched)
{
    const RoleEnvironment guard{nullptr};
    EXPECT_FALSE(msc::bench::maybe_owned_worker());
}

TEST(OwnedProcessWorker, FailedExecHasNoChildToLeak)
{
    const auto before = children();
    EXPECT_THROW(
        (void)execute_worker("/msc-no-such-worker", "test:memory", false),
        std::runtime_error);
    EXPECT_EQ(children(), before);
}

TEST(OwnedProcessWorker, DrainsBothLargeStreamsAndCapsDiagnostics)
{
    const auto result =
        execute_worker(MSC_OWNED_TEST_WORKER, "test:burst", false);
    ASSERT_TRUE(WIFEXITED(result.status));
    EXPECT_EQ(WEXITSTATUS(result.status), 0);
    EXPECT_EQ(result.output.size(), 64U * 4096U);
    EXPECT_EQ(result.diagnostics.size(),
              msc::bench::owned_detail::diagnostics_limit);
    EXPECT_TRUE(result.diagnostics_truncated);
    EXPECT_TRUE(result.sampler.samples.empty());
    expect_reaped(result.pid);
}

TEST(OwnedProcessWorker, CapturesNonzeroExitAndCrashThenReaps)
{
    const auto failed =
        execute_worker(MSC_OWNED_TEST_WORKER, "test:nonzero", false);
    ASSERT_TRUE(WIFEXITED(failed.status));
    EXPECT_EQ(WEXITSTATUS(failed.status), 23);
    EXPECT_NE(failed.diagnostics.find("intentional worker diagnostic"),
              std::string::npos);
    expect_reaped(failed.pid);
    const auto crashed =
        execute_worker(MSC_OWNED_TEST_WORKER, "test:crash", false);
    EXPECT_TRUE(WIFSIGNALED(crashed.status));
    expect_reaped(crashed.pid);
}

TEST(OwnedProcessWorker, OversizedOutputExceptionKillsAndReapsWorker)
{
    const auto before = children();
    EXPECT_THROW(
        (void)execute_worker(MSC_OWNED_TEST_WORKER, "test:oversize", false),
        std::runtime_error);
    EXPECT_EQ(children(), before);
}

TEST(OwnedProcessWorker, MalformedInternalRequestIsScrubbedBeforeReturn)
{
    const auto failed =
        execute_worker(MSC_OWNED_TEST_WORKER, "not-json", false);
    ASSERT_TRUE(WIFEXITED(failed.status));
    EXPECT_EQ(WEXITSTATUS(failed.status), 1);
    EXPECT_NE(failed.diagnostics.find("owned worker:"), std::string::npos);
    expect_reaped(failed.pid);
}

TEST(OwnedProcessWorker, FreshScopedPeakDoesNotInheritLargeParentHistory)
{
    // Touch a resident parent allocation, then exec a child with no such input.
    std::vector<unsigned char> history(128U * 1024U * 1024U, 17);
    const auto parent =
        msc::bench::owned_detail::read_resident("/proc/self/status", "VmHWM");
    ASSERT_TRUE(parent.bytes);
    const auto result =
        execute_worker(MSC_OWNED_TEST_WORKER, "test:memory", true);
    ASSERT_TRUE(WIFEXITED(result.status));
    ASSERT_EQ(WEXITSTATUS(result.status), 0) << result.diagnostics;
    const auto memory = parse_protocol(result.output, 1048576);
    const auto& peak = memory.at("scoped_peak");
    if (!peak.at("available").get<bool>())
        GTEST_SKIP() << peak.at("reason");
    ASSERT_TRUE(memory.at("baseline").at("available").get<bool>());
    const auto bytes = peak.at("bytes").get<std::uint64_t>();
    EXPECT_LT(bytes, *parent.bytes);
    EXPECT_LT(bytes,
              memory.at("baseline").at("bytes").get<std::uint64_t>() +
                  32U * 1024U * 1024U);
    EXPECT_EQ(history.back(), 17);
    expect_reaped(result.pid);
}
