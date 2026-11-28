#pragma once

#include <cheryl/export.h>
#include "byte-pool.h"

#include <cstddef>
#include <memory>
#include <memory_resource>

namespace CE::Memory {
    // Serialized, operation-owned PMR upstream. Coarse allocations lease exact
    // byte ranges from the selected engine pool; small allocations should use a
    // monotonic or pool resource above this one. Equality is resource identity,
    // even when two resources select the same byte pool. Consumers must finish
    // before destruction, which returns any outstanding ranges.
    class CE_TYPE_API ByteResource final : public std::pmr::memory_resource {
        struct State;
        std::unique_ptr<State> state_;

        CE_API void* do_allocate(std::size_t bytes, std::size_t alignment) override;
        CE_API void do_deallocate(void* pointer, std::size_t bytes, std::size_t alignment) override;
        CE_API bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

    public:
        CE_API explicit ByteResource(const BytePool& pool = BytePool{});
        CE_API ~ByteResource() override;
        ByteResource(const ByteResource&) = delete;
        ByteResource& operator=(const ByteResource&) = delete;
    };

    // Temporary containers and borrowed views must die before this scope. The
    // initial size is a slab growth hint, not a residency limit. A supplied buffer
    // remains borrowed through destruction. The engine binary must stay loaded.
    class ScratchArena final {
        ByteResource upstream_;
        std::pmr::monotonic_buffer_resource resource_;

    public:
        explicit ScratchArena(std::size_t initial_bytes = 64 * 1024, const BytePool& pool = BytePool{})
            : upstream_(pool), resource_(initial_bytes, &upstream_) {}
        ScratchArena(void* buffer, std::size_t bytes, const BytePool& pool = BytePool{})
            : upstream_(pool), resource_(buffer, bytes, &upstream_) {}
        ScratchArena(const ScratchArena&) = delete;
        ScratchArena& operator=(const ScratchArena&) = delete;

        [[nodiscard]] std::pmr::memory_resource* resource() noexcept { return &resource_; }
        // Growing coarse buffers can return superseded allocations immediately.
        [[nodiscard]] std::pmr::memory_resource* recyclable_resource() noexcept { return &upstream_; }
    };
}
