#include "gameplay-mailbox-internal.h"

#include <internals/exceptions.h>

#include <limits>
#include <utility>

namespace CE::Input::Detail {
    GameplayMailbox::GameplayMailbox(
        const std::size_t poll_capacity,
        const std::size_t record_capacity,
        const bool quarantine_absolute_axes
    )
    : poll_capacity_(poll_capacity), record_capacity_(record_capacity), quarantine_absolute_axes_(quarantine_absolute_axes) {
        if (!poll_capacity || !record_capacity)
            throw Exceptions::invalid_args(CE_HERE, "Presentation gameplay capacities must be positive");
    }

    GameplayMailbox::Control GameplayMailbox::control(const Events::Record& record, const Events::Button& button) {
        return {record.device, record.device_kind, button.button};
    }

    void GameplayMailbox::observe(const PollSnapshot& poll) {
        for (const auto& record : poll.records) {
            if (const auto* button = std::get_if<Events::Button>(&record.data)) {
                const auto identity = control(record, *button);
                if (button->phase != Events::ButtonPhase::Release)
                    held_controls_.insert(identity);
                else if (button->phase == Events::ButtonPhase::Release)
                    held_controls_.erase(identity);
            }
        }
    }

    void GameplayMailbox::quarantine(const Actions::Snapshot& physical) {
        const auto apply = [&](const Actions::Snapshot& state, Actions::ContextId context) {
            for (const auto& [id, button] : state.buttons_)
                if (button.current)
                    quarantined_actions_.insert({context, id.value});
            if (quarantine_absolute_axes_)
                for (const auto& [id, axis] : state.axes_)
                    if (axis.kind == AxisKind::Absolute && axis.current != 0)
                        quarantined_axes_.insert({context, id.value});
        };
        apply(physical, 0);
        for (const auto& [context, state] : physical.contexts_)
            apply(*state, context);
    }

    void GameplayMailbox::cancel(const Actions::Snapshot& physical) {
        if (epoch_ == std::numeric_limits<std::uint64_t>::max())
            throw Exceptions::failed_operation(CE_HERE, "Presentation input cancellation identity exhausted");
        pending_epoch_ = ++epoch_;
        quarantined_controls_.insert(held_controls_.begin(), held_controls_.end());
        quarantine(physical);
        auto neutral = std::make_shared<Actions::Snapshot>();
        neutral->poll_ = physical.poll_;
        neutral->observed_at_ = physical.observed_at_;
        reset_baseline_ = std::move(neutral);
        polls_.clear();
        record_count_ = 0;
    }

    std::shared_ptr<const Actions::Snapshot>
    GameplayMailbox::filter_state(const Actions::Snapshot& physical, const Actions::ContextId context, const bool raw_rearmed) {
        auto state = std::make_shared<Actions::Snapshot>(physical);
        for (auto& [id, button] : state->buttons_) {
            const auto key = Action{context, id.value};
            // Focus routing can manufacture a semantic release/press while a
            // physical key stays down. Until every captured raw control has
            // actually released, conservatively gate newly active actions too.
            const bool raw_blocked = !quarantined_controls_.empty();
            if (raw_blocked && button.current)
                quarantined_actions_.insert(key);
            if (quarantined_actions_.contains(key)) {
                if (raw_rearmed && !raw_blocked) {
                    quarantined_actions_.erase(key);
                    if (button.current) {
                        // A release followed by a fresh press in this same
                        // poll re-arms the action. Retire the old hold and any
                        // mapper re-enable press preceding its actual release.
                        if (button.release_count) {
                            --button.release_count;
                            if (!button.previous && button.press_count)
                                --button.press_count;
                            if (!button.completed_holds.empty())
                                button.completed_holds.erase(button.completed_holds.begin());
                        }
                        button.previous = false;
                        button.pressed_this_poll = button.press_count != 0;
                        button.released_this_poll = button.release_count != 0;
                    } else
                        button = {};
                } else {
                    if (!raw_blocked && !button.current)
                        quarantined_actions_.erase(key);
                    button = {};
                }
            }
        }
        for (auto& [id, axis] : state->axes_) {
            const auto key = Action{context, id.value};
            if (quarantined_axes_.contains(key)) {
                if (quarantined_controls_.empty() && axis.current == 0)
                    quarantined_axes_.erase(key);
                axis.current = axis.previous = 0;
            }
        }
        for (auto& [nested_context, nested] : state->contexts_)
            nested = filter_state(*nested, nested_context, raw_rearmed);
        return state;
    }

    void GameplayMailbox::append(const std::vector<std::shared_ptr<const PollSnapshot>>& polls, const bool admitted) {
        if (polls.empty()) {
            // An admission transition without a new poll still cancels the last
            // queued input; subsequent polls supply physical quarantine state.
            if (!admitted && admitted_ && latest_physical_)
                cancel(*latest_physical_);
            admitted_ = admitted;
            return;
        }
        const auto previous_physical = latest_physical_;
        latest_physical_ = polls.back()->state;
        if (!admitted) {
            if (admitted_) {
                if (previous_physical)
                    quarantine(*previous_physical);
                quarantined_controls_.insert(held_controls_.begin(), held_controls_.end());
            }
            for (const auto& poll : polls) {
                observe(*poll);
                for (const auto& record : poll->records)
                    if (const auto* button = std::get_if<Events::Button>(&record.data);
                        button && button->phase == Events::ButtonPhase::Release)
                        quarantined_controls_.erase(control(record, *button));
                quarantined_controls_.insert(held_controls_.begin(), held_controls_.end());
                // Only physical release retires a raw guard. Without Events
                // capture, semantic neutral state remains the fallback.
                static_cast<void>(filter_state(*poll->state));
            }
            if (admitted_)
                cancel(*polls.back()->state);
            else
                quarantine(*polls.back()->state);
            admitted_ = false;
            return;
        }
        admitted_ = true;
        for (const auto& poll : polls) {
            observe(*poll);
            auto filtered = std::make_shared<PollSnapshot>();
            const bool had_raw_quarantine = !quarantined_controls_.empty();
            for (const auto& record : poll->records) {
                bool quarantined = false;
                if (const auto* button = std::get_if<Events::Button>(&record.data)) {
                    const auto key = control(record, *button);
                    quarantined = quarantined_controls_.contains(key);
                    if (button->phase == Events::ButtonPhase::Release)
                        quarantined_controls_.erase(key);
                }
                if (!quarantined && record.to_gameplay && !record.ui_consumed && !record.is_text())
                    filtered->records.push_back(record);
            }
            filtered->state = filter_state(*poll->state, 0, had_raw_quarantine && quarantined_controls_.empty());
            if (polls_.size() >= poll_capacity_ || filtered->records.size() > record_capacity_ - record_count_) {
                ++overflows_;
                cancel(*poll->state);
                continue;
            }
            record_count_ += filtered->records.size();
            polls_.push_back(std::move(filtered));
        }
    }

    GameplayMailbox::Batch GameplayMailbox::consume() {
        record_count_ = 0;
        return {std::exchange(polls_, {}), std::exchange(reset_baseline_, {}), std::exchange(pending_epoch_, 0)};
    }
}
