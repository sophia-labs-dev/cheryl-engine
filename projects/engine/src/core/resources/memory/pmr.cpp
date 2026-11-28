#include <cheryl/core/resources/memory/pmr.h>
#include <cheryl/core/resources/memory/mem-mgr.h>

#include <algorithm>
#include <exception>
#include <mutex>
#include <vector>

namespace CE::Memory {
    struct ByteResource::State {
        ExactManager manager;
        std::shared_ptr<ByteReleaseContext> release;
        std::vector<HeapBlock> blocks;
        std::mutex mutex;

        explicit State(const BytePool& pool) : manager(pool), release(manager.release_context()) {}
        ~State() {
            for (const auto& block : blocks)
                release->release_owned(block);
        }
    };

    ByteResource::ByteResource(const BytePool& pool) : state_(std::make_unique<State>(pool)) {}
    ByteResource::~ByteResource() = default;

    void* ByteResource::do_allocate(std::size_t bytes, std::size_t alignment) {
        const std::lock_guard lock(state_->mutex);
        auto block = state_->manager.checkout_chunk(std::max(bytes, std::size_t{1}), alignment);
        auto* pointer = block.head.get();
        try { state_->blocks.push_back(block); }
        catch (...) { state_->release->release_owned(block); throw; }
        return pointer;
    }

    void ByteResource::do_deallocate(void* pointer, std::size_t, std::size_t) {
        const std::lock_guard lock(state_->mutex);
        const auto found = std::ranges::find_if(state_->blocks, [pointer](const auto& block) {
            return block.head.get() == pointer;
        });
        if (found == state_->blocks.end())
            std::terminate(); // Foreign/double returns violate memory_resource's precondition.
        state_->release->release_owned(*found);
        state_->blocks.erase(found);
    }

    bool ByteResource::do_is_equal(const std::pmr::memory_resource& other) const noexcept {
        return this == &other;
    }
}
