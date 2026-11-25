#pragma once

#include <cheryl/export.h>

#include <cheryl/living-world/host/image.h>
#include <magic/runtime.h>

namespace CE::LivingWorld::Detail {
    class CE_TYPE_API ContactView final : public ::Magic::Contact::WorldAdapter {
        const Image& image_;
        const ::Magic::Catalog& catalog_;

    public:
        CE_LIVING_WORLD_API ContactView(const Image& image, const ::Magic::Catalog& catalog) noexcept;
        CE_LIVING_WORLD_API const ::Magic::Catalog& catalog() const noexcept override;
        CE_LIVING_WORLD_API std::expected<::Magic::Contact::Facts, ::Magic::Contact::Error>
        inspect(::Magic::Contact::Request request) const override;
        CE_LIVING_WORLD_API std::expected<std::unique_ptr<::Magic::Contact::Candidate>, ::Magic::Contact::Error>
        candidate(const ::Magic::Contact::Change&) override;
        CE_LIVING_WORLD_API static ::Magic::Contact::Entity entity(EntityRef ref) noexcept;
    };
}
