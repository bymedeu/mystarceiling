#include "bench/options.hh"
#include "bench/report.hh"

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <stdlib.h>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace msc::bench
{
    namespace
    {
        class TemporaryOutput
        {
        public:
            explicit TemporaryOutput(const std::filesystem::path& destination)
            {
                auto name = destination.string() + ".tmp.XXXXXX";
                std::vector<char> buffer(name.begin(), name.end());
                buffer.push_back('\0');
                descriptor_ = mkstemp(buffer.data());
                if (descriptor_ < 0)
                    throw std::system_error(
                        errno, std::generic_category(),
                        "Cannot create benchmark output temporary file");
                path_ = std::string{buffer.data()};
            }
            ~TemporaryOutput()
            {
                if (descriptor_ >= 0)
                    close(descriptor_);
                std::error_code ignored;
                std::filesystem::remove(path_, ignored);
            }
            TemporaryOutput(const TemporaryOutput&) = delete;
            TemporaryOutput& operator=(const TemporaryOutput&) = delete;
            void write(const std::string& content)
            {
                std::size_t offset{};
                while (offset < content.size())
                {
                    const auto count =
                        ::write(descriptor_, content.data() + offset,
                                content.size() - offset);
                    if (count < 0 && errno == EINTR)
                        continue;
                    if (count <= 0)
                        throw std::system_error(
                            errno, std::generic_category(),
                            "Cannot write benchmark output");
                    offset += static_cast<std::size_t>(count);
                }
                const auto result = close(descriptor_);
                descriptor_ = -1;
                if (result != 0)
                    throw std::system_error(errno, std::generic_category(),
                                            "Cannot close benchmark output");
            }
            void replace(const std::filesystem::path& destination)
            {
                std::filesystem::rename(path_, destination);
            }

        private:
            int descriptor_{-1};
            std::filesystem::path path_;
        };
    } // namespace

    void prepare_output(const Output& output, const std::string& executable)
    {
        validate_output_path(output, executable);
        if (output.disabled || !output.formats.json ||
            output.destination == "stdout")
            return;
        const auto parent =
            std::filesystem::path{output.destination}.parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent);
        validate_output_path(output, executable);
    }

    void publish(const Output& output, const std::string& json,
                 const std::string& console, const std::string& executable)
    {
        if (output.formats.json && output.destination != "stdout")
        {
            validate_output_path(output, executable);
            const std::filesystem::path target{output.destination};
            if (!target.parent_path().empty())
                std::filesystem::create_directories(target.parent_path());
            validate_output_path(output, executable);
            TemporaryOutput temporary{target};
            temporary.write(json);
            validate_output_path(output, executable);
            temporary.replace(output.destination);
        }
        if (output.formats.console)
            std::cout << console;
        else if (output.destination == "stdout")
            std::cout << json;
        if (!std::cout)
            throw std::runtime_error("Cannot write benchmark stdout");
    }
} // namespace msc::bench
