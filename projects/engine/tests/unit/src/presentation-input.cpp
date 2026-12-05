#include "core/controls/gameplay-mailbox-internal.h"

#include <core/controls/input-accumulator.h>
#include <core/controls/input-bindings.h>
#include <internals/exceptions.h>
#include <gtest/gtest.h>

#include <memory>
#include <utility>
#include <vector>

namespace {
    using CE::Input::Detail::GameplayMailbox;
    constexpr CE::Input::Actions::Id button{1};
    constexpr CE::Input::Actions::Id absolute_axis{2};
    constexpr CE::Input::Actions::Id relative_axis{3};

    struct Samples {
        CE::Input::Actions::Bindings bindings;
        std::uint64_t sequence = 0;

        Samples() {
            static_cast<void>(bindings.bind_button({1, 65}, button));
            static_cast<void>(bindings.bind_axis({1, 66}, absolute_axis));
            static_cast<void>(bindings.bind_axis({1, 67}, relative_axis, {.kind = CE::Input::AxisKind::Relative}));
        }

        std::shared_ptr<const CE::Input::PollSnapshot>
        poll(bool held, std::vector<CE::Input::Events::Payload> records = {}, float absolute = 0, float relative = 0) {
            bindings.on_button({1, 65}, held);
            bindings.on_axis({1, 66}, absolute);
            bindings.on_delta({1, 67}, relative);
            auto result = std::make_shared<CE::Input::PollSnapshot>();
            result->state = bindings.publish_actions();
            for (auto& record : records)
                result->records.push_back(
                    {++sequence, result->state->observed_at(), 1, CE::Input::DeviceKind::Keyboard, std::move(record)}
                );
            return result;
        }
    };
}

TEST(presentation_input, fifo_and_ui_filter) {
    Samples source;
    GameplayMailbox mailbox(3, 4);
    const auto press = source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}});
    const auto release =
        source.poll(false, {CE::Input::Events::Text{U'x'}, CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Release}});
    mailbox.append({press, release}, true);
    EXPECT_EQ(mailbox.size(), 2u);
    const auto batch = mailbox.consume();
    ASSERT_EQ(batch.polls.size(), 2u);
    EXPECT_EQ(batch.reset_epoch, 0u);
    EXPECT_FALSE(batch.reset_baseline);
    EXPECT_EQ(batch.polls[0]->state->poll(), press->state->poll());
    EXPECT_EQ(batch.polls[1]->state->poll(), release->state->poll());
    EXPECT_TRUE(batch.polls[0]->state->button(button).pressed());
    EXPECT_TRUE(batch.polls[1]->state->button(button).released());
    ASSERT_EQ(batch.polls[0]->records.size(), 1u);
    ASSERT_EQ(batch.polls[1]->records.size(), 1u);
    EXPECT_EQ(batch.polls[1]->records[0].sequence, release->records[1].sequence);
    EXPECT_EQ(release->records.size(), 2u); // UI/source handles remain unchanged.
    EXPECT_EQ(mailbox.size(), 0u);
    EXPECT_TRUE(mailbox.consume().polls.empty());
}

TEST(presentation_input, overflow_cancels) {
    for (const bool record_limit : {false, true}) {
        SCOPED_TRACE(record_limit);
        Samples source;
        GameplayMailbox mailbox(record_limit ? 8 : 2, record_limit ? 1 : 8);
        mailbox.append({source.poll(true)}, true);
        mailbox.append({source.poll(true)}, true);
        const auto overflow = source.poll(
            true, record_limit ? std::vector<CE::Input::Events::Payload>{CE::Input::Events::Pointer{1, 2}, CE::Input::Events::Pointer{3, 4}}
                               : std::vector<CE::Input::Events::Payload>{}
        );
        mailbox.append({overflow}, true);
        EXPECT_EQ(mailbox.overflows(), 1u);
        const auto batch = mailbox.consume();
        EXPECT_TRUE(batch.polls.empty());
        EXPECT_NE(batch.reset_epoch, 0u);
        ASSERT_TRUE(batch.reset_baseline);
        EXPECT_EQ(batch.reset_baseline->poll(), overflow->state->poll());
        EXPECT_FALSE(batch.reset_baseline->button(button).held());
        EXPECT_FALSE(batch.reset_baseline->button(button).pressed());
        EXPECT_TRUE(overflow->state->button(button).held());
        const auto empty = mailbox.consume();
        EXPECT_EQ(empty.reset_epoch, 0u);
        EXPECT_FALSE(empty.reset_baseline);
    }
}

