#pragma once

#include <string_view>

namespace CE::IO::Detail {
    // True means the active capture forwarded the formatted logger output to
    // its inherited destination, bypassing its raw descriptor observation.
    bool write_logger_output(bool error, std::string_view text) noexcept;
    bool flush_logger_output() noexcept;
}
