#pragma once

#include <core/controls/tick-input.h>
#include <core/engine/view-state.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stop_token>

namespace CE::Game {
    /** Opt-in platform presentation cadence and bounded gameplay input transport.
     * Existing games retain their selected polling/backpressure policy when disabled.
     * Enabled presentation keeps native polling independent of simulation consumption;
     * overflow explicitly cancels queued gameplay instead of retaining unlimited input.
     */
    struct PresentationOptions {
        bool enabled = false; ///< Select independent input/presentation hooks for this session.
        std::chrono::steady_clock::duration interval = std::chrono::nanoseconds{16666667}; ///< Positive UI update interval.
        std::size_t gameplay_capacity = 128; ///< Positive maximum gameplay polls retained between simulation consumptions.
        std::size_t record_capacity = 4096;  ///< Positive maximum gameplay records retained between consumptions.
        bool quarantine_absolute_axes =
            false; ///< Require nonzero semantic absolute axes to return to zero after cancellation; opt in only for centered controls, not cursor coordinates. Raw axis records remain application-owned.
    };

    /** Platform-owned UI update, independent of simulation time. Borrowed input is
     * valid only during the hook; ordered complete polls are consumed exactly once.
     * Return false from update_presentation() to cancel/gate this batch's gameplay.
     */
    struct PresentationContext {
        const ::CE::Input::Tick& input;                  ///< Ordered platform input accumulated since the previous presentation update.
        ::CE::Runtime::WindowState window;               ///< Coherent current logical/pixel extent and focus selection.
        double elapsed_seconds = 0;                      ///< Monotonic UI elapsed time, independent of simulation policy.
        std::stop_source runtime_stop{std::nostopstate}; ///< Shared stop request endpoint.

        void request_stop() const {
            auto source = runtime_stop;
            static_cast<void>(source.request_stop());
        }
    };

    /** One completed composition on the platform owner. Times bracket CPU/backend
     * operations; present return does not establish GPU completion or display scanout.
     * revision is the application's value returned while preparing the overlay.
     */
    struct PresentationFeedback {
        using Clock = std::chrono::steady_clock;
        std::uint64_t revision = 0;                ///< Application overlay revision actually played in this composition.
        Clock::time_point prepared_at{};           ///< Matching overlay preparation completed.
        Clock::time_point render_started{};        ///< Before clear/world playback.
        Clock::time_point world_render_finished{}; ///< After optional retained world playback.
        Clock::time_point ui_render_finished{};    ///< After overlay playback, before present.
        Clock::time_point presented_at{};          ///< Native presentation call returned successfully.
        bool world_present = false;                ///< A retained world frame was included.
    };
}