TEST(presentation_input, capture_quarantines_held) {
    Samples source;
    GameplayMailbox mailbox(8, 16, true);
    mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}}, 0.75f)}, true);
    static_cast<void>(mailbox.consume());
    // Opening UI with no new poll still cancels a previously held gameplay control.
    mailbox.append({}, false);
    const auto cancelled = mailbox.consume();
    ASSERT_TRUE(cancelled.reset_baseline);
    EXPECT_NE(cancelled.reset_epoch, 0u);
    EXPECT_FALSE(cancelled.reset_baseline->button(button).held());
    EXPECT_FLOAT_EQ(cancelled.reset_baseline->axis(absolute_axis).current, 0);
    mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Repeat}}, 0.75f)}, false);
    EXPECT_EQ(mailbox.consume().reset_epoch, 0u); // Continued capture is one boundary.

    const auto held = source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Repeat}}, 0.75f, 3);
    mailbox.append({held}, true);
    const auto quarantined = mailbox.consume();
    ASSERT_EQ(quarantined.polls.size(), 1u);
    EXPECT_FALSE(quarantined.polls[0]->state->button(button).held());
    EXPECT_FALSE(quarantined.polls[0]->state->button(button).pressed());
    EXPECT_FLOAT_EQ(quarantined.polls[0]->state->axis(absolute_axis).current, 0);
    EXPECT_FLOAT_EQ(quarantined.polls[0]->state->axis(relative_axis).current, 3);
    EXPECT_TRUE(quarantined.polls[0]->records.empty());
    EXPECT_TRUE(held->state->button(button).held());
    EXPECT_EQ(held->records.size(), 1u);

    mailbox.append({source.poll(false, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Release}})}, true);
    const auto released = mailbox.consume();
    ASSERT_EQ(released.polls.size(), 1u);
    EXPECT_FALSE(released.polls[0]->state->button(button).pressed());
    EXPECT_TRUE(released.polls[0]->records.empty());
    mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}}, 0.5f)}, true);
    const auto fresh = mailbox.consume();
    ASSERT_EQ(fresh.polls.size(), 1u);
    EXPECT_TRUE(fresh.polls[0]->state->button(button).held());
    EXPECT_TRUE(fresh.polls[0]->state->button(button).pressed());
    EXPECT_FLOAT_EQ(fresh.polls[0]->state->axis(absolute_axis).current, 0.5f);
    ASSERT_EQ(fresh.polls[0]->records.size(), 1u);
    EXPECT_EQ(std::get<CE::Input::Events::Button>(fresh.polls[0]->records[0].data).phase, CE::Input::Events::ButtonPhase::Press);
}

TEST(presentation_input, pending_reset_preserves_fresh_relative) {
    Samples source;
    GameplayMailbox mailbox(8, 16);
    mailbox.append({source.poll(true)}, false);
    mailbox.append({source.poll(true, {}, 0, 6)}, true);
    const auto batch = mailbox.consume();
    EXPECT_NE(batch.reset_epoch, 0u);
    ASSERT_TRUE(batch.reset_baseline);
    EXPECT_FLOAT_EQ(batch.reset_baseline->axis(relative_axis).current, 0);
    ASSERT_EQ(batch.polls.size(), 1u);
    EXPECT_FLOAT_EQ(batch.polls[0]->state->axis(relative_axis).current, 6);
    // A cancellation may be consumed with later quarantined samples in one tick.
    CE::Input::Accumulator accumulator(batch.reset_baseline, batch.reset_baseline->observed_at());
    const auto input = accumulator.consume_polls(batch.polls.back()->state->observed_at(), batch.polls);
    EXPECT_FALSE(input.button(button).held());
    EXPECT_FALSE(input.button(button).pressed());
    EXPECT_FLOAT_EQ(input.axis(relative_axis).current, 6);
}

