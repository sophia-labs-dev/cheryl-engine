#pragma once
#include <cheryl/export.h>
#include <cstdint>
namespace ProcGen::CopyMetrics {
    // Cell-buffer payloads actually copied at instrumented constructors/call sites.
    // Excludes descriptor strings/domain vectors, reports and allocator metadata.
    extern CE_GENERATION_API thread_local std::uint64_t baseline_bytes, weather_bytes, soil_bytes;
}
