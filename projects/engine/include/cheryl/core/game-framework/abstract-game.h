#pragma once

#include <cheryl/export.h>

#include <core/rendering/render-frame.h>
#include "tick-context.h"
#include "presentation-context.h"

namespace CE::Game {
    /** Game simulation hooks driven by GameRuntime.
     * update() receives accumulated input and the selected simulation delta, with
     * input observation time available separately, regardless of whether
     * simulation runs on the platform thread or on a worker. The game is free to organize
     * its logic without a prescribed controller or state-machine architecture.
     * Drawing does not run on this interface. After advancing simulation,
     * the runtime may lend a free frame slot to prepare_render_frame() on the
     * simulation thread, then publish it.
     * Concurrent mode can skip preparation when all slots are occupied; later updates
     * still advance the authoritative simulation state.
     * init_platform() and deinit_platform() run on the platform/graphics thread, before
     * the worker starts and after it joins. init_simulation(), update(), prepare_render_frame()
     * and deinit_simulation() run on the simulation owner. In concurrent mode this is the
     * worker; sequential mode uses the caller for both owners. The game must not change
     * input bindings or upload GPU resources from the worker.
     * Hook failures stop the session; runtime cleanup preserves the first failure.
     * Optional presentation hooks run on the platform owner and can overlap the
     * simulation owner. They compose a separate overlay over the last complete
     * world frame and must exchange only synchronized snapshots/commands with simulation.
     */
    struct CE_API AbstractGame {
        virtual ~AbstractGame() = default;
        virtual void init_platform() {}
        virtual void init_simulation() {}
        virtual void deinit_simulation() {}
        virtual void quiesce() {}
        virtual void deinit_platform() {}
        virtual void update(const ::CE::Game::TickContext& tick) = 0;
        virtual void prepare_render_frame(::CE::Rendering::FrameWriter& frame) const = 0;
        virtual ::CE::Game::PresentationOptions presentation_options() const { return {}; }
        virtual bool update_presentation(const ::CE::Game::PresentationContext&) { return true; }
        virtual std::uint64_t prepare_presentation_frame(::CE::Rendering::FrameWriter&) const { return 0; }
        virtual void presentation_feedback(const ::CE::Game::PresentationFeedback&) {}
    };
}

/** @fn CE::Game::PresentationOptions CE::Game::AbstractGame::presentation_options() const
 * @brief Select optional platform-owned presentation before session initialization.
 * @return Disabled by default. Enabled intervals and capacities must be positive.
 * Runtime samples once; do not inspect uninitialized platform/simulation state here.
 */
/** @fn bool CE::Game::AbstractGame::update_presentation(const CE::Game::PresentationContext& context)
 * @brief Update UI on the platform owner at its independent cadence, outside simulation locks.
 * @return True forwards this input batch to bounded gameplay delivery; false cancels
 * pending gameplay and gates held controls until release. A cancellation/overflow is
 * reported through TickContext::input_reset_epoch on the next simulation update.
 * With Events capture, semantic re-arming conservatively waits for every captured
 * held physical button to release; mapper focus changes alone cannot re-arm input.
 * Without physical Events, quarantine falls back to semantic neutral levels.
 * In concurrent mode this may overlap simulation hooks: share only synchronized values.
 * Failures stop the session. Sequential mode supports these hooks but cannot progress
 * while its caller is executing a simulation hook.
 */
/** @fn std::uint64_t CE::Game::AbstractGame::prepare_presentation_frame(CE::Rendering::FrameWriter& frame) const
 * @brief Prepare a separate overlay on the platform owner, including before the first world frame.
 * @return Application scene revision carried through actual composition feedback; zero is valid.
 * Borrow writers only during this hook. No mutable simulation state may be read concurrently.
 */
/** @fn void CE::Game::AbstractGame::presentation_feedback(const CE::Game::PresentationFeedback& feedback)
 * @brief Observe a successfully rendered/presented composition on the platform owner.
 * @param feedback Borrowed operation timestamps and the overlay revision actually drawn.
 * This hook follows present return, never a superseded prepared frame. Failure stops the session.
 */

/**
 * @fn CE::Game::AbstractGame::~AbstractGame()
 * @brief Destroy the hook object after its runtime session and borrowed use have finished.
 * Destruction is not a replacement for runtime-controlled cleanup hooks.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::init_platform()
 * @brief Initialize platform state after renderer/input initialization, before simulation starts.
 * Register bindings and upload graphics resources here. The default is a no-op. deinit_platform()
 * runs even if this hook throws and must tolerate partial initialization. Use the constructor
 * for setup without runtime/thread dependencies; there is no generic runtime init() hook.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::init_simulation()
 * @brief Initialize simulation state on its owner after services and the initial view are available.
 * Runs once after init_platform(), before Ready, simulation timing and the first update. Attach
 * simulation services and view watchers here so they participate from the first step. The default
 * is a no-op. A stop request before entry skips this hook. Failure prevents Ready/updates and
 * still calls deinit_simulation() on this owner for partial cleanup.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::deinit_simulation()
 * @brief Release state requiring the simulation owner after its dispatcher closes and before it exits.
 * Paired with attempted init_simulation(), including partial failure. The default is a no-op.
 * Producers and accepted CPU work can still be active: retain their dependencies until quiesce()
 * and deinit_platform(). No further simulation dispatch runs. Platform dispatch remains serviced
 * in concurrent mode; never block sequential execution on work requiring its own platform thread.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::quiesce()
 * @brief Stop external producers after simulation stops on the platform owner.
 * Invalidate borrowed event registrations while retaining their dependencies through deinit_platform(). Accepted CPU work has not yet settled: do not wait for jobs/callbacks requiring platform dispatch. The default is a no-op.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::deinit_platform()
 * @brief Release game resources and bindings on the platform/graphics owner.
 * Runtime calls this after accepted CPU work settles and frame handles are recycled, including
 * after partial init_platform() failure; backend adapters are still alive. The default is a no-op.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::update(const CE::Game::TickContext& tick)
 * @brief Advance authoritative state on the selected simulation owner.
 * @param tick Borrowed context/input valid only during this invocation; simulation and observation deltas have different meanings.
 * Do not mutate platform-owned bindings or perform graphics uploads from the concurrent simulation worker. Exceptions stop the session and preserve the first failure through cleanup.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */

/**
 * @fn void CE::Game::AbstractGame::prepare_render_frame(CE::Rendering::FrameWriter& frame) const
 * @brief Copy render values/resources into a free frame after updates on the simulation owner.
 * @param frame Borrowed writer valid for this call; retain neither it nor derived pass writers.
 * No backend graphics calls belong here. Concurrent execution can skip preparation when no slot is free; simulation still advances.
 * @see [Detailed guide](cheryl-guide:runtime/runtime-frame-boundary)
 */
