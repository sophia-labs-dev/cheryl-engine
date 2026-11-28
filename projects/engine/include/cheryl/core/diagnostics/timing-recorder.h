#pragma once

#include <cheryl/export.h>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace CE::Diagnostics {
    // Optional bounded wall-clock capture. Recording is synchronized, performs
    // no file I/O, and never propagates a failure into its instrumented operation.
    // Category IDs index the supplied owned names. A complete final capture
    // requires producers to quiesce before flush/destruction; an earlier flush
    // writes a consistent partial snapshot. Quantiles become approximate after
    // the bounded reservoir fills; counts/means/maxima remain all-time values.
    // Category/dimension labels require valid UTF-8. Phases are bounded to 128
    // bytes at scalar boundaries; malformed sampled phases count as invalid,
    // and malformed Scope phases disable that scope. Invalid categories and
    // reversed time ranges count as invalid samples without producing rows.
    // The caller grants this recorder exclusive ownership of its destination
    // and adjacent .tmp path until destruction; separate recorders use distinct paths.
    class CE_TYPE_API TimingRecorder final {
        struct State;
        std::unique_ptr<State> state_;

    public:
        using Clock = std::chrono::steady_clock;
        CE_API TimingRecorder(std::filesystem::path destination, std::vector<std::string> categories,
                              std::string dimension = "category");
        CE_API ~TimingRecorder();
        TimingRecorder(const TimingRecorder&) = delete;
        TimingRecorder& operator=(const TimingRecorder&) = delete;
        CE_API void sample(std::uint32_t category, std::string_view phase, Clock::time_point start,
                           Clock::time_point finish, std::uint64_t id = 0) noexcept;
        CE_API void flush() noexcept;

        class CE_TYPE_API Scope final {
            std::shared_ptr<TimingRecorder> profile_;
            std::uint32_t level_;
            std::string phase_;
            Clock::time_point start_{};
            std::uint64_t id_;

        public:
            CE_API Scope(std::shared_ptr<TimingRecorder>, std::uint32_t category,
                         std::string_view phase, std::uint64_t id = 0) noexcept;
            CE_API ~Scope();
            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;
            Scope(Scope&&) = delete;
            Scope& operator=(Scope&&) = delete;
        };
    };
}
