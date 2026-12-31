#include <signal.h>
#include <stdlib.h>
#include "bench/owned.hh"
#include "bench/owned_process_private.hh"


#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace
{
    int test_worker(std::string_view mode)
    {
        if (mode == "test:crash")
            std::raise(SIGKILL);
        if (mode == "test:nonzero")
        {
            std::cerr << "intentional worker diagnostic\n";
            return 23;
        }
        if (mode == "test:memory")
        {
            msc::bench::OwnedMemory memory{true};
            memory.checkpoint("ready");
            std::cout << memory.finish().dump() << '\n';
            return 0;
        }
        if (mode == "test:burst" || mode == "test:oversize")
        {
            const int blocks = mode == "test:burst" ? 64 : 1024;
            const std::string block(4096, 'x');
            for (int i = 0; i < blocks; ++i)
            {
                std::cout << block;
                std::cerr << block;
            }
            return 0;
        }
        return 2;
    }
} // namespace

int main()
{
    const auto* raw =
        std::getenv(msc::bench::owned_detail::worker_variable.data());
    const std::string request = raw ? raw : "";
    if (request.starts_with("test:"))
    {
        unsetenv(msc::bench::owned_detail::worker_variable.data());
        return test_worker(request);
    }
    const auto result = msc::bench::maybe_owned_worker();
    if (std::getenv(msc::bench::owned_detail::worker_variable.data()) !=
        nullptr)
        return 99;
    return result.value_or(98);
}
