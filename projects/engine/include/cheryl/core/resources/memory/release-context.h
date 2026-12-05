#pragma once
#include "typedefs.h"
#include <internals/celog.h>
#include <internals/compile-time-logging.hpp>
#include <internals/failure-reporting.h>

#include <exception>

namespace CE::Memory {
    /** Retains the originating byte domain for final releases independently of a Manager facade.
     * Growth policy only affects checkout, never the captured pool identity.
     * Handles capture this context before the facade can be destroyed. Returning
     * storage never dereferences that facade or performs a singleton lookup.
     * Returns validate and commit under the shared domain's transaction locks.
     */
    struct CE_TYPE_API ByteReleaseContext final : AbstractBlockManager<void> {
        CE_API ByteReleaseContext();
        CE_API explicit ByteReleaseContext(std::shared_ptr<Detail::BlockDomainState<void>> state);
        CE_API ~ByteReleaseContext() override;
        CE_API void return_chunk(const ::CE::Memory::HeapBlock& returned);

        // Internal final owners return a known live range. Invalid bookkeeping or
        // allocation failure terminates instead of escaping a shared_ptr deleter.
        CE_API void release_owned(const ::CE::Memory::HeapBlock& returned) noexcept;
    };

    namespace Detail {
        [[nodiscard]] CE_API std::shared_ptr<ByteReleaseContext>
        make_byte_release_context(std::shared_ptr<BlockDomainState<void>> state);
        [[nodiscard]] CE_API HeapBlock allocate_byte_backing(std::size_t length, std::align_val_t alignment);
    }
}

/**
 * @fn void CE::Memory::ByteReleaseContext::return_chunk(const CE::Memory::HeapBlock& returned)
 * @brief Return a complete checked-out byte range under shared-domain transaction locks.
 * @param returned Exact current range, with valid backing owner/head/length metadata.
 * Unknown/already-pooled/invalid ranges throw failed_operation after unlocked diagnostics. No objects are destroyed by this byte operation; backing ownership remains pooled until culling releases it.
 */

/**
 * @fn void CE::Memory::ByteReleaseContext::release_owned(const CE::Memory::HeapBlock& returned) noexcept
 * @brief Final-owner return independent of a Manager facade or singleton lookup.
 * @param returned Known valid checked-out byte range, returned exactly once after all users stop.
 * Invalid bookkeeping or allocation/locking failure is reported and terminates instead of escaping a shared_ptr deleter. Never use this to hide recoverable arbitrary-pointer validation.
 * @see [CPU memory lifetime](cheryl-guide:resources/resource-lifetime)
 */
