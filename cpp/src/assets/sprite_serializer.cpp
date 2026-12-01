#include "parcel/assets/serializers.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/serialize/math_io.hpp"
#include "serializer_util.hpp"

#include <memory>
#include <string_view>

namespace parcel::assets::detail {
namespace {

class SpriteAssetSerializer final : public ITypeSerializer {
  public:
    TypeId Type() const noexcept override { return kSpriteAssetType; }
    std::string_view TypeName() const noexcept override { return "SpriteAsset"; }
    std::uint32_t Version() const noexcept override { return 3; }
    bool SupportsVersion(const std::uint32_t version) const noexcept override {
        return version == 1 || version == 2 || version == 3;
    }

    Result<std::shared_ptr<AssetObject>> Create() const override {
        return std::static_pointer_cast<AssetObject>(std::make_shared<SpriteAsset>());
    }

    Result<void> Serialize(const AssetObject& object, BinaryWriter& writer,
                           IAssetWriteContext&) const override {
        const auto& asset = static_cast<const SpriteAsset&>(object);
        PARCEL_TRY(writer.WriteString(asset.name));
        PARCEL_TRY(WriteGuid(writer, asset.texture));
        PARCEL_TRY(serialize::WriteVec4(writer, asset.rect));
        PARCEL_TRY(serialize::WriteVec2(writer, asset.pivot));
        PARCEL_TRY(writer.WriteF32(asset.pixels_per_unit));
        PARCEL_TRY(serialize::WriteVec4(writer, asset.border));
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.outline.size())));
        for (const Vec2& point : asset.outline) {
            PARCEL_TRY(serialize::WriteVec2(writer, point));
        }
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.physics_shape.size())));
        for (const Vec2& point : asset.physics_shape) {
            PARCEL_TRY(serialize::WriteVec2(writer, point));
        }
        PARCEL_TRY(writer.WriteU32(
            static_cast<std::uint32_t>(asset.secondary_textures.size())));
        for (const SpriteSecondaryTexture& texture : asset.secondary_textures) {
            PARCEL_TRY(writer.WriteString(texture.name));
            PARCEL_TRY(WriteGuid(writer, texture.texture));
        }
        return {};
    }

    Result<std::shared_ptr<AssetObject>> Deserialize(BinaryReader& reader,
                                                     IAssetReadContext&) const override {
        auto asset = std::make_shared<SpriteAsset>();
        PARCEL_TRY_DECL(std::string_view, name, reader.ReadString());
        asset->name.assign(name);
        PARCEL_TRY_ASSIGN(asset->texture, ReadGuid(reader));
        PARCEL_TRY_ASSIGN(asset->rect, serialize::ReadVec4(reader));
        PARCEL_TRY_ASSIGN(asset->pivot, serialize::ReadVec2(reader));
        PARCEL_TRY_ASSIGN(asset->pixels_per_unit, reader.ReadF32());
        PARCEL_TRY_ASSIGN(asset->border, serialize::ReadVec4(reader));
        constexpr std::uint32_t kMaxSpriteShapePoints = 4096;
        if (reader.Remaining() != 0) {
            PARCEL_TRY_DECL(std::uint32_t, outlineCount,
                            ReadCount(reader, kMaxSpriteShapePoints, 8, "sprite outline"));
            asset->outline.reserve(outlineCount);
            for (std::uint32_t index = 0; index < outlineCount; ++index) {
                PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
                asset->outline.push_back(point);
            }
            PARCEL_TRY_DECL(std::uint32_t, physicsCount,
                            ReadCount(reader, kMaxSpriteShapePoints, 8, "sprite physics shape"));
            asset->physics_shape.reserve(physicsCount);
            for (std::uint32_t index = 0; index < physicsCount; ++index) {
                PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
                asset->physics_shape.push_back(point);
            }
        }
        if (reader.Remaining() != 0) {
            PARCEL_TRY_DECL(std::uint32_t, secondaryCount,
                            ReadCount(reader, kMaxSpriteSecondaryTextures, 20,
                                      "sprite secondary textures"));
            asset->secondary_textures.reserve(secondaryCount);
            for (std::uint32_t index = 0; index < secondaryCount; ++index) {
                SpriteSecondaryTexture texture;
                PARCEL_TRY_DECL(std::string_view, secondaryName, reader.ReadString());
                texture.name.assign(secondaryName);
                PARCEL_TRY_ASSIGN(texture.texture, ReadGuid(reader));
                asset->secondary_textures.push_back(std::move(texture));
            }
        }
        PARCEL_TRY(Finish(reader, "sprite asset"));
        return std::static_pointer_cast<AssetObject>(asset);
    }

    Result<void> CollectReferences(const AssetObject& object,
                                   std::vector<AssetGuid>& out) const override {
        const auto& asset = static_cast<const SpriteAsset&>(object);
        if (!asset.texture.IsZero()) {
            out.push_back(asset.texture);
        }
        for (const SpriteSecondaryTexture& texture : asset.secondary_textures) {
            if (!texture.texture.IsZero()) {
                out.push_back(texture.texture);
            }
        }
        return {};
    }
};

} // namespace

std::shared_ptr<const ITypeSerializer> MakeSpriteAssetSerializer() {
    return std::make_shared<SpriteAssetSerializer>();
}

} // namespace parcel::assets::detail
