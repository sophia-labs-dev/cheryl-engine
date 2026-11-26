#pragma once
#include <stop_token>
namespace ProcGenTestAllocation {
    extern thread_local bool denied;
    extern thread_local std::stop_source* stop_on_next_allocation;
}
