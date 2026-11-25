#pragma once

#include <cheryl/export.h>

#include <cheryl/living-world/acquisition/observation.h>
#include <magic/runtime.h>

#include <expected>
#include <memory>

namespace CE::LivingWorld {
    class CE_TYPE_API Scene;
    class CE_TYPE_API Recovery;
    class CE_TYPE_API Host final {
    public:
        class Access {
            std::shared_ptr<const void> owner_;
            EntityRef principal_;
            friend class Host;
            friend class Recovery;
        public:
            Access() = default;
        };
        class Accepted {
            std::shared_ptr<const void> owner_;
            WorldScope scope_;
            std::uint64_t id_ = 0;
            friend class Host;
        public:
            Accepted() = default;
        };
        class CastQuote {
            std::shared_ptr<const void> owner_;
            HealBody body_;
            friend class Host;
        public:
            const HealBody& body() const noexcept { return body_; }
        };
        struct AcceptanceFailure {
            Error error = Error::InvalidBody;
            std::optional<::Magic::Diagnostic> diagnostic;
            bool unsupported = false;
        };

    private:
        ::Magic::Catalog catalog_;
        ::Magic::PlanHandle plan_;
        std::shared_ptr<const void> authority_;
        std::shared_ptr<const void> lineage_;
        std::unique_ptr<Detail::Image> image_;
        std::unique_ptr<Detail::Image> staging_;
        std::uint64_t issued_ = 0;
        std::optional<std::size_t> queued_;
        bool reserved_ = false;
        bool presenting_ = false;

        class Reservation {
            Host* host_ = nullptr;
            friend class Host;
            CE_LIVING_WORLD_API explicit Reservation(Host& host) noexcept;
        public:
            CE_LIVING_WORLD_API Reservation(Reservation&& other) noexcept;
            Reservation(const Reservation&) = delete;
            Reservation& operator=(const Reservation&) = delete;
            CE_LIVING_WORLD_API ~Reservation() noexcept;
            CE_LIVING_WORLD_API void finalize() noexcept;
        };
        friend class Scene;
        friend class Recovery;
        friend struct HostTestAccess;
        CE_LIVING_WORLD_API static std::expected<OwnerFence, Error> allocate_fence() noexcept;
        CE_LIVING_WORLD_API bool authorized(const Access& access) const noexcept;
        CE_LIVING_WORLD_API std::optional<std::size_t> actor_index(EntityRef ref) const noexcept;
        CE_LIVING_WORLD_API ReadSet reads(EntityRef caster, EntityRef recipient) const noexcept;
        CE_LIVING_WORLD_API static std::optional<PlanBinding> binding(const ::Magic::Catalog&, const ::Magic::PlanHandle&,
                                                  std::uint64_t id) noexcept;
        CE_LIVING_WORLD_API static const Detail::AcceptedPlan* find_plan(const Detail::Image&, const PlanBinding&) noexcept;
        CE_LIVING_WORLD_API const Detail::AcceptedPlan* resolve(const Access&, const Accepted&) const noexcept;
        CE_LIVING_WORLD_API std::expected<Action, Error> issue(const HealBody&);
        CE_LIVING_WORLD_API bool live(const HealBody& body) const noexcept;
        CE_LIVING_WORLD_API std::expected<Reservation, Error> reserve(const Access&, const Action&, OwnerFence);
        CE_LIVING_WORLD_API static bool canonical(const HealBody&) noexcept;
        CE_LIVING_WORLD_API void publish() noexcept;

    public:
        CE_LIVING_WORLD_API Host(::Magic::Catalog catalog, ::Magic::PlanHandle plan,
             WorldScope scope = {}, std::uint32_t cap = 20, std::uint32_t price = 3);
        Host(const Host&) = delete;
        Host& operator=(const Host&) = delete;
        ~Host() = default;

        CE_LIVING_WORLD_API Access grant(EntityRef principal) const;
        CE_LIVING_WORLD_API EntityRef entity(std::uint64_t id) const noexcept;
        CE_LIVING_WORLD_API OwnerFence fence() const noexcept;
        CE_LIVING_WORLD_API std::expected<Actor, Error> actor(const Access&, EntityRef) const noexcept;
        CE_LIVING_WORLD_API std::expected<Action, Error> action(const Access&, EntityRef recipient);
        CE_LIVING_WORLD_API std::expected<Accepted, AcceptanceFailure> accept(const Access&, std::string_view source) noexcept;
        CE_LIVING_WORLD_API std::expected<::Magic::PlanHandle, Error> inspect(const Access&, const Accepted&) const noexcept;
        CE_LIVING_WORLD_API std::expected<CastQuote, Error> quote(const Access&, const Accepted&, EntityRef recipient) const noexcept;
        CE_LIVING_WORLD_API std::expected<Action, Error> action(const Access&, const CastQuote&);
        CE_LIVING_WORLD_API std::expected<Action, Error> action(const Access&, EntityRef recipient, const Accepted&);
        CE_LIVING_WORLD_API std::expected<Receipt, Error> lookup(const Access&, const Action&) const noexcept;
        CE_LIVING_WORLD_API std::expected<Receipt, Error> queue(const Access&, const Action&, OwnerFence);
        CE_LIVING_WORLD_API std::expected<Receipt, Error> settle(const Access&, const Action&) noexcept;
        CE_LIVING_WORLD_API Delivery deliver() noexcept;
        CE_LIVING_WORLD_API std::expected<ActionDelivery, Error> delivery(const Access&, const Action&) const noexcept;
        CE_LIVING_WORLD_API std::expected<Page, Error> read(const Access&, std::optional<Cursor> = {}) const noexcept;

        CE_LIVING_WORLD_API std::expected<void, Error> edit_actor(Actor actor);
        CE_LIVING_WORLD_API std::expected<void, Error> set_price(std::uint32_t price);
        CE_LIVING_WORLD_API std::uint32_t price() const noexcept;
        CE_LIVING_WORLD_API std::expected<void, Error> set_schema(std::uint64_t schema);
    };
}
