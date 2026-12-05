#include <core/resources/memory/release-context.h>

#include <bit>
#include <memory>
#include <utility>

namespace CE::Memory::Detail {
#if !defined(_WIN32) || defined(CE_ENGINE_STATIC)
    thread_local ThreadAllocationCounts thread_allocations;
#endif
    ThreadAllocationCounts& current_thread_allocations() noexcept {
#if defined(_WIN32) && !defined(CE_ENGINE_STATIC)
        static thread_local ThreadAllocationCounts counts;
        return counts;
#else
        return thread_allocations;
#endif
    }
    AllocationCounter backing_allocations, metadata_allocations, control_allocations;
    std::atomic<std::size_t> byte_checkout_calls{0}, byte_checkout_requested_bytes{0};

    std::shared_ptr<BlockDomainState<void>> create_byte_state() {
        return std::allocate_shared<BlockDomainState<void>>(ControlAllocator<BlockDomainState<void>>{});
    }

    std::shared_ptr<BlockDomainState<void>> shared_byte_state() {
        static const auto state = create_byte_state();
        return state;
    }

    std::shared_ptr<ByteReleaseContext> make_byte_release_context(std::shared_ptr<BlockDomainState<void>> state) {
        return std::allocate_shared<ByteReleaseContext>(ControlAllocator<ByteReleaseContext>{}, std::move(state));
    }

    HeapBlock allocate_byte_backing(std::size_t length, std::align_val_t alignment) {
        alignment = static_cast<std::align_val_t>(std::bit_ceil(static_cast<std::size_t>(alignment)));
        auto deleter = [alignment, length](void* pointer) {
            ::operator delete[](pointer, alignment);
            backing_allocations.released(length);
            ++current_thread_allocations().backing_frees;
        };
        auto* raw = ::operator new[](length, alignment);
        backing_allocations.acquired(length);
        ++current_thread_allocations().backing_calls;
        const auto pointer = std::shared_ptr<void>(raw, deleter, ControlAllocator<void>{});
        return {pointer, pointer, Pointers::calculate_alignment(pointer.get()), length};
    }
}

namespace CE::Memory {
    ByteReleaseContext::ByteReleaseContext() = default;

    ByteReleaseContext::ByteReleaseContext(std::shared_ptr<Detail::BlockDomainState<void>> state)
    : AbstractBlockManager<void>(std::move(state)) {
        if (!this->state_) {
            throw Exceptions::bad_request(CE_HERE, "A byte release context requires a pool state");
        }
    }

    ByteReleaseContext::~ByteReleaseContext() = default;

    void ByteReleaseContext::return_chunk(const HeapBlock& returned) {
        if (!BlockTransactions<void>::return_block(this->state_, returned)) {
            CE_LOG_CRITICAL(Logging::Categories::memory, "Cannot return Block. No such block exists. Block: {}", returned);
            throw Exceptions::failed_operation(CE_HERE, "Memory Manager was returned an unknown block");
        }
    }

    void ByteReleaseContext::release_owned(const HeapBlock& returned) noexcept {
        try {
            // Final returns must not enter the ordinary logger during teardown.
            if (!BlockTransactions<void>::return_block(this->state_, returned)) {
                throw Exceptions::failed_operation(CE_HERE, "Owned byte release found invalid bookkeeping");
            }
        } catch (...) {
            Diagnostics::report_failure("owned byte release", std::current_exception());
            std::terminate();
        }
    }
}
