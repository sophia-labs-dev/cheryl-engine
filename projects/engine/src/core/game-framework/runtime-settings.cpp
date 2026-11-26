#include <core/game-framework/runtime-settings.h>

#include <internals/exceptions.h>

#include <limits>
#include <mutex>
#include <utility>

namespace CE::Runtime::Detail {
    struct RuntimeSettingsState {
        std::mutex mutex;
        RuntimeSettings::Snapshot current;
        const std::function<void()> wake;

        RuntimeSettingsState(FramePacingOptions frame_pacing, Simulation::TimingOptions timing, std::function<void()> notify)
        : current{frame_pacing, timing}, wake(std::move(notify)) {}
    };
}

namespace CE::Runtime {
    namespace {
        bool same_timing(const Simulation::TimingOptions& lhs, const Simulation::TimingOptions& rhs) noexcept {
            return lhs.mode == rhs.mode && lhs.variable_interval == rhs.variable_interval && lhs.fixed_step == rhs.fixed_step &&
                   lhs.max_fixed_updates == rhs.max_fixed_updates && lhs.recovery == rhs.recovery &&
                   lhs.fixed_updates_before_recovery == rhs.fixed_updates_before_recovery && lhs.recovery_cap == rhs.recovery_cap;
        }
    }

    RuntimeSettings::RuntimeSettings(FramePacingOptions frame_pacing, Simulation::TimingOptions timing, std::function<void()> wake) {
        static_cast<void>(FramePacer(frame_pacing));
        static_cast<void>(Simulation::Scheduler(timing));
        state_ = std::make_shared<Detail::RuntimeSettingsState>(frame_pacing, timing, std::move(wake));
    }

    RuntimeSettings::Snapshot RuntimeSettings::snapshot() const {
        std::lock_guard lock(state_->mutex);
        return state_->current;
    }

    void RuntimeSettings::set_frame_pacing(FramePacingOptions options) const {
        static_cast<void>(FramePacer(options));
        {
            std::lock_guard lock(state_->mutex);
            if (state_->current.closed)
                throw CE::Exceptions::failed_operation(CE_HERE, "Runtime settings are closed");
            if (state_->current.frame_pacing.enabled == options.enabled && state_->current.frame_pacing.target_fps == options.target_fps)
                return;
            if (state_->current.frame_pacing_revision == std::numeric_limits<std::uint64_t>::max())
                throw CE::Exceptions::failed_operation(CE_HERE, "Frame pacing settings revision exhausted");
            state_->current.frame_pacing = options;
            ++state_->current.frame_pacing_revision;
        }
        // Never hold the settings mutex while waking the scheduler: wait
        // predicates inspect settings while holding the scheduler mutex.
        state_->wake();
    }

    void RuntimeSettings::set_timing(Simulation::TimingOptions options) const {
        static_cast<void>(Simulation::Scheduler(options));
        {
            std::lock_guard lock(state_->mutex);
            if (state_->current.closed)
                throw CE::Exceptions::failed_operation(CE_HERE, "Runtime settings are closed");
            if (same_timing(state_->current.timing, options))
                return;
            if (state_->current.timing_revision == std::numeric_limits<std::uint64_t>::max())
                throw CE::Exceptions::failed_operation(CE_HERE, "Simulation timing settings revision exhausted");
            state_->current.timing = options;
            ++state_->current.timing_revision;
        }
        state_->wake();
    }

    void RuntimeSettings::close() noexcept {
        std::lock_guard lock(state_->mutex);
        state_->current.closed = true;
    }
}
