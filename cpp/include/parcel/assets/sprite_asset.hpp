#pragma once

#include "parcel/assets/asset.hpp"
#include "parcel/math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace parcel::assets {

inline constexpr std::size_t kMaxSpriteSecondaryTextures = 8;
inline constexpr std::size_t kMaxSpritePhysicsShapes = 64;
inline constexpr std::size_t kMaxSpritePhysicsShapePoints = 4096;
inline constexpr std::size_t kMaxSpriteBones = 256;
inline constexpr std::size_t kMaxSpriteSkinInfluences = 4;
inline constexpr std::uint32_t kMaxSpriteSkinColumns = 16;
inline constexpr std::uint32_t kMaxSpriteSkinRows = 16;

struct SpriteSecondaryTexture {
    // Shader property name (for example "_NormalMap").
    std::string name;
    // Texture asset GUID.
    AssetGuid texture;
    friend bool operator==(const SpriteSecondaryTexture&, const SpriteSecondaryTexture&) = default;
};

struct SpriteBone {
    // Stable per-sprite identifier; skin weights refer to this id at cook time.
    std::string id;
    std::string name;
    // Empty for a root bone; otherwise another bone id in this sprite.
    std::string parent;
    // Authoring-space local transform: sprite pixels, top-left origin, y-down.
    Vec2 position{};
    float rotation = 0.0f;
    float length = 1.0f;

    friend bool operator==(const SpriteBone&, const SpriteBone&) = default;
};

struct SpriteSkinWeight {
    // Index into SpriteAsset::bones.
    std::uint16_t bone = 0;
    float weight = 0.0f;

    friend bool operator==(const SpriteSkinWeight&, const SpriteSkinWeight&) = default;
};

struct SpriteSkinVertex {
    std::array<SpriteSkinWeight, kMaxSpriteSkinInfluences> influences{};
    std::uint8_t count = 0;

    friend bool operator==(const SpriteSkinVertex&, const SpriteSkinVertex&) = default;
};

// Control lattice used by CPU sprite skinning. Columns and rows are the
// number of cells; vertices are row-major, top-left to bottom-right, and
// contain (columns + 1) * (rows + 1) entries.
struct SpriteSkin {
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    std::vector<SpriteSkinVertex> vertices;

    friend bool operator==(const SpriteSkin&, const SpriteSkin&) = default;
};

// A SpriteAsset describes a rectangular region of a TextureAsset together with
// the pivot and pixels-per-unit used to build its render geometry. The texture
// is referenced by GUID and is registered as an asset dependency.
class SpriteAsset final : public AssetObject {
  public:
    [[nodiscard]] TypeId Type() const noexcept override { return kSpriteAssetType; }

    // Runtime texture that owns the pixels: the original sheet when atlas mode
    // is none, otherwise the generated atlas page. Must be a valid GUID.
    AssetGuid texture;
    // Runtime pixel-space rectangle inside `texture`: x, y, width, height.
    // width <= 0 or height <= 0 means "use the full texture".
    Vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    // Original sheet texture and rect for atlas-cooked sprites. Zero when the
    // sprite uses the source texture directly. `source_texture` is metadata
    // and intentionally not a runtime pack dependency.
    AssetGuid source_texture;
    Vec4 source_rect{0.0f, 0.0f, 0.0f, 0.0f};
    // Zero-based atlas page index; zero for non-atlas sprites and page 0.
    std::uint32_t atlas_page = 0;
    // Normalized pivot inside the rectangle. (0,0) is the bottom-left corner.
    Vec2 pivot{0.5f, 0.5f};
    float pixels_per_unit = 100.0f;
    // 9-slice border in pixels: left, bottom, right, top.
    Vec4 border{};
    // Sprite-local normalized contours in [0, 1], origin top-left,
    // x-right/y-down. The last point connects to the first. An empty physics
    // shape falls back to the full sprite rectangle when a planar collider is
    // baked; authored shapes should contain at least three points.
    std::vector<Vec2> outline;
    // Primary contour retained for v1-v5 compatibility. When physics_shapes is
    // non-empty, it is the authoritative set of disconnected contours and this
    // field mirrors the first entry for older consumers.
    std::vector<Vec2> physics_shape;
    std::vector<std::vector<Vec2>> physics_shapes;
    // Optional shader-bound textures shared by this sprite.
    std::vector<SpriteSecondaryTexture> secondary_textures;
    // Rest-pose skeleton and CPU skin lattice. Empty skin keeps the static
    // sprite path; the rest pose is also the editor bind pose.
    std::vector<SpriteBone> bones;
    SpriteSkin skin;
    std::string name;

    friend bool operator==(const SpriteAsset&, const SpriteAsset&) = default;
};

} // namespace parcel::assets
