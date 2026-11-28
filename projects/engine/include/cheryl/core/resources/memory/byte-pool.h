#pragma once

#include "typedefs.h"

#include <cstdint>
#include <memory>
#include <utility>

namespace CE::Memory {
    /** Retained raw-byte pool identity, independent of a Manager's growth policy.
     * Default construction selects the Engine-owned shared domain across clients
     * of that Engine binary. create() selects a fresh independent domain.
     * Copies retain the same domain; managers and release contexts can outlive
     * this handle. Keep the owning Engine binary loaded until all users finish.
     * Pool bookkeeping is synchronized; user access to leased bytes is not.
     */
    class BytePool final {
        std::shared_ptr<Detail::BlockDomainState<void>> state_;
        bool default_pool_;
        template <double, std::int32_t> friend struct Manager;

        explicit BytePool(std::shared_ptr<Detail::BlockDomainState<void>> state)
        : state_(std::move(state)), default_pool_(false) {}

    public:
        BytePool() : state_(Detail::shared_byte_state()), default_pool_(true) {}
        BytePool(const BytePool&) = default;
        BytePool& operator=(const BytePool&) = default;
        /** Create an empty independent domain; allocation failures propagate. */
        [[nodiscard]] static BytePool create() { return BytePool(Detail::create_byte_state()); }
        /** Stable identity shared by copies and managers using this domain. */
        [[nodiscard]] CE::Diagnostics::DomainId diagnostic_id() const noexcept { return state_->domain; }
    };
}
