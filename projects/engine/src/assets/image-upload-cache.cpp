#include <assets/resources/image-upload-cache.h>
#include <assets/resources/resource-provider.h>
#include <internals/exceptions.h>

#include <functional>
#include <limits>
#include <map>
#include <thread>

namespace CE::Assets::Images {
    struct ImageUploadCache::State {
        struct Generation {
            std::weak_ptr<const Decoded> owner;
            const Decoded* address;
        };
        struct Less {
            bool operator()(const Generation& first, const Generation& second) const noexcept {
                const std::owner_less<std::weak_ptr<const Decoded>> less;
                if (less(first.owner, second.owner))
                    return true;
                if (less(second.owner, first.owner))
                    return false;
                return std::less<const Decoded*>{}(first.address, second.address);
            }
        };
        const CE::Diagnostics::DomainId provider;
        const std::thread::id owner;
        using Images = std::map<Generation, std::weak_ptr<CE::Rendering::Resources::Image>, Less>;
        Images images;
        Images::iterator sweep = images.end();

        explicit State(const CE::Rendering::Resources::Provider& source)
        : provider(source.diagnostic_id()), owner(std::this_thread::get_id()) {}

        void retire_expired() {
            // Amortize weak bookkeeping cleanup across a batch of uploads. A full
            // scan per image would turn large viewport/scene uploads quadratic.
            for (unsigned count = 0; count < 4 && !images.empty(); ++count) {
                if (sweep == images.end())
                    sweep = images.begin();
                const auto current = sweep++;
                if (current->first.owner.expired() || current->second.expired())
                    images.erase(current);
            }
        }
    };

    ImageUploadCache::ImageUploadCache(const CE::Rendering::Resources::Provider& provider)
    : state_(std::make_shared<State>(provider)) {}

    bool ImageUploadCache::matches(const CE::Rendering::Resources::Provider& provider) const noexcept {
        return state_->provider == provider.diagnostic_id() && state_->owner == std::this_thread::get_id();
    }

    std::shared_ptr<CE::Rendering::Resources::Image>
    ImageUploadCache::upload(CE::Rendering::Resources::Provider& provider, const std::shared_ptr<const Decoded>& generation) const {
        if (!matches(provider))
            throw Exceptions::failed_operation(CE_HERE, "Image upload cache requires its original provider and owner");
        if (!generation || !generation->size.width || !generation->size.height ||
            generation->size.height > std::numeric_limits<std::size_t>::max() / 4 / generation->size.width ||
            generation->rgba.size() != static_cast<std::size_t>(generation->size.width) * generation->size.height * 4)
            throw Exceptions::invalid_args(CE_HERE, "Image upload cache requires a complete immutable RGBA generation");
        state_->retire_expired();
        const State::Generation key{generation, generation.get()};
        if (const auto found = state_->images.find(key); found != state_->images.end())
            if (auto image = found->second.lock())
                return image;
        auto image = provider.create_image(*generation);
        if (!image || image->pixel_size().width != generation->size.width || image->pixel_size().height != generation->size.height)
            throw Exceptions::failed_operation(CE_HERE, "Image upload returned missing or incompatible metadata");
        state_->images.insert_or_assign(key, image);
        return image;
    }

    void ImageUploadCache::clear() const {
        if (state_->owner != std::this_thread::get_id())
            throw Exceptions::failed_operation(CE_HERE, "Image upload cache clear requires its original owner");
        state_->images.clear();
        state_->sweep = state_->images.end();
    }
}
