#include <asm-generic/ioctls.h>
#include <cstddef>
#include <iostream>
#include <mystarceiling/render/appearance_trial.hh>
#include <stdexcept>
#include <sys/ioctl.h>
#include <unistd.h>
#include <utility>

#include "launch.hh"
#include "view_output.hh"
#include "view_scene.hh"

namespace
{
    std::size_t stdout_width()
    {
        winsize size{};
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0)
            return size.ws_col;
        return 80;
    }

    void show_scene(msc::cli::ViewScene scene)
    {
        msc::cli::ViewOutput output{
            std::cout, isatty(STDOUT_FILENO) == 1 ? stdout_width : nullptr};
        const auto result = msc::render::show_appearance_trial(
            std::move(scene.stars), scene.settings, scene.playback,
            [&output](auto status, const auto& control, auto now)
            { output.report(status, control, now); });
        output.finish();
        if (!result)
            throw std::runtime_error("Rendering failed: " + result.error());
    }
} // namespace

int main(int argc, char** argv)
{
    return msc::cli::run_cli(argc, argv, std::cout, std::cerr, show_scene);
}
