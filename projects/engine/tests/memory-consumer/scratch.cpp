#include <cheryl/core/resources/memory/pmr.h>
#include <cheryl/core/resources/memory/mem-mgr.h>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <memory_resource>

namespace {
    struct alignas(256) Aligned {
        std::array<std::byte, 256> bytes{};
    };
    struct Interrupted {};
}

TEST(scratch_arena, default_domain) {
    CE::Memory::CachedManager observer;
    CE::Memory::ExactManager sibling;
    const auto before = observer.diagnostics();
    EXPECT_EQ(before.domain, sibling.diagnostics().domain);
    {
        CE::Memory::ScratchArena scratch;
        std::pmr::vector<Aligned> polygons(scratch.resource());
        polygons.resize(64);
        const auto during = observer.diagnostics();
        EXPECT_EQ(during.domain, before.domain);
        EXPECT_GT(during.total_bytes - during.available_bytes, before.total_bytes - before.available_bytes);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(polygons.data()) % alignof(Aligned), 0u);
    }
    const auto after = observer.diagnostics();
    EXPECT_EQ(after.total_bytes - after.available_bytes, before.total_bytes - before.available_bytes);
}

TEST(scratch_arena, reuse_and_unwind) {
    // Keep exact-address checks independent of ranges left by other cases, while
    // default_domain separately verifies the Engine-owned shared default pool.
    const auto pool = CE::Memory::BytePool::create();
    CE::Memory::CachedManager seed(pool);
    const auto block = seed.checkout_chunk(1024 * 1024, 4096, CE::Memory::exact);
    const auto start = reinterpret_cast<std::uintptr_t>(block.head.get());
    const auto end = start + block.length;
    seed.return_chunk(block);
    const auto before = seed.diagnostics();
    const auto backing_before = CE::Memory::Detail::backing_allocations.snapshot();
    for (bool interrupt : {false, true}) {
        bool interrupted = false;
        try {
            CE::Memory::ScratchArena scratch(64 * 1024, pool);
            std::pmr::vector<Aligned> polygons(scratch.resource());
            polygons.resize(64);
            std::pmr::vector<std::uint32_t> queue(scratch.resource());
            queue.resize(4096, 17);
            const auto address = reinterpret_cast<std::uintptr_t>(polygons.data());
            const auto during = seed.diagnostics();
            EXPECT_TRUE(address >= start && address + polygons.size() * sizeof(Aligned) <= end)
                << "Scratch did not lease the other facade's available block";
            EXPECT_EQ(address % alignof(Aligned), 0u) << "Scratch lost requested alignment";
            EXPECT_EQ(during.domain, before.domain);
            EXPECT_EQ(during.total_bytes, before.total_bytes);
            EXPECT_LT(during.available_bytes, before.available_bytes) << "Scratch did not check out bytes from the seeded domain";
            EXPECT_EQ(CE::Memory::Detail::backing_allocations.snapshot().calls, backing_before.calls)
                << "Scratch allocated new backing despite a compatible available block";
            if (interrupt)
                throw Interrupted{};
        } catch (const Interrupted&) {
            interrupted = true;
        }
        const auto after = seed.diagnostics();
        EXPECT_EQ(interrupted, interrupt) << "Interrupted lease did not unwind";
        EXPECT_EQ(after.total_bytes, before.total_bytes);
        EXPECT_EQ(after.available_bytes, before.available_bytes) << "Scratch did not return all leased bytes after scope exit";
    }
}

TEST(scratch_arena, recyclable_growth) {
    const auto pool = CE::Memory::BytePool::create();
    CE::Memory::CachedManager seed(pool);
    const auto block = seed.checkout_chunk(1024 * 1024, 4096, CE::Memory::exact);
    seed.return_chunk(block);
    const auto before = seed.diagnostics();
    const auto backing_before = CE::Memory::Detail::backing_allocations.snapshot();
    CE::Memory::ScratchArena scratch(64 * 1024, pool);
    {
        std::pmr::vector<Aligned> growing(scratch.recyclable_resource());
        growing.reserve(64);
        growing.reserve(128);
        const auto resized = seed.diagnostics();
        EXPECT_EQ(before.available_bytes - resized.available_bytes, growing.capacity() * sizeof(Aligned))
            << "Growing coarse scratch retained a superseded lease";
        EXPECT_EQ(CE::Memory::Detail::backing_allocations.snapshot().calls, backing_before.calls)
            << "Growing coarse scratch failed to reuse compatible backing";
    }
    EXPECT_EQ(seed.diagnostics().available_bytes, before.available_bytes)
        << "Coarse buffer destruction did not return its lease before arena teardown";
}

TEST(scratch_arena, inline_buffer) {
    const auto pool = CE::Memory::BytePool::create();
    CE::Memory::CachedManager seed(pool);
    const auto before = seed.diagnostics();
    const auto backing_before = CE::Memory::Detail::backing_allocations.snapshot();
    alignas(std::max_align_t) std::array<std::byte, 4096> buffer;
    CE::Memory::ScratchArena scratch(buffer.data(), buffer.size(), pool);
    std::pmr::vector<std::uint32_t> small(scratch.resource());
    small.resize(128, 23);
    const auto address = reinterpret_cast<std::uintptr_t>(small.data());
    const auto buffer_start = reinterpret_cast<std::uintptr_t>(buffer.data());
    EXPECT_TRUE(address >= buffer_start && address + small.size() * sizeof(std::uint32_t) <= buffer_start + buffer.size())
        << "Small scratch did not use its supplied inline buffer";
    EXPECT_EQ(seed.diagnostics().available_bytes, before.available_bytes);
    EXPECT_EQ(CE::Memory::Detail::backing_allocations.snapshot().calls, backing_before.calls)
        << "Stack-sized scratch unnecessarily leased engine backing";
}

TEST(byte_resource, independent_pool) {
    const auto independent = CE::Memory::BytePool::create();
    CE::Memory::ExactManager owner(independent);
    auto lease = owner.checkout_chunk(16384, 4096, CE::Memory::exact);
    owner.return_chunk(lease);
    const auto before = owner.diagnostics();
    {
        CE::Memory::ByteResource upstream(independent);
        CE::Memory::ByteResource other(independent);
        EXPECT_FALSE(upstream.is_equal(other)) << "Distinct PMR resources compared equal merely because their pools match";
        auto* aligned = upstream.allocate(256, 256);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(aligned) % 256, 0u) << "PMR upstream lost over-alignment";
        upstream.deallocate(aligned, 256, 256);
        auto* zero = upstream.allocate(0, 16);
        EXPECT_NE(zero, nullptr) << "Zero-byte PMR checkout did not supply an allocation";
        upstream.deallocate(zero, 0, 16);
        // The resource owns its outstanding leases through teardown.
        static_cast<void>(upstream.allocate(1024, 64));
        EXPECT_LT(owner.diagnostics().available_bytes, before.available_bytes) << "Explicit independent PMR resource used a different pool";
    }
    EXPECT_EQ(owner.diagnostics().available_bytes, before.available_bytes)
        << "PMR teardown did not return an outstanding independent lease";
}
