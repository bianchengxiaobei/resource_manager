#pragma once

#include "parcel/assets/asset.hpp"
#include "parcel/math.hpp"

#include <string>

namespace parcel::assets {

// A SpriteAsset describes a rectangular region of a TextureAsset together with
// the pivot and pixels-per-unit used to build its render geometry. The texture
// is referenced by GUID and is registered as an asset dependency.
class SpriteAsset final : public AssetObject {
  public:
    [[nodiscard]] TypeId Type() const noexcept override { return kSpriteAssetType; }

    // Texture that owns the pixels. Must be a valid, non-zero GUID.
    AssetGuid texture;
    // Pixel-space rectangle inside the texture: x, y, width, height.
    // width <= 0 or height <= 0 means "use the full texture".
    Vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    // Normalized pivot inside the rectangle. (0,0) is the bottom-left corner.
    Vec2 pivot{0.5f, 0.5f};
    float pixels_per_unit = 100.0f;
    // 9-slice border in pixels: left, bottom, right, top.
    Vec4 border{};
    std::string name;

    friend bool operator==(const SpriteAsset&, const SpriteAsset&) = default;
};

} // namespace parcel::assets