TEST(presentation_input, captured_release_allows_fresh_gesture) {
    Samples source;
    GameplayMailbox mailbox(8, 16, true);
    mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}}, 0.75f)}, true);
    static_cast<void>(mailbox.consume());
    mailbox.append({}, false);
    static_cast<void>(mailbox.consume());
    mailbox.append({source.poll(false, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Release}})}, false);
    EXPECT_TRUE(mailbox.consume().polls.empty());
    mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}}, 0.5f)}, true);
    const auto fresh = mailbox.consume();
    ASSERT_EQ(fresh.polls.size(), 1u);
    EXPECT_TRUE(fresh.polls[0]->state->button(button).held());
    EXPECT_TRUE(fresh.polls[0]->state->button(button).pressed());
    EXPECT_FLOAT_EQ(fresh.polls[0]->state->axis(absolute_axis).current, 0.5f);
    ASSERT_EQ(fresh.polls[0]->records.size(), 1u);
    EXPECT_EQ(std::get<CE::Input::Events::Button>(fresh.polls[0]->records[0].data).phase, CE::Input::Events::ButtonPhase::Press);
}

TEST(presentation_input, pointer_axes_resume_by_default) {
    Samples source;
    GameplayMailbox mailbox(8, 16);
    mailbox.append({source.poll(true, {}, 0.75f)}, false);
    static_cast<void>(mailbox.consume());
    mailbox.append({source.poll(true, {}, 0.75f)}, true);
    const auto batch = mailbox.consume();
    ASSERT_EQ(batch.polls.size(), 1u);
    EXPECT_FALSE(batch.polls[0]->state->button(button).held());
    EXPECT_FLOAT_EQ(batch.polls[0]->state->axis(absolute_axis).current, 0.75f);
}

TEST(presentation_input, focus_gate_does_not_release_physical_hold) {
    for (const bool initially_held : {false, true}) {
        SCOPED_TRACE(initially_held);
        Samples source;
        GameplayMailbox mailbox(8, 16);
        mailbox.append(
            {source.poll(
                initially_held,
                initially_held
                    ? std::vector<CE::Input::Events::Payload>{CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}}
                    : std::vector<CE::Input::Events::Payload>{}
            )},
            true
        );
        static_cast<void>(mailbox.consume());
        // Exclusive UI focus neutralizes semantic State without a physical key
        // release. A press first observed while focused needs the same protection.
        source.bindings.set_device_enabled(1, false);
        const auto captured = source.poll(
            true,
            {CE::Input::Events::Button{65, initially_held ? CE::Input::Events::ButtonPhase::Repeat : CE::Input::Events::ButtonPhase::Press}}
        );
        EXPECT_FALSE(captured->state->button(button).held());
        mailbox.append({captured}, false);
        const auto reset = mailbox.consume();
        EXPECT_NE(reset.reset_epoch, 0u);

        source.bindings.set_device_enabled(1, true);
        const auto held = source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Repeat}});
        EXPECT_TRUE(held->state->button(button).held());
        mailbox.append({held}, true);
        const auto quarantined = mailbox.consume();
        ASSERT_EQ(quarantined.polls.size(), 1u);
        EXPECT_FALSE(quarantined.polls[0]->state->button(button).held());
        EXPECT_FALSE(quarantined.polls[0]->state->button(button).pressed());
        EXPECT_TRUE(quarantined.polls[0]->records.empty());

        mailbox.append({source.poll(false, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Release}})}, true);
        static_cast<void>(mailbox.consume());
        mailbox.append({source.poll(true, {CE::Input::Events::Button{65, CE::Input::Events::ButtonPhase::Press}})}, true);
        const auto fresh = mailbox.consume();
        ASSERT_EQ(fresh.polls.size(), 1u);
        EXPECT_TRUE(fresh.polls[0]->state->button(button).pressed());
        EXPECT_TRUE(fresh.polls[0]->state->button(button).held());
        EXPECT_EQ(fresh.polls[0]->records.size(), 1u);
    }
}

TEST(presentation_input, rejects_zero_capacity) {
    EXPECT_THROW(static_cast<void>(GameplayMailbox(0, 1)), CE::Exceptions::invalid_args);
    EXPECT_THROW(static_cast<void>(GameplayMailbox(1, 0)), CE::Exceptions::invalid_args);
}
