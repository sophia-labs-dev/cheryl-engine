#pragma once

#ifdef CE_GENERATION_LOGGING
#include <cheryl/core/logging/logger.h>

namespace ProcGen::Progress {
    inline constexpr char category[] = "generation";

    template <typename... Args> void info(std::format_string<Args...> format, Args&&... args) noexcept {
        if constexpr (CE::Logging::Compile::enabled(CE::Logging::Compile::INFO_)) {
            if (auto* log = CE::Logging::Logger<category>::get_existing()) {
                try {
                    log->info(format, std::forward<Args>(args)...);
                } catch (...) {
                    CE::Diagnostics::report_failure("generation progress", std::current_exception());
                }
            }
        }
    }
    template <typename... Args> void warn(std::format_string<Args...> format, Args&&... args) noexcept {
        if constexpr (CE::Logging::Compile::enabled(CE::Logging::Compile::WARNING_)) {
            if (auto* log = CE::Logging::Logger<category>::get_existing()) {
                try {
                    log->warn(format, std::forward<Args>(args)...);
                } catch (...) {
                    CE::Diagnostics::report_failure("generation progress", std::current_exception());
                }
            }
        }
    }
}
#else
namespace ProcGen::Progress {
    template <typename... Args> void info(const char*, Args&&...) noexcept {}
    template <typename... Args> void warn(const char*, Args&&...) noexcept {}
}
#endif
