#include <assets/resources/decoded-image.h>
#include <internals/exceptions.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <limits>
#include <memory>
#include <algorithm>
#include <stdexcept>

namespace CE::Assets::Images {
    namespace {
        void validate(const Decoded& source, const Rendering::Geometry::PixelRect rectangle) {
            const auto width = static_cast<std::size_t>(source.size.width);
            const auto height = static_cast<std::size_t>(source.size.height);
            if (!width || !height || width > std::numeric_limits<std::size_t>::max() / 4 ||
                height > std::numeric_limits<std::size_t>::max() / (width * 4) ||
                source.rgba.size() != width * height * 4 || !rectangle.width || !rectangle.height ||
                rectangle.x > width || rectangle.y > height || rectangle.width > width - rectangle.x ||
                rectangle.height > height - rectangle.y)
                throw std::invalid_argument("Invalid RGBA image or source rectangle");
        }
        Decoded decoded(unsigned char* data, const int width, const int height) {
            std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(data, &stbi_image_free);
            if (!pixels || width <= 0 || height <= 0)
                throw Exceptions::runtime_exception(CE_HERE, "Could not decode image");
            const auto w = static_cast<std::size_t>(width);
            const auto h = static_cast<std::size_t>(height);
            if (w > std::numeric_limits<std::size_t>::max() / 4 || h > std::numeric_limits<std::size_t>::max() / (w * 4))
                throw Exceptions::invalid_args(CE_HERE, "Decoded image exceeds addressable storage");
            const auto bytes = w * h * 4;
            return {
                {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)},
                std::vector<unsigned char>(pixels.get(), pixels.get() + bytes)
            };
        }
    }

    Decoded decode(const std::filesystem::path& file) {
        int width = 0, height = 0, channels = 0;
        auto* pixels = stbi_load(file.string().c_str(), &width, &height, &channels, 4);
        if (!pixels)
            throw Exceptions::runtime_exception(CE_HERE, "Could not decode image: " + file.string());
        return decoded(pixels, width, height);
    }

    Decoded decode(const std::span<const unsigned char> bytes) {
        if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw Exceptions::invalid_args(CE_HERE, "Encoded image exceeds decoder input limits");
        int width = 0, height = 0, channels = 0;
        auto* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4);
        return decoded(pixels, width, height);
    }

    Decoded crop(const Decoded& source, const Rendering::Geometry::PixelRect rectangle) {
        validate(source, rectangle);
        const auto row_bytes = static_cast<std::size_t>(rectangle.width) * 4;
        Decoded result{{rectangle.width, rectangle.height}, {}};
        result.rgba.resize(row_bytes * rectangle.height);
        for (std::size_t y = 0; y < rectangle.height; ++y) {
            const auto offset = ((y + rectangle.y) * source.size.width + rectangle.x) * 4;
            std::copy_n(source.rgba.data() + offset, row_bytes, result.rgba.data() + y * row_bytes);
        }
        return result;
    }

    std::optional<Rendering::Geometry::PixelRect> alpha_bounds(const Decoded& source,
        const Rendering::Geometry::PixelRect rectangle) {
        validate(source, rectangle);
        auto left = rectangle.x + rectangle.width, top = rectangle.y + rectangle.height;
        auto right = rectangle.x, bottom = rectangle.y;
        for (auto y = rectangle.y; y < rectangle.y + rectangle.height; ++y)
            for (auto x = rectangle.x; x < rectangle.x + rectangle.width; ++x)
                if (source.rgba[(static_cast<std::size_t>(y) * source.size.width + x) * 4 + 3]) {
                    left = std::min(left, x); top = std::min(top, y);
                    right = std::max(right, x + 1); bottom = std::max(bottom, y + 1);
                }
        if (right <= left || bottom <= top) return std::nullopt;
        return Rendering::Geometry::PixelRect{left, top,
            static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top)};
    }
}
