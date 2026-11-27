#include <core/game-framework/game-runtime.h>
#include "game-runtime-internal.h"
#include "shutdown-internal.h"

#include <core/controls/input-accumulator.h>
#include <core/controls/input-interface.h>
#include "../controls/gameplay-mailbox-internal.h"
#include <core/display/window-interface.h>
#include <core/engine/engine-context.h>
#include "../engine/view-state-internal.h"
#include "../engine/runtime-services-internal.h"
#include <core/game-framework/abstract-game.h>
#include <core/rendering/presentation-surface.h>
#include <core/rendering/renderer.h>
#include <internals/exceptions.h>
#include <internals/failure-reporting.h>
#include <internals/compile-time-logging.hpp>

#include <array>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace CE::Runtime {
    namespace {
        class PresentationState final {
            using Clock = ::CE::Input::ObservationClock;
            ::CE::Game::PresentationOptions options_;
            ::CE::Input::Accumulator input_;
            std::vector<std::shared_ptr<const ::CE::Input::PollSnapshot>> polls_;
            std::size_t records_ = 0;
            Clock::time_point next_update_;
            Clock::time_point previous_update_;
            Clock::time_point next_poll_ = Clock::time_point::min();
            ::CE::Input::ObservationClock::duration polling_spacing_;

        public:
            struct Update {
                std::vector<std::shared_ptr<const ::CE::Input::PollSnapshot>> polls;
                bool admitted = true;
            };
            ::CE::Rendering::Frame frame;
            ::CE::Game::PresentationFeedback feedback;
            bool prepared = false;

            PresentationState(
                ::CE::Game::PresentationOptions options,
                std::shared_ptr<const ::CE::Input::Actions::Snapshot> baseline,
                Clock::time_point now,
                Clock::duration polling_spacing
            )
            : options_(options),
              input_(std::move(baseline), now),
              next_update_(now),
              previous_update_(now),
              polling_spacing_(polling_spacing) {}

            [[nodiscard]] bool poll_due(Clock::time_point now) const { return now >= next_poll_; }
            [[nodiscard]] Clock::time_point next_poll() const { return next_poll_; }
            [[nodiscard]] Clock::time_point next_update() const { return next_update_; }
            void append(std::shared_ptr<const ::CE::Input::PollSnapshot> poll, Clock::time_point completed_at) {
                records_ += poll->records.size();
                polls_.push_back(std::move(poll));
                next_poll_ =
                    completed_at > Clock::time_point::max() - polling_spacing_ ? Clock::time_point::max() : completed_at + polling_spacing_;
            }
            [[nodiscard]] bool update_due(Clock::time_point now) const {
                return now >= next_update_ || polls_.size() >= options_.gameplay_capacity || records_ >= options_.record_capacity;
            }
            Update update(::CE::Game::AbstractGame& game, const WindowState& window, const std::stop_source& stop) {
                const auto now = Clock::now();
                Update result{std::exchange(polls_, {}), true};
                records_ = 0;
                auto input = input_.consume_polls(now, result.polls);
                result.admitted =
                    game.update_presentation({input, window, std::chrono::duration<double>(now - previous_update_).count(), stop});
                previous_update_ = now;
                next_update_ = now > Clock::time_point::max() - options_.interval ? Clock::time_point::max() : now + options_.interval;
                if (!stop.stop_requested()) {
                    frame.recycle();
                    ::CE::Rendering::FrameWriter writer(frame);
                    feedback.revision = game.prepare_presentation_frame(writer);
                    feedback.prepared_at = Clock::now();
                    prepared = true;
                }
                return result;
            }
            void render(
                ::CE::Rendering::Renderer& renderer,
                ::CE::Rendering::PresentationSurface& surface,
                const ::CE::Rendering::Frame* world
            ) {
                feedback.world_present = world != nullptr;
                feedback.render_started = Clock::now();
                renderer.clear();
                if (world)
                    renderer.render(*world);
                feedback.world_render_finished = Clock::now();
                renderer.render(frame);
                feedback.ui_render_finished = Clock::now();
                surface.present();
                feedback.presented_at = Clock::now();
            }
        };

        void validate_presentation(const ::CE::Game::PresentationOptions& options) {
            if (options.enabled && (options.interval <= ::CE::Input::ObservationClock::duration::zero() || !options.gameplay_capacity ||
                                    !options.record_capacity))
                throw ::CE::Exceptions::invalid_args(CE_HERE, "Presentation requires positive interval and input capacities");
        }

        const char* shutdown_cause_name(ShutdownCause cause) noexcept {
            switch (cause) {
                case ShutdownCause::None: return "none";
                case ShutdownCause::StopRequested: return "stop_requested";
                case ShutdownCause::WindowClose: return "window_close";
                case ShutdownCause::Failure: return "failure";
                case ShutdownCause::AcceptedRequest: return "accepted_request";
            }
            return "unknown";
        }
    }
    std::shared_ptr<Detail::RuntimePressureState> Detail::GameRuntimeAccess::pressure_state(GameRuntime& runtime) {
        return runtime.pressure_state_;
    }

    Detail::RuntimePressureWatch Detail::GameRuntimeAccess::watch_pressure(
        GameRuntime& runtime,
        ::CE::Events::EventChannel<RuntimePressureChanged>::Callback callback
    ) {
        return runtime.watch_runtime_pressure(std::move(callback));
    }

    void Detail::GameRuntimeAccess::publish_pressure(GameRuntime& runtime) {
        runtime.publish_runtime_pressure();
    }

    void Detail::GameRuntimeAccess::set_simulation_thread_factory(
        GameRuntime& runtime,
        std::function<std::thread(std::function<void()>)> factory
    ) {
        if (!factory)
            throw ::CE::Exceptions::invalid_args(CE_HERE, "Simulation thread factory must not be empty");
        if (runtime.run_started_.load(std::memory_order_acquire))
            throw ::CE::Exceptions::failed_operation(CE_HERE, "Simulation thread factory must be configured before run");
        runtime.simulation_thread_factory_ = std::move(factory);
    }

    GameRuntime::GameRuntime(
        Context& engine,
        ::CE::Game::AbstractGame& game,
        const RunMode mode,
        const Input::PollingOptions polling,
        const ::CE::Runtime::Simulation::TimingOptions timing,
        const ::CE::Runtime::FramePacingOptions frame_pacing
    )
    : engine_(engine), game_(game), mode_(mode), polling_(polling), settings_(frame_pacing, timing, [weak = std::weak_ptr(scheduler_)] {
          if (const auto scheduler = weak.lock()) {
              std::lock_guard lock(scheduler->mutex);
              scheduler->wake.notify_all();
          }
      }) {
        // Reject an invalid policy before starting any platform or game resources.
        (void)Input::PollingBacklog(polling_);
        if (mode_ != RunMode::Sequential && mode_ != RunMode::Concurrent)
            throw ::CE::Exceptions::invalid_args(CE_HERE, "Unknown game runtime mode");
        pressure_state_ = std::make_shared<Detail::RuntimePressureState>();
        shutdown_ = std::make_unique<Detail::ShutdownController>(stop_source_, [weak = std::weak_ptr(scheduler_)] {
            if (const auto scheduler = weak.lock()) {
                std::lock_guard lock(scheduler->mutex);
                scheduler->wake.notify_all();
            }
        });
    }

    GameRuntime::~GameRuntime() {
        settings_.close();
        pressure_state_->close();
        lifecycle_.close();
    }

    void GameRuntime::run() {
        if (run_started_.exchange(true, std::memory_order_acq_rel))
            throw ::CE::Exceptions::failed_operation(CE_HERE, "GameRuntime::run is single-use");
        std::stop_callback wake_on_stop(stop_source_.get_token(), [scheduler = scheduler_] {
            std::lock_guard lock(scheduler->mutex);
            scheduler->wake.notify_all();
        });
        // Reserve the graph before either runtime can initialize or clean up its adapters.
        bool admitted = false;
        try {
            pressure_state_->bind_owner();
            shutdown_->begin(engine_.events());
            engine_.begin_session();
            admitted = true;
            lifecycle_.begin(engine_.event_context_, engine_.window_state().snapshot().session);
            next_timing_report_ = next_platform_report_ = ::CE::Runtime::Simulation::Clock::now() + std::chrono::seconds{2};
            CE_LOG_INFO(
                ::CE::Logging::Categories::engine,
                "subsystem=runtime domain={} context={} operation=session_begin mode={} timing={} polling={} capacity={}",
                diagnostics_.domain, engine_.diagnostic_id(), static_cast<int>(mode_), static_cast<int>(settings_.snapshot().timing.mode),
                static_cast<int>(polling_.policy), polling_.capacity
            );
            if (mode_ == RunMode::Sequential)
                run_sequential();
            else
                run_concurrent();
        } catch (...) {
            settings_.close();
            if (!admitted)
                shutdown_->close();
            stop();
            report_session(true);
            run_finished_.store(true, std::memory_order_release);
            pressure_state_->close();
            if (admitted)
                finish_lifecycle(std::current_exception());
            else {
                lifecycle_.close();
            }
            throw;
        }
        stop();
        settings_.close();
        report_session(false);
        run_finished_.store(true, std::memory_order_release);
        pressure_state_->close();
        finish_lifecycle({});
    }

    RuntimeStats GameRuntime::diagnostics() const {
        if (run_started_.load(std::memory_order_acquire) && !run_finished_.load(std::memory_order_acquire))
            throw ::CE::Exceptions::failed_operation(CE_HERE, "Runtime diagnostics require a completed or unstarted session");
        return diagnostics_;
    }

    ShutdownEndpoint GameRuntime::shutdown() const {
        return shutdown_->endpoint();
    }

    ShutdownPolicy GameRuntime::set_shutdown_policy(
        ShutdownPolicyCallback callback,
        ShutdownPolicyOptions options,
        CE::Events::EventBus::Delivery delivery
    ) {
        if (run_started_.load(std::memory_order_acquire))
            throw CE::Exceptions::failed_operation(CE_HERE, "Install shutdown policy before run");
        if (options.native_close == NativeClosePolicy::Negotiate && !engine_.window().supports_close_intent())
            throw CE::Exceptions::failed_operation(
                CE_HERE, "This window cannot consume native close intent; choose Force for host-only negotiation"
            );
        return shutdown_->policy(std::move(callback), options, std::move(delivery));
    }

    void GameRuntime::process_shutdown() {
        if (stop_source_.stop_requested()) {
            shutdown_->force(ShutdownCause::StopRequested);
            return;
        }
        auto& window = engine_.window();
        window.check_native_failure();
        const bool intent = window.supports_close_intent() ? window.consume_close_intent() : window.should_close();
        if (intent) {
            try {
                const auto selected = engine_.window_state().snapshot();
                const CE::Platform::WindowCloseRequested record{
                    engine_.event_context_, selected.session, selected.source, Detail::ViewSourceAccess::identity(),
                    std::chrono::steady_clock::now()
                };
                CE_LOG_DEBUG(
                    CE::Logging::Categories::platform,
                    "subsystem=events event=window-close-requested operation=notification_attempt context={} session={} source={} intent={}",
                    record.context, record.session, record.source, record.intent
                );
                shutdown_->window_close(engine_.events(), record);
            } catch (...) {
                CE::Diagnostics::report_failure("native shutdown intent admission", std::current_exception());
            }
        }
        shutdown_->process(engine_.events(), lifecycle_, initialized_);
    }

    void GameRuntime::report_session(const bool failed) const noexcept {
        if (failed) {
            ::CE::Diagnostics::report_outcome("runtime", diagnostics_.domain, phase_, "failed");
            CE_LOG_ERROR(
                ::CE::Logging::Categories::engine, "subsystem=runtime domain={} operation={} outcome=failed", diagnostics_.domain, phase_
            );
        }
        CE_LOG_INFO(
            ::CE::Logging::Categories::engine,
            "subsystem=runtime domain={} operation=session_end outcome={} updates={} polls={} published={} rendered={}",
            diagnostics_.domain, failed ? "failed" : "completed", diagnostics_.updates, diagnostics_.polls, diagnostics_.published,
            diagnostics_.rendered
        );
        CE_LOG_DEBUG(
            ::CE::Logging::Categories::engine,
            "subsystem=runtime domain={} operation=summary superseded={} skipped={} dropped_batches={} dropped_ns={} peak_polls={} resizes={} input_records={} focus_changes={} backpressure={}",
            diagnostics_.domain, diagnostics_.superseded, diagnostics_.skipped_publication, diagnostics_.dropped_batches,
            diagnostics_.dropped_nanoseconds, diagnostics_.peak_polls, diagnostics_.resizes, diagnostics_.input_records,
            diagnostics_.focus_changes, diagnostics_.backpressure
        );
        if (diagnostics_.presentation_updates)
            CE_LOG_INFO(
                ::CE::Logging::Categories::engine,
                "subsystem=runtime domain={} operation=presentation_summary updates={} input_resets={} input_overflows={}",
                diagnostics_.domain, diagnostics_.presentation_updates, diagnostics_.input_resets, diagnostics_.input_overflows
            );
        if (diagnostics_.dropped_batches >= 2)
            CE_LOG_WARN(
                ::CE::Logging::Categories::engine,
                "subsystem=runtime domain={} operation=lag_recovery outcome=dropped batches={} duration_ns={}", diagnostics_.domain,
                diagnostics_.dropped_batches, diagnostics_.dropped_nanoseconds
            );
    }

    void GameRuntime::preserve_failure(std::exception_ptr& first, const char* phase, std::exception_ptr next) {
        if (next && !first)
            phase_ = phase;
        else if (next && first != next) {
            lifecycle_.secondary(phase, next);
            ::CE::Diagnostics::report_outcome("runtime", diagnostics_.domain, phase, "secondary_failure");
        }
        ::CE::Diagnostics::preserve_failure(first, phase, std::move(next));
    }

    void GameRuntime::observe_input(const std::shared_ptr<const Input::PollSnapshot>& snapshot) noexcept {
        if (snapshot)
            diagnostics_.input_records += snapshot->records.size();
        try {
            auto& input = engine_.input();
            if (!input.supports_focus())
                return;
            const auto focus = input.routing().current();
            if (focus->epoch != observed_focus_epoch_) {
                observed_focus_epoch_ = focus->epoch;
                ++diagnostics_.focus_changes;
                CE_LOG_DEBUG(
                    ::CE::Logging::Categories::platform, "subsystem=input domain={} operation=focus target={} epoch={} routing={}",
                    diagnostics_.domain, focus->target, focus->epoch, static_cast<int>(focus->routing)
                );
            }
        } catch (...) {
            ::CE::Diagnostics::report_failure("input diagnostic observation", std::current_exception());
        }
    }

    void GameRuntime::observe_timing(const ::CE::Runtime::Simulation::Batch& batch) noexcept {
        if (batch.dropped > ::CE::Runtime::Simulation::Clock::duration::zero()) {
            ++diagnostics_.dropped_batches;
            diagnostics_.dropped_nanoseconds += std::chrono::duration_cast<std::chrono::nanoseconds>(batch.dropped).count();
        }
        const auto now = ::CE::Runtime::Simulation::Clock::now();
        if (now < next_timing_report_)
            return;
        next_timing_report_ = now + std::chrono::seconds{2};
        const auto newly_dropped = diagnostics_.dropped_batches - reported_drops_;
        if (newly_dropped >= 2) {
            lag_warning_ = true;
            CE_LOG_WARN(
                ::CE::Logging::Categories::engine,
                "subsystem=runtime domain={} operation=lag_recovery outcome=degraded new_batches={} dropped_ns={}", diagnostics_.domain,
                newly_dropped, diagnostics_.dropped_nanoseconds
            );
        } else if (lag_warning_ && newly_dropped == 0) {
            lag_warning_ = false;
            CE_LOG_INFO(
                ::CE::Logging::Categories::engine, "subsystem=runtime domain={} operation=lag_recovery outcome=recovered batches={}",
                diagnostics_.domain, diagnostics_.dropped_batches
            );
        }
        reported_drops_ = diagnostics_.dropped_batches;
        pressure_state_->stage_lag(lag_warning_, diagnostics_.dropped_batches, diagnostics_.dropped_nanoseconds);
        CE_LOG_DEBUG(
            ::CE::Logging::Categories::engine,
            "subsystem=runtime domain={} operation=simulation_summary updates={} published={} superseded={} skipped={}",
            diagnostics_.domain, diagnostics_.updates, diagnostics_.published, diagnostics_.superseded, diagnostics_.skipped_publication
        );
    }

    void GameRuntime::observe_platform(const bool pressure) noexcept {
        const auto now = ::CE::Runtime::Simulation::Clock::now();
        if (pressure) {
            ++diagnostics_.backpressure;
            if (pressure_started_ == ::CE::Runtime::Simulation::Clock::time_point{})
                pressure_started_ = now;
        } else if (pressure_started_ != ::CE::Runtime::Simulation::Clock::time_point{}) {
            if (pressure_warning_)
                CE_LOG_INFO(
                    ::CE::Logging::Categories::engine,
                    "subsystem=runtime domain={} operation=poll_backpressure outcome=recovered duration_ms={} observations={}",
                    diagnostics_.domain, std::chrono::duration_cast<std::chrono::milliseconds>(now - pressure_started_).count(),
                    diagnostics_.backpressure
                );
            pressure_started_ = {};
            pressure_warning_ = false;
        }
        if (now < next_platform_report_)
            return;
        next_platform_report_ = now + std::chrono::seconds{2};
        if (pressure && now - pressure_started_ >= std::chrono::milliseconds{100}) {
            pressure_warning_ = true;
            CE_LOG_WARN(
                ::CE::Logging::Categories::engine,
                "subsystem=runtime domain={} operation=poll_backpressure outcome=degraded duration_ms={} observations={}",
                diagnostics_.domain, std::chrono::duration_cast<std::chrono::milliseconds>(now - pressure_started_).count(),
                diagnostics_.backpressure
            );
        }
        CE_LOG_DEBUG(
            ::CE::Logging::Categories::engine,
            "subsystem=runtime domain={} operation=platform_summary polls={} rendered={} peak_polls={} resizes={}", diagnostics_.domain,
            diagnostics_.polls, diagnostics_.rendered, diagnostics_.peak_polls, diagnostics_.resizes
        );
    }

    void GameRuntime::publish_ready() {
        process_shutdown();
        if (stop_source_.stop_requested())
            return;
        if (const auto current = lifecycle_.ready(initialized_, stop_source_.stop_requested())) {
            CE_LOG_DEBUG(
                CE::Logging::Categories::engine,
                "subsystem=events event=runtime-ready operation=notification_attempt context={} session={} sequence={}", current->context,
                current->session, current->sequence
            );
            engine_.events().notify(runtime_ready_event, RuntimeReady{*current});
        }
    }

    void GameRuntime::publish_shutdown_starting(std::exception_ptr failure) noexcept {
        settings_.close();
        shutdown_->force(
            failure                         ? ShutdownCause::Failure
            : stop_source_.stop_requested() ? ShutdownCause::StopRequested
                                            : ShutdownCause::WindowClose
        );
        const auto cause = shutdown_->cause();
        stop();
        try {
            if (const auto current = lifecycle_.starting(initialized_, cause)) {
                CE_LOG_DEBUG(
                    CE::Logging::Categories::engine,
                    "subsystem=events event=shutdown-starting operation=notification_attempt context={} session={} sequence={} cause={} request={} superseded_request={} reached_ready={} renderer_ready={} input_ready={} game_ready={} simulation_owner_ready={}",
                    current->context, current->session, current->sequence, shutdown_cause_name(current->cause),
                    current->committed_request ? current->committed_request->id : 0,
                    current->superseded_request ? current->superseded_request->id : 0, current->reached_ready,
                    current->initialized.renderer, current->initialized.input, current->initialized.game,
                    current->initialized.simulation_owner
                );
                engine_.events().notify(shutdown_starting_event, ShutdownStarting{*current});
            }
        } catch (...) {
            CE::Diagnostics::report_failure("shutdown starting observation", std::current_exception());
        }
    }

    void GameRuntime::publish_quiescing() noexcept {
        shutdown_->quiescing();
        try {
            if (const auto current = lifecycle_.quiescing()) {
                CE_LOG_DEBUG(
                    CE::Logging::Categories::engine,
                    "subsystem=events event=runtime-quiescing operation=notification_attempt context={} session={} sequence={} reached_ready={}",
                    current->context, current->session, current->sequence, current->reached_ready
                );
                engine_.events().notify(runtime_quiescing_event, RuntimeQuiescing{*current});
            }
        } catch (...) {
            CE::Diagnostics::report_failure("runtime quiescing observation", std::current_exception());
        }
    }

    void GameRuntime::finish_lifecycle(std::exception_ptr failure) noexcept {
        shutdown_->close();
        Detail::RuntimeServicesAccess::close(engine_.services_);
        Detail::ViewSourceAccess::close(engine_.simulation_view_);
        Detail::ViewSourceAccess::close(engine_.window_state_);
        try {
            const auto current = lifecycle_.stopped(diagnostics_, phase_, failure);
            CE_LOG_DEBUG(
                CE::Logging::Categories::engine,
                "subsystem=events event=runtime-stopped operation=notification_attempt context={} session={} sequence={} outcome={} secondary_failures={}",
                current.context, current.session, current.sequence, current.outcome == RuntimeOutcome::Failed ? "failed" : "completed",
                current.secondary_failure_count
            );
            engine_.events().notify(runtime_stopped_event, RuntimeStopped{current});
        } catch (...) {
            CE::Diagnostics::report_failure("runtime stopped observation", std::current_exception());
        }
    }

    void GameRuntime::bind_renderer_maintenance() {
        maintenance_binding_ = engine_.services().on_maintenance([&renderer = engine_.renderer()](const PlatformMaintenance& phase) {
            if (phase.reason != MaintenanceReason::FinalCollection)
                renderer.maintain_resources();
        });
    }

    void GameRuntime::publish_step(const Simulation::Step& step, double dropped) {
        Detail::RuntimeServicesAccess::step(engine_.services_, std::chrono::duration<double>(step.delta).count(),
            step.kind, dropped, engine_.simulation_view().snapshot().revision);
    }

    WindowState GameRuntime::select_window() {
        auto& window = engine_.window();
        window.check_native_failure();
        WindowState next;
        next.logical_size = window.logical_size();
        next.framebuffer_size = window.framebuffer_size();
        next.focused = window.focused();
        next.observed_at = std::chrono::steady_clock::now();
        Detail::ViewSourceAccess::select(engine_.window_state_, next);
        window.check_native_failure();
        return engine_.window_state_.snapshot();
    }

    void GameRuntime::select_simulation_view(const WindowState& selected) {
        SimulationView next;
        next.logical_size = selected.logical_size;
        next.framebuffer_size = selected.framebuffer_size;
        next.window_revision = selected.revision;
        next.observed_at = std::chrono::steady_clock::now();
        Detail::ViewSourceAccess::select(engine_.simulation_view_, next);
    }

    bool GameRuntime::window_selection_current(const WindowState& selected) const {
        auto& window = engine_.window();
        window.check_native_failure();
        return window.logical_size() == selected.logical_size && window.framebuffer_size() == selected.framebuffer_size &&
               window.focused() == selected.focused;
    }

    void GameRuntime::run_sequential() {
        if (stop_source_.stop_requested()) {
            finish_unstarted_session();
            return;
        }

        auto& renderer = engine_.renderer();
        auto& input = engine_.input();
        ::CE::Rendering::Frame frame;
        ::CE::Game::PresentationOptions presentation_options;
        std::unique_ptr<PresentationState> presentation;
        std::unique_ptr<::CE::Input::Detail::GameplayMailbox> gameplay;
        bool renderer_started = false;
        bool input_started = false;
        bool game_started = false;
        bool simulation_started = false;
        ViewAttachment viewport_binding;
        std::exception_ptr failure;

        try {
            phase_ = "presentation_configuration";
            presentation_options = game_.presentation_options();
            validate_presentation(presentation_options);
            phase_ = "window_selection";
            auto& window = engine_.window();
            renderer_started = true;
            phase_ = "renderer_initialize";
            renderer.initialize();
            renderer_ready_ = true;
            initialized_.renderer = true;
            bind_renderer_maintenance();
            engine_.platform_dispatcher().open([scheduler = scheduler_] {
                std::lock_guard lock(scheduler->mutex);
                scheduler->wake.notify_all();
            });
            simulation_dispatcher_.open([scheduler = scheduler_] {
                std::lock_guard lock(scheduler->mutex);
                scheduler->wake.notify_all();
            });
            simulation_dispatcher_.bind_owner();
            initialized_.simulation_owner = true;
            input_started = true;
            phase_ = "input_initialize";
            input.initialize(window);
            initialized_.input = true;
            CE_LOG_INFO(
                ::CE::Logging::Categories::platform, "subsystem=input domain={} operation=capabilities state={} events={} text={} focus={}",
                diagnostics_.domain, input.supports(::CE::Input::Capture::Channel::State),
                input.supports(::CE::Input::Capture::Channel::Events), input.supports(::CE::Input::Capture::Channel::Text),
                input.supports_focus()
            );
            game_started = true;
            phase_ = "game_platform_init";
            game_.init_platform();
            if (!stop_source_.stop_requested()) {
                phase_ = "platform_dispatch";
                engine_.platform_dispatcher().drain(engine_);
            }

            // Platform initialization may register bindings and upload assets.
            // Sample its input baseline before simulation initialization.
            auto previous_poll = input.action_snapshot();
            if (!previous_poll)
                throw ::CE::Exceptions::failed_operation(CE_HERE, "Input adapter did not supply an initial snapshot");
            auto selected_window = select_window();
            viewport_binding = engine_.window_state().watch([&](const WindowStateChanged& change) {
                if (change.seed || change.previous.framebuffer_size != change.current.framebuffer_size) {
                    renderer.set_viewport(change.current.framebuffer_size);
                    if (!change.seed)
                        ++diagnostics_.resizes;
                }
            });
            Detail::RuntimeServicesAccess::bind_simulation(engine_.services_);
            select_simulation_view(selected_window);
            if (!stop_source_.stop_requested()) {
                simulation_started = true;
                phase_ = "game_simulation_init";
                game_.init_simulation();
                initialized_.game = true;
            }
            publish_ready();
            const auto started_at = ::CE::Runtime::Simulation::Clock::now();
            ::CE::Input::Accumulator accumulator(previous_poll, started_at);
            Input::PollingBacklog backlog(polling_);
            if (presentation_options.enabled) {
                presentation = std::make_unique<PresentationState>(presentation_options, previous_poll, started_at, polling_.spacing);
                gameplay = std::make_unique<::CE::Input::Detail::GameplayMailbox>(
                    presentation_options.gameplay_capacity, presentation_options.record_capacity,
                    presentation_options.quarantine_absolute_axes
                );
            }
            const auto initial_settings = settings_.snapshot();
            ::CE::Runtime::Simulation::Scheduler timing(initial_settings.timing, started_at);
            auto timing_revision = initial_settings.timing_revision;
            FramePacer pacing(initial_settings.frame_pacing);
            auto frame_pacing_revision = initial_settings.frame_pacing_revision;
            bool published = false;

            while (!stop_source_.stop_requested()) {
                phase_ = "platform_dispatch";
                if (presentation)
                    engine_.platform_dispatcher().drain(engine_, 1);
                else
                    engine_.platform_dispatcher().drain(engine_);
                process_shutdown();
                if (stop_source_.stop_requested())
                    break;
                // Sequential execution cannot poll during update(), but spacing
                // still applies. A delayed poll never delays simulation or rendering.
                if (presentation ? presentation->poll_due(::CE::Input::ObservationClock::now())
                                 : backlog.poll_due(::CE::Input::ObservationClock::now())) {
                    phase_ = "input_poll";
                    input.poll();
                    ++diagnostics_.polls;
                    window.check_native_failure();
                    process_shutdown();
                    if (stop_source_.stop_requested())
                        break;
                    auto completed = input.poll_snapshot();
                    observe_input(completed);
                    if (presentation)
                        presentation->append(std::move(completed), ::CE::Input::ObservationClock::now());
                    else {
                        backlog.complete(std::move(completed), ::CE::Input::ObservationClock::now());
                        diagnostics_.peak_polls = std::max<std::uint64_t>(diagnostics_.peak_polls, backlog.completed_polls());
                    }
                }
                if (stop_source_.stop_requested())
                    break;
                selected_window = select_window();
                if (presentation && presentation->update_due(::CE::Input::ObservationClock::now())) {
                    phase_ = "presentation_update";
                    auto updated_ui = presentation->update(game_, selected_window, stop_source_);
                    ++diagnostics_.presentation_updates;
                    gameplay->append(updated_ui.polls, updated_ui.admitted);
                    diagnostics_.input_resets = gameplay->resets();
                    diagnostics_.input_overflows = gameplay->overflows();
                    diagnostics_.peak_polls = std::max<std::uint64_t>(diagnostics_.peak_polls, gameplay->size());
                }
                if (stop_source_.stop_requested())
                    break;
                const auto requested_timing = settings_.snapshot();
                if (requested_timing.timing_revision != timing_revision) {
                    timing = Simulation::Scheduler(requested_timing.timing, Simulation::Clock::now());
                    timing_revision = requested_timing.timing_revision;
                }
                const auto batch = timing.advance(::CE::Runtime::Simulation::Clock::now());
                observe_timing(batch);
                observe_platform(false);
                publish_runtime_pressure();
                bool updated = false;
                for (std::size_t i = 0; i < batch.steps.size(); ++i) {
                    // Every actual update gets its own detached mailbox and whole
                    // input transfer. A cycle with no update leaves the backlog intact.
                    simulation_dispatcher_.drain();
                    if (stop_source_.stop_requested())
                        break;
                    const auto consumed_at = ::CE::Input::ObservationClock::now();
                    std::uint64_t input_reset_epoch = 0;
                    std::vector<std::shared_ptr<const Input::PollSnapshot>> polls;
                    if (gameplay) {
                        auto delivered = gameplay->consume();
                        input_reset_epoch = delivered.reset_epoch;
                        if (delivered.reset_baseline)
                            accumulator.reset(std::move(delivered.reset_baseline), consumed_at);
                        polls = std::move(delivered.polls);
                    } else
                        polls = backlog.consume();
                    auto state = accumulator.consume_polls(consumed_at, std::move(polls));
                    const auto& step = batch.steps[i];
                    const auto dropped = i + 1 == batch.steps.size() ? std::chrono::duration<double>(batch.dropped).count() : 0.0;
                    select_simulation_view(selected_window);
                    if (stop_source_.stop_requested())
                        break;
                    phase_ = "simulation_step_services";
                    publish_step(step, dropped);
                    if (stop_source_.stop_requested())
                        break;
                    phase_ = "game_update";
                    ++diagnostics_.updates;
                    game_.update(
                        ::CE::Game::TickContext{
                            std::chrono::duration<double>(step.delta).count(), state, selected_window.framebuffer_size, step.kind, dropped,
                            selected_window.logical_size, stop_source_, input_reset_epoch
                        }
                    );
                    updated = true;
                    if (stop_source_.stop_requested())
                        break;
                }
                if (!stop_source_.stop_requested() && !presentation) {
                    phase_ = "platform_dispatch";
                    engine_.platform_dispatcher().drain(engine_);
                }

                // Publish only the final useful state from the bounded batch.
                // Retain that complete frame for cycles without a simulation update.
                if (updated) {
                    phase_ = "prepare_frame";
                    frame.recycle();
                    ::CE::Rendering::FrameWriter writer(frame);
                    game_.prepare_render_frame(writer);
                    published = true;
                    ++diagnostics_.published;
                }
                const auto requested_pacing = settings_.snapshot();
                if (requested_pacing.frame_pacing_revision != frame_pacing_revision) {
                    pacing = FramePacer(requested_pacing.frame_pacing);
                    frame_pacing_revision = requested_pacing.frame_pacing_revision;
                }
                if ((published || (presentation && presentation->prepared)) && pacing.due(FramePacer::Clock::now()) &&
                    window_selection_current(selected_window) && selected_window.framebuffer_size.width > 0 &&
                    selected_window.framebuffer_size.height > 0) {
                    phase_ = "render_present";
                    pacing.frame_started(FramePacer::Clock::now());
                    if (presentation)
                        presentation->render(renderer, engine_.surface(), published ? &frame : nullptr);
                    else {
                        renderer.clear();
                        renderer.render(frame);
                        engine_.surface().present();
                    }
                    ++diagnostics_.rendered;
                    if (presentation) {
                        phase_ = "presentation_feedback";
                        game_.presentation_feedback(presentation->feedback);
                    }
                }
                phase_ = "platform_maintenance";
                Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::Running);
                std::unique_lock lock(scheduler_->mutex);
                const auto now = FramePacer::Clock::now();
                const auto render_deadline = (published || (presentation && presentation->prepared)) && !pacing.due(now)
                                                 ? pacing.next_frame_at()
                                                 : FramePacer::Clock::time_point::max();
                const auto poll_deadline = presentation ? presentation->next_poll() : backlog.next_poll_at();
                const auto presentation_deadline = presentation ? presentation->next_update() : FramePacer::Clock::time_point::max();
                const auto deadline = std::min(
                    {timing.next_update_at(), poll_deadline, presentation_deadline, render_deadline, now + resource_maintenance_interval}
                );
                scheduler_->wake.wait_until(lock, deadline, [&] {
                    const auto requested = settings_.snapshot();
                    return stop_source_.stop_requested() || engine_.platform_dispatcher().has_pending() || shutdown_->has_pending() ||
                           requested.timing_revision != timing_revision || requested.frame_pacing_revision != frame_pacing_revision;
                });
            }
        } catch (...) {
            failure = std::current_exception();
        }

        const auto finish = [this, &failure](const char* phase, auto&& operation) {
            try {
                operation();
            } catch (...) {
                preserve_failure(failure, phase, std::current_exception());
            }
        };
        publish_shutdown_starting(failure);
        finish("close worker submissions", [this] { engine_.close_worker_submissions(); });
        finish("close simulation dispatcher", [this] { simulation_dispatcher_.close(); });
        if (simulation_started)
            finish("game simulation deinit", [this] { game_.deinit_simulation(); });
        if (game_started)
            finish("game quiesce", [this] { game_.quiesce(); });
        publish_quiescing();
        finish_worker_shutdown(failure);
        finish("pending native window callback", [this] { engine_.window().check_native_failure(); });
        finish("close platform dispatcher", [this] { engine_.platform_dispatcher().close(); });
        // Frames and game dependencies remain alive through accepted CPU work.
        finish("recycle frame", [&frame] { frame.recycle(); });
        if (presentation)
            finish("recycle presentation frame", [&] { presentation->frame.recycle(); });
        if (game_started)
            finish("game platform deinit", [this] { game_.deinit_platform(); });
        finish("final platform maintenance", [this] {
            Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::FinalCollection);
        });
        if (renderer_ready_)
            finish("renderer maintenance", [&renderer] { renderer.maintain_resources(); });
        // Adapters must also clean up if initialize() only completed partway.
        if (input_started)
            finish("input deinitialize", [&input] { input.deinitialize(); });
        viewport_binding.reset();
        maintenance_binding_.reset();
        if (renderer_started)
            finish("renderer deinitialize", [&renderer] { renderer.deinitialize(); });
        renderer_ready_ = false;
        if (failure)
            std::rethrow_exception(failure);
    }

    void GameRuntime::publish_runtime_pressure() noexcept {
        if (publishing_pressure_)
            return;
        const auto change = pressure_state_->take_change(
            pressure_warning_, diagnostics_.backpressure, ::CE::Runtime::Simulation::Clock::now()
        );
        if (!change)
            return;
        publishing_pressure_ = true;
        CE_LOG_DEBUG(
            CE::Logging::Categories::engine,
            "subsystem=events event=runtime-pressure-changed operation=notification_attempt source={} revision={} simulation_lag={} input_backpressure={} dropped_batches={} dropped_ns={} backpressure_observations={}",
            change->current.source, change->current.revision, change->current.conditions.simulation_lag,
            change->current.conditions.input_backpressure, change->current.dropped_batches, change->current.dropped_nanoseconds,
            change->current.backpressure_observations
        );
        engine_.events().notify(Detail::runtime_pressure_changed_event, *change);
        publishing_pressure_ = false;
    }

    Detail::RuntimePressureWatch
    GameRuntime::watch_runtime_pressure(std::function<void(const Detail::RuntimePressureChanged&)> callback) {
        if (!callback)
            throw ::CE::Exceptions::invalid_args(CE_HERE, "Runtime pressure watch requires a callback");
        // Selection and attachment share the platform owner (or synchronized
        // pre-run setup). Simulation can stage state but cannot commit a change
        // between this seed capture and listener registration. No callback runs
        // here, and failed registration releases captures outside state locks.
        const auto seed = pressure_state_->owner_snapshot();
        if (seed.closed)
            return {{}, seed};
        auto registration = engine_.events().register_listener(
            Detail::runtime_pressure_changed_event,
            [source = seed.source, callback = std::move(callback)](const Detail::RuntimePressureChanged& change) {
                if (change.current.source == source)
                    callback(change);
            }
        );
        return {std::move(registration), seed};
    }

    void GameRuntime::run_concurrent() {
        if (stop_source_.stop_requested()) {
            finish_unstarted_session();
            return;
        }

        enum class SlotState { Free, Writing, Ready, Rendering, Retired, Recycling };
        struct Slot {
            ::CE::Rendering::Frame frame;
            SlotState state = SlotState::Free; // Guarded by scheduler_->mutex.
        };
        struct Handoff {
            Input::PollingBacklog backlog;
            WindowState window;
            std::optional<std::size_t> ready;
            std::exception_ptr worker_failure;
            bool worker_done = false;
            bool simulation_bound = false;
            bool simulation_ready = false;
            bool start_released = false;
            const char* worker_phase = "simulation_start";
        };

        auto& renderer = engine_.renderer();
        auto& input = engine_.input();
        std::array<Slot, 3> slots;
        Handoff handoff{Input::PollingBacklog(polling_)};
        ::CE::Game::PresentationOptions presentation_options;
        std::unique_ptr<PresentationState> presentation;
        std::unique_ptr<::CE::Input::Detail::GameplayMailbox> gameplay;
        std::thread worker;
        bool renderer_started = false;
        bool input_started = false;
        bool game_started = false;
        ViewAttachment viewport_binding;
        std::exception_ptr failure;

        try {
            phase_ = "presentation_configuration";
            presentation_options = game_.presentation_options();
            validate_presentation(presentation_options);
            phase_ = "window_selection";
            auto& window = engine_.window();
            renderer_started = true;
            phase_ = "renderer_initialize";
            renderer.initialize();
            renderer_ready_ = true;
            initialized_.renderer = true;
            bind_renderer_maintenance();
            engine_.platform_dispatcher().open([scheduler = scheduler_] {
                std::lock_guard lock(scheduler->mutex);
                scheduler->wake.notify_all();
            });
            // Accept initialization-time posts before the dedicated simulation
            // worker exists; execution ownership is bound by that worker.
            simulation_dispatcher_.open([scheduler = scheduler_] {
                std::lock_guard lock(scheduler->mutex);
                scheduler->wake.notify_all();
            });
            input_started = true;
            phase_ = "input_initialize";
            input.initialize(window);
            initialized_.input = true;
            CE_LOG_INFO(
                ::CE::Logging::Categories::platform, "subsystem=input domain={} operation=capabilities state={} events={} text={} focus={}",
                diagnostics_.domain, input.supports(::CE::Input::Capture::Channel::State),
                input.supports(::CE::Input::Capture::Channel::Events), input.supports(::CE::Input::Capture::Channel::Text),
                input.supports_focus()
            );
            game_started = true;
            phase_ = "game_platform_init";
            game_.init_platform();
            if (!stop_source_.stop_requested()) {
                phase_ = "platform_dispatch";
                engine_.platform_dispatcher().drain(engine_);
            }

            auto previous_poll = input.action_snapshot();
            if (!previous_poll)
                throw ::CE::Exceptions::failed_operation(CE_HERE, "Input adapter did not supply an initial snapshot");
            auto selected_window = select_window();
            viewport_binding = engine_.window_state().watch([&](const WindowStateChanged& change) {
                if (change.seed || change.previous.framebuffer_size != change.current.framebuffer_size) {
                    renderer.set_viewport(change.current.framebuffer_size);
                    if (!change.seed)
                        ++diagnostics_.resizes;
                }
            });
            handoff.window = selected_window;
            if (presentation_options.enabled) {
                presentation = std::make_unique<PresentationState>(
                    presentation_options, previous_poll, ::CE::Input::ObservationClock::now(), polling_.spacing
                );
                gameplay = std::make_unique<::CE::Input::Detail::GameplayMailbox>(
                    presentation_options.gameplay_capacity, presentation_options.record_capacity,
                    presentation_options.quarantine_absolute_axes
                );
            }

            // The worker owns simulation and its clock; the calling thread alone
            // touches the window, input adapter, renderer, and presentation surface.
            auto simulate = [&, previous_poll = std::move(previous_poll), baseline = selected_window]() mutable {
                const char* worker_phase = "simulation_bind";
                bool simulation_started = false;
                try {
                    simulation_dispatcher_.bind_owner();
                    worker_phase = "simulation_view_initialize";
                    Detail::RuntimeServicesAccess::bind_simulation(engine_.services_);
                    select_simulation_view(baseline);
                    {
                        std::lock_guard lock(scheduler_->mutex);
                        handoff.simulation_bound = true;
                    }
                    if (!stop_source_.stop_requested()) {
                        simulation_started = true;
                        worker_phase = "game_simulation_init";
                        game_.init_simulation();
                    }
                    {
                        std::unique_lock lock(scheduler_->mutex);
                        handoff.simulation_ready = simulation_started;
                        scheduler_->wake.notify_all();
                        scheduler_->wake.wait(lock, [&] { return handoff.start_released || stop_source_.stop_requested(); });
                    }
                    const auto started_at = ::CE::Runtime::Simulation::Clock::now();
                    ::CE::Input::Accumulator accumulator(previous_poll, started_at);
                    const auto initial_settings = settings_.snapshot();
                    ::CE::Runtime::Simulation::Scheduler timing(initial_settings.timing, started_at);
                    auto timing_revision = initial_settings.timing_revision;
                    std::vector<std::shared_ptr<const Input::PollSnapshot>> polls;
                    while (!stop_source_.stop_requested()) {
                        const auto requested_timing = settings_.snapshot();
                        if (requested_timing.timing_revision != timing_revision) {
                            timing = Simulation::Scheduler(requested_timing.timing, Simulation::Clock::now());
                            timing_revision = requested_timing.timing_revision;
                        }
                        {
                            std::unique_lock lock(scheduler_->mutex);
                            scheduler_->wake.wait_until(lock, timing.next_update_at(), [&] {
                                return stop_source_.stop_requested() || settings_.snapshot().timing_revision != timing_revision;
                            });
                            if (stop_source_.stop_requested())
                                break;
                        }
                        if (settings_.snapshot().timing_revision != timing_revision)
                            continue;
                        const auto batch = timing.advance(::CE::Runtime::Simulation::Clock::now());
                        observe_timing(batch);
                        bool updated = false;
                        for (std::size_t i = 0; i < batch.steps.size(); ++i) {
                            // Callbacks run outside the scheduler lock. Each recovery
                            // update consumes fresh polls or persistent State, never
                            // a replay of the previous update's edges/Events/Text.
                            simulation_dispatcher_.drain();
                            if (stop_source_.stop_requested())
                                break;
                            WindowState selected;
                            ::CE::Input::ObservationClock::time_point consumed_at;
                            std::uint64_t input_reset_epoch = 0;
                            std::shared_ptr<const Input::Actions::Snapshot> reset_baseline;
                            {
                                std::lock_guard lock(scheduler_->mutex);
                                if (gameplay) {
                                    auto delivered = gameplay->consume();
                                    polls = std::move(delivered.polls);
                                    reset_baseline = std::move(delivered.reset_baseline);
                                    input_reset_epoch = delivered.reset_epoch;
                                } else
                                    polls = handoff.backlog.consume();
                                selected = handoff.window;
                                consumed_at = ::CE::Input::ObservationClock::now();
                            }
                            scheduler_->wake.notify_all();
                            if (reset_baseline)
                                accumulator.reset(std::move(reset_baseline), consumed_at);
                            auto state = accumulator.consume_polls(consumed_at, std::move(polls));
                            const auto& step = batch.steps[i];
                            const auto dropped = i + 1 == batch.steps.size() ? std::chrono::duration<double>(batch.dropped).count() : 0.0;
                            select_simulation_view(selected);
                            if (stop_source_.stop_requested())
                                break;
                            worker_phase = "simulation_step_services";
                            publish_step(step, dropped);
                            if (stop_source_.stop_requested())
                                break;
                            worker_phase = "game_update";
                            ++diagnostics_.updates;
                            game_.update(
                                ::CE::Game::TickContext{
                                    std::chrono::duration<double>(step.delta).count(), state, selected.framebuffer_size, step.kind, dropped,
                                    selected.logical_size, stop_source_, input_reset_epoch
                                }
                            );
                            polls = {};
                            updated = true;
                            if (stop_source_.stop_requested())
                                break;
                        }
                        if (stop_source_.stop_requested())
                            break;
                        if (!updated)
                            continue;

                        // Never wait for the renderer to release a slot. Simulation
                        // keeps updating; only a visual snapshot is skipped.
                        std::optional<std::size_t> writable;
                        {
                            std::lock_guard lock(scheduler_->mutex);
                            for (std::size_t i = 0; i < slots.size(); ++i) {
                                if (slots[i].state == SlotState::Free) {
                                    slots[i].state = SlotState::Writing;
                                    writable = i;
                                    break;
                                }
                            }
                        }
                        if (!writable) {
                            ++diagnostics_.skipped_publication;
                            continue;
                        }

                        ::CE::Rendering::FrameWriter writer(slots[*writable].frame);
                        worker_phase = "prepare_frame";
                        game_.prepare_render_frame(writer);
                        ++diagnostics_.published;
                        {
                            std::lock_guard lock(scheduler_->mutex);
                            if (handoff.ready) {
                                slots[*handoff.ready].state = SlotState::Retired;
                                ++diagnostics_.superseded;
                            }
                            slots[*writable].state = SlotState::Ready;
                            handoff.ready = *writable;
                        }
                        scheduler_->wake.notify_all();
                    }
                } catch (...) {
                    {
                        std::lock_guard lock(scheduler_->mutex);
                        handoff.worker_failure = std::current_exception();
                        handoff.worker_phase = worker_phase;
                    }
                    shutdown_->force(ShutdownCause::Failure);
                }
                settings_.close();
                // Release unexecuted simulation captures on their owner while
                // game/resources still exist, before publishing worker_done.
                const auto finish_simulation = [&](const char* phase, auto&& operation) {
                    try {
                        operation();
                    } catch (...) {
                        const auto next = std::current_exception();
                        bool secondary = false;
                        {
                            std::lock_guard lock(scheduler_->mutex);
                            if (!handoff.worker_failure) {
                                handoff.worker_failure = next;
                                handoff.worker_phase = phase;
                            } else
                                secondary = handoff.worker_failure != next;
                        }
                        if (secondary) {
                            lifecycle_.secondary(phase, next);
                            ::CE::Diagnostics::report_failure(phase, next);
                        }
                    }
                };
                finish_simulation("simulation_dispatcher_close", [this] { simulation_dispatcher_.close(); });
                if (simulation_started)
                    finish_simulation("game simulation deinit", [this] { game_.deinit_simulation(); });
                {
                    std::lock_guard lock(scheduler_->mutex);
                    handoff.worker_done = true;
                }
                scheduler_->wake.notify_all();
            };
            phase_ = "simulation_start";
            worker = simulation_thread_factory_ ? simulation_thread_factory_(std::move(simulate)) : std::thread(std::move(simulate));
            if (!worker.joinable())
                throw ::CE::Exceptions::failed_operation(CE_HERE, "Simulation thread factory returned no thread");

            const auto initial_settings = settings_.snapshot();
            FramePacer pacing(initial_settings.frame_pacing);
            auto frame_pacing_revision = initial_settings.frame_pacing_revision;

            // Keep platform-dependent bootstrap requests moving while the worker
            // establishes its baseline. Never publish or invoke under the lock.
            for (;;) {
                {
                    std::lock_guard lock(scheduler_->mutex);
                    if (handoff.simulation_ready || handoff.worker_done || stop_source_.stop_requested())
                        break;
                }
                if (presentation) {
                    if (presentation->poll_due(::CE::Input::ObservationClock::now())) {
                        phase_ = "presentation_bootstrap_input";
                        input.poll();
                        ++diagnostics_.polls;
                        window.check_native_failure();
                        process_shutdown();
                        if (stop_source_.stop_requested())
                            break;
                        auto completed = input.poll_snapshot();
                        observe_input(completed);
                        presentation->append(std::move(completed), ::CE::Input::ObservationClock::now());
                    }
                    selected_window = select_window();
                    {
                        std::lock_guard lock(scheduler_->mutex);
                        handoff.window = selected_window;
                    }
                    if (presentation->update_due(::CE::Input::ObservationClock::now())) {
                        phase_ = "presentation_bootstrap_update";
                        auto updated_ui = presentation->update(game_, selected_window, stop_source_);
                        ++diagnostics_.presentation_updates;
                        {
                            std::lock_guard lock(scheduler_->mutex);
                            gameplay->append(updated_ui.polls, updated_ui.admitted);
                            diagnostics_.input_resets = gameplay->resets();
                            diagnostics_.input_overflows = gameplay->overflows();
                            diagnostics_.peak_polls = std::max<std::uint64_t>(diagnostics_.peak_polls, gameplay->size());
                        }
                        const auto requested_pacing = settings_.snapshot();
                        if (requested_pacing.frame_pacing_revision != frame_pacing_revision) {
                            pacing = FramePacer(requested_pacing.frame_pacing);
                            frame_pacing_revision = requested_pacing.frame_pacing_revision;
                        }
                        if (!stop_source_.stop_requested() && presentation->prepared && pacing.due(FramePacer::Clock::now()) &&
                            selected_window.framebuffer_size.width > 0 && selected_window.framebuffer_size.height > 0 &&
                            window_selection_current(selected_window)) {
                            phase_ = "presentation_bootstrap_render";
                            pacing.frame_started(FramePacer::Clock::now());
                            presentation->render(renderer, engine_.surface(), nullptr);
                            ++diagnostics_.rendered;
                            phase_ = "presentation_feedback";
                            game_.presentation_feedback(presentation->feedback);
                        }
                    }
                }
                pump_shutdown_requests(failure, presentation != nullptr);
                if (failure) {
                    stop();
                    break;
                }
                std::unique_lock lock(scheduler_->mutex);
                scheduler_->wake.wait_for(lock, std::chrono::milliseconds{1}, [&] {
                    return handoff.simulation_ready || handoff.worker_done || stop_source_.stop_requested() ||
                        engine_.platform_dispatcher().has_pending();
                });
            }
            {
                std::lock_guard lock(scheduler_->mutex);
                initialized_.simulation_owner = handoff.simulation_bound;
                initialized_.game = handoff.simulation_ready;
            }
            if (initialized_.game)
                publish_ready();
            {
                std::lock_guard lock(scheduler_->mutex);
                handoff.start_released = true;
            }
            scheduler_->wake.notify_all();

            std::optional<std::size_t> current_frame;
            // Full batches pause only polling. Rendering and recycling remain
            // available, and consumption wakes the platform to resume polling.
            while (!stop_source_.stop_requested()) {
                phase_ = "platform_dispatch";
                if (presentation)
                    engine_.platform_dispatcher().drain(engine_, 1);
                else
                    engine_.platform_dispatcher().drain(engine_);
                process_shutdown();
                if (stop_source_.stop_requested())
                    break;
                bool poll_due = false;
                bool pressure = false;
                {
                    std::lock_guard lock(scheduler_->mutex);
                    if (handoff.worker_done)
                        break;
                    poll_due = presentation ? presentation->poll_due(::CE::Input::ObservationClock::now())
                                            : handoff.backlog.poll_due(::CE::Input::ObservationClock::now());
                    pressure = !presentation && !handoff.backlog.can_poll();
                }

                observe_platform(pressure);
                publish_runtime_pressure();
                std::shared_ptr<const Input::PollSnapshot> completed_poll;
                if (poll_due) {
                    phase_ = "input_poll";
                    input.poll();
                    ++diagnostics_.polls;
                    window.check_native_failure();
                    process_shutdown();
                    if (stop_source_.stop_requested())
                        break;
                    completed_poll = input.poll_snapshot();
                    if (!completed_poll)
                        throw ::CE::Exceptions::failed_operation(CE_HERE, "Input adapter did not publish a snapshot");
                    observe_input(completed_poll);
                }

                selected_window = select_window();
                {
                    std::lock_guard lock(scheduler_->mutex);
                    // Transfer a completed poll with its coherent window selection.
                    // Unchanged polls still consume capacity.
                    if (completed_poll && !presentation) {
                        handoff.backlog.complete(std::move(completed_poll), ::CE::Input::ObservationClock::now());
                        diagnostics_.peak_polls = std::max<std::uint64_t>(diagnostics_.peak_polls, handoff.backlog.completed_polls());
                    }
                    handoff.window = selected_window;
                }
                if (presentation) {
                    if (completed_poll)
                        presentation->append(std::move(completed_poll), ::CE::Input::ObservationClock::now());
                    if (presentation->update_due(::CE::Input::ObservationClock::now())) {
                        phase_ = "presentation_update";
                        auto updated_ui = presentation->update(game_, selected_window, stop_source_);
                        ++diagnostics_.presentation_updates;
                        {
                            std::lock_guard lock(scheduler_->mutex);
                            gameplay->append(updated_ui.polls, updated_ui.admitted);
                            diagnostics_.input_resets = gameplay->resets();
                            diagnostics_.input_overflows = gameplay->overflows();
                            diagnostics_.peak_polls = std::max<std::uint64_t>(diagnostics_.peak_polls, gameplay->size());
                        }
                        scheduler_->wake.notify_all();
                    }
                }
                if (stop_source_.stop_requested())
                    break;

                // Superseded frames still hold asset handles. Only this thread
                // may recycle them, while the graphics context is current.
                for (auto& slot : slots) {
                    {
                        std::lock_guard lock(scheduler_->mutex);
                        if (slot.state != SlotState::Retired)
                            continue;
                        slot.state = SlotState::Recycling;
                    }
                    slot.frame.recycle();
                    {
                        std::lock_guard lock(scheduler_->mutex);
                        slot.state = SlotState::Free;
                    }
                }

                const auto requested_pacing = settings_.snapshot();
                if (requested_pacing.frame_pacing_revision != frame_pacing_revision) {
                    pacing = FramePacer(requested_pacing.frame_pacing);
                    frame_pacing_revision = requested_pacing.frame_pacing_revision;
                }
                std::optional<std::size_t> ready;
                {
                    std::lock_guard lock(scheduler_->mutex);
                    // Retain the newest publication until rendering is eligible;
                    // its mere presence must not turn a capped wait into a spin.
                    if (pacing.due(FramePacer::Clock::now()))
                        ready = std::exchange(handoff.ready, std::nullopt);
                    if (ready)
                        slots[*ready].state = SlotState::Rendering;
                }
                if (ready) {
                    if (current_frame) {
                        slots[*current_frame].frame.recycle();
                        std::lock_guard lock(scheduler_->mutex);
                        slots[*current_frame].state = SlotState::Free;
                    }
                    current_frame = ready;
                }
                if ((current_frame || (presentation && presentation->prepared)) && pacing.due(FramePacer::Clock::now()) &&
                    window_selection_current(selected_window) && selected_window.framebuffer_size.width > 0 &&
                    selected_window.framebuffer_size.height > 0) {
                    phase_ = "render_present";
                    pacing.frame_started(FramePacer::Clock::now());
                    if (presentation)
                        presentation->render(renderer, engine_.surface(), current_frame ? &slots[*current_frame].frame : nullptr);
                    else {
                        renderer.clear();
                        renderer.render(slots[*current_frame].frame);
                        engine_.surface().present();
                    }
                    ++diagnostics_.rendered;
                    if (presentation) {
                        phase_ = "presentation_feedback";
                        game_.presentation_feedback(presentation->feedback);
                    }
                }
                // Retirement must progress even before the first frame, while
                // input capacity is full, or while a slow update produces no frame.
                phase_ = "platform_maintenance";
                Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::Running);

                std::unique_lock lock(scheduler_->mutex);
                const auto poll_deadline = presentation ? presentation->next_poll() : handoff.backlog.next_poll_at();
                const auto now = FramePacer::Clock::now();
                const auto render_deadline =
                    (current_frame || handoff.ready || (presentation && presentation->prepared)) && !pacing.due(now)
                        ? pacing.next_frame_at()
                        : FramePacer::Clock::time_point::max();
                const auto presentation_deadline = presentation ? presentation->next_update() : FramePacer::Clock::time_point::max();
                const auto deadline =
                    std::min({poll_deadline, render_deadline, presentation_deadline, now + resource_maintenance_interval});
                scheduler_->wake.wait_until(lock, deadline, [&] {
                    if (stop_source_.stop_requested() || handoff.worker_done ||
                        settings_.snapshot().frame_pacing_revision != frame_pacing_revision ||
                        (handoff.ready && pacing.due(FramePacer::Clock::now())) || engine_.platform_dispatcher().has_pending() ||
                        shutdown_->has_pending())
                        return true;
                    // Consumption can reopen capacity before spacing has elapsed.
                    // Recompute the deadline instead of waiting on the old full batch.
                    if (!presentation && handoff.backlog.next_poll_at() != poll_deadline)
                        return true;
                    for (const auto& slot : slots)
                        if (slot.state == SlotState::Retired)
                            return true;
                    return false;
                });
            }
        } catch (...) {
            failure = std::current_exception();
        }

        std::exception_ptr early_worker_failure;
        const char* early_worker_phase;
        {
            std::lock_guard lock(scheduler_->mutex);
            early_worker_failure = handoff.worker_failure;
            early_worker_phase = handoff.worker_phase;
        }
        preserve_failure(failure, early_worker_phase, early_worker_failure);
        publish_shutdown_starting(failure);
        const auto finish = [this, &failure](const char* phase, auto&& operation) {
            try {
                operation();
            } catch (...) {
                preserve_failure(failure, phase, std::current_exception());
            }
        };
        finish("close worker submissions", [this] { engine_.close_worker_submissions(); });
        if (worker.joinable()) {
            // A finishing simulation callback may depend on platform completion.
            // Wait on published completion while still servicing that owner.
            while (true) {
                {
                    std::lock_guard lock(scheduler_->mutex);
                    if (handoff.worker_done)
                        break;
                }
                pump_shutdown_requests(failure);
                std::unique_lock lock(scheduler_->mutex);
                scheduler_->wake.wait_for(lock, std::chrono::milliseconds{1}, [&] {
                    return handoff.worker_done || engine_.platform_dispatcher().has_pending();
                });
            }
            worker.join();
        }
        std::exception_ptr worker_failure;
        const char* worker_phase;
        {
            std::lock_guard lock(scheduler_->mutex);
            worker_failure = handoff.worker_failure;
            worker_phase = handoff.worker_phase;
        }
        if (worker_failure != early_worker_failure)
            preserve_failure(failure, worker_phase, std::move(worker_failure));
        {
            std::lock_guard lock(scheduler_->mutex);
            initialized_.simulation_owner = handoff.simulation_bound;
            initialized_.game = handoff.simulation_ready;
        }
        // Also handles initialization/thread-start failure before owner binding.
        finish("close simulation dispatcher", [this] { simulation_dispatcher_.close(); });
        if (game_started)
            finish("game quiesce", [this] { game_.quiesce(); });
        publish_quiescing();
        finish_worker_shutdown(failure);
        finish("pending native window callback", [this] { engine_.window().check_native_failure(); });
        finish("close platform dispatcher", [this] { engine_.platform_dispatcher().close(); });
        for (auto& slot : slots)
            finish("recycle frame", [&slot] { slot.frame.recycle(); });
        if (presentation)
            finish("recycle presentation frame", [&] { presentation->frame.recycle(); });
        if (game_started)
            finish("game platform deinit", [this] { game_.deinit_platform(); });
        finish("final platform maintenance", [this] {
            Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::FinalCollection);
        });
        if (renderer_ready_)
            finish("renderer maintenance", [&renderer] { renderer.maintain_resources(); });
        if (input_started)
            finish("input deinitialize", [&input] { input.deinitialize(); });
        viewport_binding.reset();
        maintenance_binding_.reset();
        if (renderer_started)
            finish("renderer deinitialize", [&renderer] { renderer.deinitialize(); });
        renderer_ready_ = false;
        if (failure)
            std::rethrow_exception(failure);
    }

    void GameRuntime::stop() {
        shutdown_->force(ShutdownCause::StopRequested);
        try {
            lifecycle_.request_stop();
        } catch (...) {
            CE::Diagnostics::report_failure("runtime stop observation", std::current_exception());
        }
        (void)stop_source_.request_stop();
    }

    void GameRuntime::finish_unstarted_session() {
        std::exception_ptr failure;
        publish_shutdown_starting({});
        const auto finish = [this, &failure](const char* phase, auto&& operation) {
            try {
                operation();
            } catch (...) {
                preserve_failure(failure, phase, std::current_exception());
            }
        };
        finish("close worker submissions", [this] { engine_.close_worker_submissions(); });
        finish("close simulation dispatcher", [this] { simulation_dispatcher_.close(); });
        publish_quiescing();
        finish("close platform dispatcher", [this] { engine_.platform_dispatcher().close(); });
        // Neither mailbox has opened, so no accepted platform continuation can
        // require pumping; queued CPU jobs observe closed targets and settle.
        finish("finish workers", [this] { engine_.finish_workers(); });
        finish("final platform maintenance", [this] {
            Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::FinalCollection);
        });
        if (failure)
            std::rethrow_exception(failure);
    }

    void GameRuntime::pump_shutdown_requests(std::exception_ptr& failure, const bool bounded_dispatch) {
        try {
            if (bounded_dispatch)
                engine_.platform_dispatcher().drain(engine_, 1);
            else
                engine_.platform_dispatcher().drain(engine_);
        } catch (...) {
            preserve_failure(failure, "shutdown platform dispatch", std::current_exception());
            // If dispatch itself fails, cancel rather than strand futures which
            // a worker is waiting for. Preserve the first failure during cleanup.
            try {
                engine_.platform_dispatcher().close();
            } catch (...) {
                preserve_failure(failure, "shutdown platform cancellation", std::current_exception());
            }
        }
        // Maintenance failure is separate from dispatcher failure: keep servicing
        // accepted CPU-to-platform completions while retaining the original error.
        try {
            Detail::RuntimeServicesAccess::maintenance(engine_.services_, MaintenanceReason::ShutdownDrain);
        } catch (...) {
            preserve_failure(failure, "shutdown service maintenance", std::current_exception());
        }
        // Installation failure must not remove the direct cleanup guard.
        if (renderer_ready_ && !maintenance_binding_.attached()) {
            try {
                engine_.renderer().maintain_resources();
            } catch (...) {
                preserve_failure(failure, "shutdown renderer maintenance", std::current_exception());
            }
        }
    }

    void GameRuntime::finish_worker_shutdown(std::exception_ptr& failure) {
        while (!engine_.workers_idle()) {
            pump_shutdown_requests(failure);
            std::unique_lock lock(scheduler_->mutex);
            // Worker accounting has no borrowed runtime wake callback. A bounded
            // wait observes completion while platform posts wake immediately.
            scheduler_->wake.wait_for(lock, std::chrono::milliseconds{1}, [this] { return engine_.platform_dispatcher().has_pending(); });
        }
        try {
            engine_.finish_workers();
        } catch (...) {
            preserve_failure(failure, "finish workers", std::current_exception());
        }
    }
}
