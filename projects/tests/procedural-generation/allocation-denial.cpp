// Existing negative-test allocation override, isolated from optimized callers.
// Linked only into the three executables that already used this fixture.
#include "allocation-denial.h"
#include <cstdlib>
#include <new>

namespace ProcGenTestAllocation {
    thread_local bool denied = false;
    thread_local std::stop_source* stop_on_next_allocation = nullptr;
}
void* operator new(std::size_t size) {
    if (ProcGenTestAllocation::denied) throw std::bad_alloc();
    if (auto* stop = ProcGenTestAllocation::stop_on_next_allocation) {
        ProcGenTestAllocation::stop_on_next_allocation = nullptr;
        static_cast<void>(stop->request_stop());
    }
    if (void* pointer = std::malloc(size == 0 ? 1 : size)) return pointer;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
