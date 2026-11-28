#pragma once

/** @file
 * @brief Standard-container adapter for the shared CE byte domain.
 * @see [CPU memory lifetime](cheryl-guide:resources/resource-lifetime)
 */
#include <core/resources/memory/mem-mgr.h>
#include "allocator-count.hpp"

namespace CE::Memory::Allocators {
    /** Raw byte storage with ordinary, untracked object construction.
     * Exact requests add no growth; reusable storage may be larger.
     * All T specializations using the same byte pool share bookkeeping, so storage
     * returns are interchangeable within that pool. Copies and rebinds retain any
     * captured checkout facade, which may outlive the caller that supplied it.
     * @tparam T Complete non-void object type, including scalar types.
     */
    template <class T> struct DefaultAllocator {
    private:
        template <class> friend struct DefaultAllocator;
        using retained_manager_type = ::CE::Memory::Manager<2.0, 4096>;
        std::shared_ptr<retained_manager_type> manager_;

        static std::shared_ptr<retained_manager_type> default_manager() {
            static const auto manager = std::allocate_shared<retained_manager_type>(
                ::CE::Memory::Detail::ControlAllocator<retained_manager_type>{});
            return manager;
        }

    public:
        using value_type = T;                                           ///< Object type; allocation counts T slots.
        using manager_type = ::CE::Memory::Manager<2.0, 4096>;          ///< Existing byte service; lengths remain bytes.
        using MM = manager_type;                                        ///< Established manager spelling.
        using is_always_equal = std::false_type;                        ///< Explicit managers may select independent byte pools.
        using propagate_on_container_copy_assignment = std::false_type; ///< Preserve the established copy policy.
        using propagate_on_container_move_assignment = std::true_type;  ///< Transfer the allocator with storage.
        using propagate_on_container_swap = std::true_type;             ///< Swap allocators with storage.
        template <class U> struct rebind {
            using other = DefaultAllocator<U>;
        };

        DefaultAllocator() noexcept = default;
        explicit DefaultAllocator(std::shared_ptr<manager_type> manager)
        : manager_(std::move(manager)) {
            if (!manager_)
                throw ::CE::Exceptions::bad_request(CE_HERE, "DefaultAllocator requires a retained byte manager.");
        }
        // Copying on move keeps moved-from allocators usable for new growth.
        DefaultAllocator(const DefaultAllocator&) noexcept = default;
        DefaultAllocator& operator=(const DefaultAllocator&) noexcept = default;
        template <class U> DefaultAllocator(const DefaultAllocator<U>& other) noexcept
        : manager_(other.manager_) {}
        [[nodiscard]] DefaultAllocator select_on_container_copy_construction() const { return *this; }
        [[nodiscard]] std::size_t max_size() const noexcept { return Detail::allocator_max_count<T>(); }

        /** Positive checked slot count; zero/unaddressable products throw bad_request before checkout.
         * Alignment is at least alignof(T); allocation/service exceptions propagate.
         */
        [[nodiscard]] T* allocate(std::size_t count) {
            Detail::check_allocator_count<T>(count);
            if (!manager_)
                manager_ = default_manager();
            auto block = manager_->checkout_chunk(sizeof(T) * count, alignof(T), ::CE::Memory::exact);
            return static_cast<T*>(block.head.get());
        }
        /** End all lifetimes first. Return the entire granted byte section; count is ignored.
         * Null/unknown/already-pooled pointers follow Manager::return_ptr's no-op policy.
         */
        void deallocate(T* pointer, std::size_t /*count*/) noexcept {
            if (!pointer)
                return;
            try {
                if (manager_)
                    manager_->return_ptr(pointer);
                else
                    ::CE::Memory::BlockTransactions<void>::return_range(
                        ::CE::Memory::BlockManagement<void>::shared_state(), pointer, std::nullopt);
            } catch (...) {
                ::CE::Diagnostics::report_failure("allocator byte return", std::current_exception());
                std::terminate();
            }
        }
        template <class U, class... Args> void construct(U* pointer, Args&&... args) {
            std::construct_at(pointer, std::forward<Args>(args)...);
        }
        template <class U> void destroy(U* pointer) { std::destroy_at(pointer); }
        template <class U> bool operator==(const DefaultAllocator<U>& other) const noexcept {
            // A lazy allocator selects the default pool without constructing its
            // manager. Equality must not allocate or initialize that service.
            if (!manager_)
                return !other.manager_ || other.manager_->uses_default_pool();
            if (!other.manager_)
                return manager_->uses_default_pool();
            return manager_->diagnostic_id() == other.manager_->diagnostic_id();
        }
    };
}
