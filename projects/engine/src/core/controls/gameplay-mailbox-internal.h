#pragma once

#include <cheryl/export.h>
#include <core/controls/poll-snapshot.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace CE::Input::Detail {
    /** Owner-synchronized, presentation-first gameplay delivery. UI has already
     * consumed input before admitting it here. Cancellation is explicit and
     * quarantine prevents held controls becoming a fresh press on recovery.
     */
    class CE_API GameplayMailbox final {
        using Action = std::pair<Actions::ContextId, std::uint32_t>;
        using Control = std::tuple<DeviceId, DeviceKind, ControlId>;
        std::size_t poll_capacity_;
        std::size_t record_capacity_;
        bool quarantine_absolute_axes_;
        std::size_t record_count_ = 0;
        std::vector<std::shared_ptr<const PollSnapshot>> polls_;
        std::shared_ptr<const Actions::Snapshot> reset_baseline_;
        std::shared_ptr<const Actions::Snapshot> latest_physical_;
        std::set<Action> quarantined_actions_;
        std::set<Action> quarantined_axes_;
        std::set<Control> held_controls_;
        std::set<Control> quarantined_controls_;
        std::uint64_t epoch_ = 0;
        std::uint64_t pending_epoch_ = 0;
        std::uint64_t overflows_ = 0;
        bool admitted_ = true;

        static Control control(const Events::Record&, const Events::Button&);
        void observe(const PollSnapshot&);
        void quarantine(const Actions::Snapshot&);
        void cancel(const Actions::Snapshot&);
        std::shared_ptr<const Actions::Snapshot>
        filter_state(const Actions::Snapshot&, Actions::ContextId context = 0, bool raw_rearmed = false);

    public:
        struct Batch {
            std::vector<std::shared_ptr<const PollSnapshot>> polls;
            std::shared_ptr<const Actions::Snapshot> reset_baseline;
            std::uint64_t reset_epoch = 0;
        };
        GameplayMailbox(std::size_t poll_capacity, std::size_t record_capacity, bool quarantine_absolute_axes = false);
        void append(const std::vector<std::shared_ptr<const PollSnapshot>>&, bool admitted);
        [[nodiscard]] Batch consume();
        [[nodiscard]] std::size_t size() const noexcept { return polls_.size(); }
        [[nodiscard]] std::uint64_t overflows() const noexcept { return overflows_; }
        [[nodiscard]] std::uint64_t resets() const noexcept { return epoch_; }
    };
}
