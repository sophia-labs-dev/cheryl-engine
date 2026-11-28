#pragma once

#include <cheryl/export.h>
#include <cheryl/assets/resources/decoded-image.h>

#include <memory>

namespace CE::Rendering::Resources {
    struct Provider;
}

namespace CE::Assets::Images {
    // Reuses uploads of immutable shared CPU generations in one provider domain
    // and on its constructing owner thread. Copies share the same cache. Weak
    // keys/values pin neither CPU pixels nor GPU images; returned handles and
    // retained frames own residency. Native use still requires the live backend.
    class ImageUploadCache {
        struct State;
        std::shared_ptr<State> state_;

    public:
        CE_API explicit ImageUploadCache(const CE::Rendering::Resources::Provider& provider);
        // Checks both provider identity and the calling thread without native work.
        [[nodiscard]] CE_API bool matches(const CE::Rendering::Resources::Provider& provider) const noexcept;
        // Owner-only upload/reuse. Null/malformed generations reject; failed upload
        // or metadata validation publishes no entry. Pixels must stay immutable.
        [[nodiscard]] CE_API std::shared_ptr<CE::Rendering::Resources::Image>
        upload(CE::Rendering::Resources::Provider& provider, const std::shared_ptr<const Decoded>& generation) const;
        // Drop weak bookkeeping on the original owner; retained resources survive.
        CE_API void clear() const;
    };
}
