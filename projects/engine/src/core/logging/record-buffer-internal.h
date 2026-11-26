#pragma once

#include <cheryl/core/logging/types.h>
#include <string_view>

namespace CE::Logging::Detail {
    [[nodiscard]] bool record_buffer_active() noexcept;
    void capture_record(Level level, std::string_view logger, std::string_view message) noexcept;
}
