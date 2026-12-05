#pragma once

#include <cheryl/export.h>

#include "frame-pacer.h"
#include "simulation-scheduler.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace CE::Runtime {
    class GameRuntime;
    namespace Detail {
        struct RuntimeSettingsState;
    }

    class RuntimeSettings final {
        std::shared_ptr<Detail::RuntimeSettingsState> state_;
        friend class GameRuntime;
        CE_API RuntimeSettings(FramePacingOptions, Simulation::TimingOptions, std::function<void()> wake);
        CE_API void close() noexcept;

    public:
        struct Snapshot {
            FramePacingOptions frame_pacing;
            Simulation::TimingOptions timing;
            std::uint64_t frame_pacing_revision = 0;
            std::uint64_t timing_revision = 0;
            bool closed = false;
        };

        // Thread-safe requested policy, retained independently of GameRuntime.
        // Owners apply revisions between render passes and complete simulation
        // batches; timing replacement rebases the clock and discards prior debt.
        [[nodiscard]] CE_API Snapshot snapshot() const;
        CE_API void set_frame_pacing(FramePacingOptions) const;
        CE_API void set_timing(Simulation::TimingOptions) const;
    };
}
