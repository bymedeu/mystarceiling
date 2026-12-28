#include <signal.h>
#include <stdlib.h>
#include <sys/poll.h>
#include "bench/owned_memory_private.hh"
#include "bench/owned_process_private.hh"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <spawn.h>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace msc::bench::owned_detail
{
    namespace
    {
        void system_check(int code, const char* operation)
        {
            if (code != 0)
                throw std::runtime_error(std::string(operation) + ": " +
                                         std::strerror(code));
        }

        class Pipe
        {
        public:
            Pipe()
            {
                if (pipe2(fds_.data(), O_CLOEXEC) != 0)
                    system_check(errno, "owned pipe");
                try
                {
                    configure();
                }
                catch (...)
                {
                    close(fds_[0]);
                    close(fds_[1]);
                    throw;
                }
            }
            ~Pipe()
            {
                if (fds_[0] >= 0)
                    close(fds_[0]);
                if (fds_[1] >= 0)
                    close(fds_[1]);
            }
            Pipe(const Pipe&) = delete;
            Pipe& operator=(const Pipe&) = delete;
            [[nodiscard]] int read_fd() const
            {
                return fds_[0];
            }
            [[nodiscard]] int write_fd() const
            {
                return fds_[1];
            }
            void close_writer()
            {
                close(fds_[1]);
                fds_[1] = -1;
            }

        private:
            std::array<int, 2> fds_{-1, -1};
            void configure()
            {
                for (auto& fd : fds_)
                {
                    if (fd >= 3)
                        continue;
                    const auto replacement = fcntl(fd, F_DUPFD_CLOEXEC, 3);
                    if (replacement == -1)
                        system_check(errno, "owned pipe descriptor relocation");
                    close(fd);
                    fd = replacement;
                }
                const auto flags = fcntl(fds_[0], F_GETFL);
                if (flags == -1 ||
                    fcntl(fds_[0], F_SETFL, flags | O_NONBLOCK) == -1)
                    system_check(errno, "owned nonblocking pipe");
            }
        };

        class SpawnActions
        {
        public:
            SpawnActions(const Pipe& output, const Pipe& errors)
            {
                system_check(posix_spawn_file_actions_init(&actions_),
                             "owned spawn actions");
                try
                {
                    configure(output, errors);
                }
                catch (...)
                {
                    posix_spawn_file_actions_destroy(&actions_);
                    throw;
                }
            }
            ~SpawnActions()
            {
                posix_spawn_file_actions_destroy(&actions_);
            }
            SpawnActions(const SpawnActions&) = delete;
            SpawnActions& operator=(const SpawnActions&) = delete;
            [[nodiscard]] const posix_spawn_file_actions_t* get() const
            {
                return &actions_;
            }

        private:
            posix_spawn_file_actions_t actions_{};
            void configure(const Pipe& output, const Pipe& errors)
            {
                system_check(
                    posix_spawn_file_actions_addopen(&actions_, STDIN_FILENO,
                                                     "/dev/null", O_RDONLY, 0),
                    "owned stdin");
                system_check(posix_spawn_file_actions_adddup2(
                                 &actions_, output.write_fd(), STDOUT_FILENO),
                             "owned stdout");
                system_check(posix_spawn_file_actions_adddup2(
                                 &actions_, errors.write_fd(), STDERR_FILENO),
                             "owned stderr");
                for (const int fd : {output.read_fd(), output.write_fd(),
                                     errors.read_fd(), errors.write_fd()})
                    system_check(
                        posix_spawn_file_actions_addclose(&actions_, fd),
                        "owned child close");
            }
        };

        class Child
        {
        public:
            Child(const std::filesystem::path& executable,
                  const std::string& request, const SpawnActions& actions)
            {
                auto environment = worker_environment(request);
                std::vector<char*> pointers;
                pointers.reserve(environment.size() + 1);
                std::ranges::transform(
                    environment, std::back_inserter(pointers),
                    [](std::string& value) -> char* { return value.data(); });
                pointers.push_back(nullptr);
                auto name = executable.string();
                std::array<char*, 2> arguments{name.data(), nullptr};
                system_check(posix_spawn(&pid_, name.c_str(), actions.get(),
                                         nullptr, arguments.data(),
                                         pointers.data()),
                             "owned posix_spawn");
            }
            ~Child()
            {
                if (pid_ <= 0)
                    return;
                kill(pid_, SIGKILL);
                while (waitpid(pid_, nullptr, 0) == -1 && errno == EINTR)
                {
                }
            }
            Child(const Child&) = delete;
            Child& operator=(const Child&) = delete;
            [[nodiscard]] int pid() const
            {
                return pid_;
            }
            [[nodiscard]] int status() const
            {
                return status_;
            }
            bool complete()
            {
                if (pid_ <= 0)
                    return true;
                const auto result = waitpid(pid_, &status_, WNOHANG);
                if (result == 0 || (result == -1 && errno == EINTR))
                    return false;
                if (result == -1)
                    system_check(errno, "owned waitpid");
                pid_ = -1;
                return true;
            }

        private:
            pid_t pid_{-1};
            int status_{};
        };

        bool append_chunk(std::string& target, const char* data,
                          std::size_t count, std::size_t limit)
        {
            const auto remaining = limit - target.size();
            target.append(data, std::min(count, remaining));
            return count > remaining;
        }

        bool drain(int fd, std::string& target, bool diagnostics,
                   bool& truncated)
        {
            std::array<char, 4096> buffer{};
            for (int attempt = 0; attempt < 16; ++attempt)
            {
                const auto count = read(fd, buffer.data(), buffer.size());
                if (count == 0)
                    return false;
                if (count < 0)
                {
                    if (errno == EINTR)
                        continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        return true;
                    system_check(errno, "owned pipe read");
                }
                const auto limit =
                    diagnostics ? diagnostics_limit : response_limit;
                truncated |=
                    append_chunk(target, buffer.data(),
                                 static_cast<std::size_t>(count), limit);
                if (truncated && !diagnostics)
                    throw std::runtime_error(
                        "owned worker stdout exceeds limit");
            }
            return true;
        }

        void poll_output(std::array<pollfd, 2>& fds, bool memory,
                         ChildOutput& result)
        {
            if (poll(fds.data(), fds.size(), memory ? 10 : 100) < 0 &&
                errno != EINTR)
                system_check(errno, "owned poll");
            bool output_truncated = false;
            if (fds[0].revents != 0 &&
                !drain(fds[0].fd, result.output, false, output_truncated))
                fds[0].fd = -1;
            if (fds[1].revents != 0 &&
                !drain(fds[1].fd, result.diagnostics, true,
                       result.diagnostics_truncated))
                fds[1].fd = -1;
        }

        void collect(Child& child, const Pipe& output, const Pipe& errors,
                     bool memory, ChildOutput& result)
        {
            const auto deadline = monotonic_ns() + 900000000000ULL;
            std::array<pollfd, 2> fds{
                {{output.read_fd(), POLLIN, 0}, {errors.read_fd(), POLLIN, 0}}};
            bool complete = false;
            while (!complete || fds[0].fd >= 0 || fds[1].fd >= 0)
            {
                if (monotonic_ns() >= deadline)
                    throw std::runtime_error(
                        "owned worker exceeded 15 minute guard");
                poll_output(fds, memory, result);
                if (memory && !complete)
                    result.sampler.observe(child.pid());
                complete = child.complete();
            }
            result.status = child.status();
        }
    } // namespace

    ChildOutput execute_worker(const std::filesystem::path& executable,
                               const std::string& request, bool memory)
    {
        Pipe output;
        Pipe errors;
        const SpawnActions actions{output, errors};
        Child child{executable, request, actions};
        // Only the worker keeps write ends; EOF remains observable after exit.
        output.close_writer();
        errors.close_writer();
        ChildOutput result;
        result.pid = child.pid();
        if (memory)
            result.sampler.samples.reserve(sample_limit);
        try
        {
            collect(child, output, errors, memory, result);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(
                std::string(error.what()) +
                "; captured worker diagnostics: " + result.diagnostics);
        }
        return result;
    }
} // namespace msc::bench::owned_detail
