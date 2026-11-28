#include <gtest/gtest.h>

#include <assets/resources/image-upload-cache.h>
#include <assets/resources/resource-provider.h>
#include <internals/exceptions.h>

#include <array>
#include <exception>
#include <stdexcept>
#include <thread>

namespace {
    using namespace CE::Assets::Images;
    struct Image final : CE::Rendering::Resources::Image {
        CE::Rendering::Geometry::PixelSize size;
        explicit Image(CE::Rendering::Geometry::PixelSize size)
        : size(size) {}
        CE::Rendering::Geometry::PixelSize pixel_size() const override { return size; }
        void bind(std::uint32_t) const override {}
    };
    struct Provider final : CE::Rendering::Resources::Provider {
        int uploads = 0;
        bool fail = false, wrong_size = false;
        std::shared_ptr<CE::Rendering::Resources::Image> create_image(const Decoded& source) override {
            ++uploads;
            if (fail)
                throw std::runtime_error("injected upload failure");
            auto result = std::make_shared<Image>(source.size);
            if (wrong_size)
                ++result->size.width;
            return result;
        }
        std::shared_ptr<CE::Rendering::Resources::Image>
        create_font_atlas(std::span<const unsigned char>, CE::Rendering::Geometry::PixelSize) override {
            return {};
        }
        std::shared_ptr<CE::Rendering::Geometry::Buffer2D>
        upload_geometry(std::span<const CE::Rendering::Geometry::Vertex2D>, CE::Rendering::Geometry::Topology) override {
            return {};
        }
        std::shared_ptr<CE::Rendering::Resources::Program> link_program(const std::vector<std::filesystem::path>&) override { return {}; }
    };
    Decoded pixel() {
        return {{1, 1}, {30, 80, 120, 255}};
    }
}

TEST(image_upload_cache, generations) {
    Provider provider;
    ImageUploadCache cache(provider);
    const auto source = std::make_shared<const Decoded>(pixel());
    const auto first = cache.upload(provider, source);
    const auto shared_cache = cache;
    EXPECT_EQ(shared_cache.upload(provider, source), first);
    const auto replacement = cache.upload(provider, std::make_shared<const Decoded>(pixel()));
    EXPECT_NE(replacement, first);
    EXPECT_EQ(provider.uploads, 2);
}

TEST(image_upload_cache, alias_identity) {
    Provider provider;
    ImageUploadCache cache(provider);
    const auto owner = std::make_shared<const std::array<Decoded, 2>>(std::array{pixel(), pixel()});
    const std::shared_ptr<const Decoded> first(owner, &owner->at(0)), second(owner, &owner->at(1));
    const auto first_image = cache.upload(provider, first);
    const auto second_image = cache.upload(provider, second);
    EXPECT_NE(first_image, second_image);
    EXPECT_EQ(cache.upload(provider, first), first_image);
    // Equal addresses from separate ownership generations must not collide either.
    const std::shared_ptr<const Decoded> other_owner(first.get(), [](const Decoded*) {});
    const auto other_image = cache.upload(provider, other_owner);
    EXPECT_NE(other_image, first_image);
    EXPECT_EQ(provider.uploads, 3);
}

TEST(image_upload_cache, weak_residency) {
    Provider provider;
    ImageUploadCache cache(provider);
    auto source = std::make_shared<const Decoded>(pixel());
    const std::weak_ptr<const Decoded> cpu = source;
    auto image = cache.upload(provider, source);
    const std::weak_ptr<CE::Rendering::Resources::Image> gpu = image;
    source.reset();
    EXPECT_TRUE(cpu.expired());
    cache.clear();
    EXPECT_FALSE(gpu.expired());
    image.reset();
    EXPECT_TRUE(gpu.expired());

    source = std::make_shared<const Decoded>(pixel());
    image = cache.upload(provider, source);
    image.reset();
    const auto recreated = cache.upload(provider, source);
    EXPECT_TRUE(recreated);
    EXPECT_EQ(provider.uploads, 3);
}

TEST(image_upload_cache, failure_retry) {
    Provider provider;
    ImageUploadCache cache(provider);
    EXPECT_THROW(static_cast<void>(cache.upload(provider, {})), CE::Exceptions::invalid_args);
    const auto malformed = std::make_shared<const Decoded>(Decoded{{2, 2}, {0, 0, 0, 255}});
    EXPECT_THROW(static_cast<void>(cache.upload(provider, malformed)), CE::Exceptions::invalid_args);
    EXPECT_EQ(provider.uploads, 0);
    const auto source = std::make_shared<const Decoded>(pixel());
    provider.fail = true;
    EXPECT_THROW(static_cast<void>(cache.upload(provider, source)), std::runtime_error);
    provider.fail = false;
    provider.wrong_size = true;
    EXPECT_THROW(static_cast<void>(cache.upload(provider, source)), CE::Exceptions::failed_operation);
    provider.wrong_size = false;
    const auto image = cache.upload(provider, source);
    EXPECT_EQ(cache.upload(provider, source), image);
    EXPECT_EQ(provider.uploads, 3);
}

TEST(image_upload_cache, owner_domain) {
    Provider provider, other;
    ImageUploadCache cache(provider);
    const auto source = std::make_shared<const Decoded>(pixel());
    const auto image = cache.upload(provider, source);
    EXPECT_TRUE(cache.matches(provider));
    EXPECT_FALSE(cache.matches(other));
    EXPECT_THROW(static_cast<void>(cache.upload(other, source)), CE::Exceptions::failed_operation);
    std::exception_ptr error;
    std::thread foreign([&] {
        try {
            static_cast<void>(cache.upload(provider, source));
        } catch (...) {
            error = std::current_exception();
        }
    });
    foreign.join();
    ASSERT_TRUE(error);
    EXPECT_THROW(std::rethrow_exception(error), CE::Exceptions::failed_operation);
    EXPECT_EQ(cache.upload(provider, source), image);
    EXPECT_EQ(provider.uploads, 1);
    EXPECT_EQ(other.uploads, 0);
}
