#pragma once

#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench
{
    using ConsoleRow = std::vector<std::string>;

    void console_heading(std::ostringstream&, std::string_view);
    void console_table(std::ostringstream&, std::vector<ConsoleRow>,
                       std::size_t width);
    [[nodiscard]] std::string console_grouped_digits(std::string);
} // namespace msc::bench
