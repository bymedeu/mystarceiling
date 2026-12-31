#include "bench/startup.hh"

#include "appearance_trial_instances.hh"

#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace msc::bench
{
    namespace
    {
        std::size_t multiply(std::size_t a, std::size_t b)
        {
            if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
                throw std::runtime_error("Startup allocation size overflow");
            return a * b;
        }

        std::size_t add(std::size_t a, std::size_t b)
        {
            if (a > std::numeric_limits<std::size_t>::max() - b)
                throw std::runtime_error("Startup allocation size overflow");
            return a + b;
        }
    } // namespace

    std::size_t planned_startup_bytes(std::size_t count)
    {
        using render::trial::Instance;
        if (count == 0 ||
            count >
                static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
            count > std::vector<render::TrialStar>{}.max_size() ||
            count > std::vector<Instance>{}.max_size())
            throw std::runtime_error("Startup count exceeds API/vector limit");
        const auto packed = multiply(count, sizeof(Instance));
        if (packed >
            static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
            throw std::runtime_error("Startup buffer exceeds GLsizeiptr");
        const auto fixture = multiply(count, sizeof(render::TrialStar));
        const auto scratch =
            multiply(startup_validation_records, sizeof(Instance));
        return add(add(fixture, multiply(2, packed)), scratch);
    }
} // namespace msc::bench
