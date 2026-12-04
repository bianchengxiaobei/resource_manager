#include "parcel/assets/serializers.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/serialize/math_io.hpp"
#include "serializer_util.hpp"

#include <cmath>
#include <memory>
#include <string_view>

namespace parcel::assets::detail {
namespace {

class SpriteAssetSerializer final : public ITypeSerializer {
  public:
    TypeId Type() const noexcept override { return kSpriteAssetType; }
    std::string_view TypeName() const noexcept override { return "SpriteAsset"; }
    std::uint32_t Version() const noexcept override { return 6; }
    bool SupportsVersion(const std::uint32_t version) const noexcept override {
        return version >= 1 && version <= 6;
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
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.secondary_textures.size())));
        for (const SpriteSecondaryTexture& texture : asset.secondary_textures) {
            PARCEL_TRY(writer.WriteString(texture.name));
            PARCEL_TRY(WriteGuid(writer, texture.texture));
        }
        PARCEL_TRY(WriteGuid(writer, asset.source_texture));
        PARCEL_TRY(serialize::WriteVec4(writer, asset.source_rect));
        PARCEL_TRY(writer.WriteU32(asset.atlas_page));
        if (asset.bones.size() > kMaxSpriteBones) {
            return MakeError(ErrorCode::InvalidArgument, "sprite has too many bones");
        }
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.bones.size())));
        for (const SpriteBone& bone : asset.bones) {
            PARCEL_TRY(writer.WriteString(bone.id));
            PARCEL_TRY(writer.WriteString(bone.name));
            PARCEL_TRY(writer.WriteString(bone.parent));
            PARCEL_TRY(serialize::WriteVec2(writer, bone.position));
            PARCEL_TRY(writer.WriteF32(bone.rotation));
            PARCEL_TRY(writer.WriteF32(bone.length));
        }
        if (asset.skin.columns > kMaxSpriteSkinColumns || asset.skin.rows > kMaxSpriteSkinRows) {
            return MakeError(ErrorCode::InvalidArgument, "sprite skin grid is too large");
        }
        const std::uint64_t skinPointCount = static_cast<std::uint64_t>(asset.skin.columns + 1U) *
                                             static_cast<std::uint64_t>(asset.skin.rows + 1U);
        if (asset.skin.columns != 0U || asset.skin.rows != 0U) {
            if (asset.skin.vertices.size() != skinPointCount) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "sprite skin point count does not match its grid");
            }
        } else if (!asset.skin.vertices.empty()) {
            return MakeError(ErrorCode::InvalidArgument, "sprite skin has vertices without a grid");
        }
        PARCEL_TRY(writer.WriteU32(asset.skin.columns));
        PARCEL_TRY(writer.WriteU32(asset.skin.rows));
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.skin.vertices.size())));
        for (const SpriteSkinVertex& vertex : asset.skin.vertices) {
            if (vertex.count > kMaxSpriteSkinInfluences) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "sprite skin influence count exceeds the limit");
            }
            PARCEL_TRY(writer.WriteU8(vertex.count));
            float total = 0.0f;
            for (std::size_t index = 0; index < vertex.count; ++index) {
                const SpriteSkinWeight& influence = vertex.influences[index];
                if (influence.bone >= asset.bones.size() || !std::isfinite(influence.weight) ||
                    influence.weight <= 0.0f) {
                    return MakeError(ErrorCode::InvalidArgument,
                                     "sprite skin influence is invalid");
                }
                total += influence.weight;
                PARCEL_TRY(writer.WriteU16(influence.bone));
                PARCEL_TRY(writer.WriteF32(influence.weight));
            }
            if (vertex.count != 0U && std::abs(total - 1.0f) > 1.0e-4f) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "sprite skin influences are not normalized");
            }
        }
        if (asset.physics_shapes.size() > kMaxSpritePhysicsShapes) {
            return MakeError(ErrorCode::InvalidArgument, "sprite has too many physics shapes");
        }
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(asset.physics_shapes.size())));
        for (const std::vector<Vec2>& shape : asset.physics_shapes) {
            if (shape.size() > kMaxSpritePhysicsShapePoints) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "sprite physics shape has too many points");
            }
            PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(shape.size())));
            for (const Vec2& point : shape) {
                PARCEL_TRY(serialize::WriteVec2(writer, point));
            }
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
            PARCEL_TRY_DECL(
                std::uint32_t, secondaryCount,
                ReadCount(reader, kMaxSpriteSecondaryTextures, 20, "sprite secondary textures"));
            asset->secondary_textures.reserve(secondaryCount);
            for (std::uint32_t index = 0; index < secondaryCount; ++index) {
                SpriteSecondaryTexture texture;
                PARCEL_TRY_DECL(std::string_view, secondaryName, reader.ReadString());
                texture.name.assign(secondaryName);
                PARCEL_TRY_ASSIGN(texture.texture, ReadGuid(reader));
                asset->secondary_textures.push_back(std::move(texture));
            }
        }
        if (reader.Remaining() != 0) {
            PARCEL_TRY_ASSIGN(asset->source_texture, ReadGuid(reader));
            PARCEL_TRY_ASSIGN(asset->source_rect, serialize::ReadVec4(reader));
            PARCEL_TRY_ASSIGN(asset->atlas_page, reader.ReadU32());
        }
        if (reader.Remaining() != 0) {
            PARCEL_TRY_DECL(
                std::uint32_t, boneCount,
                ReadCount(reader, static_cast<std::uint32_t>(kMaxSpriteBones), 16, "sprite bones"));
            asset->bones.reserve(boneCount);
            for (std::uint32_t index = 0; index < boneCount; ++index) {
                SpriteBone bone;
                PARCEL_TRY_DECL(std::string_view, boneId, reader.ReadString());
                bone.id.assign(boneId);
                PARCEL_TRY_DECL(std::string_view, boneName, reader.ReadString());
                bone.name.assign(boneName);
                PARCEL_TRY_DECL(std::string_view, parent, reader.ReadString());
                bone.parent.assign(parent);
                PARCEL_TRY_ASSIGN(bone.position, serialize::ReadVec2(reader));
                PARCEL_TRY_ASSIGN(bone.rotation, reader.ReadF32());
                PARCEL_TRY_ASSIGN(bone.length, reader.ReadF32());
                asset->bones.push_back(std::move(bone));
            }
            PARCEL_TRY_ASSIGN(asset->skin.columns, reader.ReadU32());
            PARCEL_TRY_ASSIGN(asset->skin.rows, reader.ReadU32());
            if (asset->skin.columns > kMaxSpriteSkinColumns ||
                asset->skin.rows > kMaxSpriteSkinRows) {
                return MakeError(ErrorCode::Corrupt, "sprite skin grid is too large");
            }
            const std::uint64_t skinPointCount =
                static_cast<std::uint64_t>(asset->skin.columns + 1U) *
                static_cast<std::uint64_t>(asset->skin.rows + 1U);
            PARCEL_TRY_DECL(std::uint32_t, skinPointCountRaw,
                            ReadCount(reader,
                                      static_cast<std::uint32_t>(kMaxSpriteSkinRows + 1U) *
                                          (kMaxSpriteSkinColumns + 1U),
                                      2, "sprite skin vertices"));
            if ((asset->skin.columns == 0U && asset->skin.rows == 0U && skinPointCountRaw != 0U) ||
                ((asset->skin.columns != 0U || asset->skin.rows != 0U) &&
                 skinPointCountRaw != skinPointCount)) {
                return MakeError(ErrorCode::Corrupt,
                                 "sprite skin point count does not match its grid");
            }
            asset->skin.vertices.reserve(skinPointCountRaw);
            for (std::uint32_t point = 0; point < skinPointCountRaw; ++point) {
                SpriteSkinVertex vertex;
                PARCEL_TRY_ASSIGN(vertex.count, reader.ReadU8());
                if (vertex.count > kMaxSpriteSkinInfluences) {
                    return MakeError(ErrorCode::Corrupt,
                                     "sprite skin influence count exceeds the limit");
                }
                float total = 0.0f;
                for (std::uint8_t influenceIndex = 0; influenceIndex < vertex.count;
                     ++influenceIndex) {
                    SpriteSkinWeight influence;
                    PARCEL_TRY_ASSIGN(influence.bone, reader.ReadU16());
                    PARCEL_TRY_ASSIGN(influence.weight, reader.ReadF32());
                    if (influence.bone >= asset->bones.size() || !std::isfinite(influence.weight) ||
                        influence.weight <= 0.0f) {
                        return MakeError(ErrorCode::Corrupt, "sprite skin influence is invalid");
                    }
                    total += influence.weight;
                    vertex.influences[influenceIndex] = influence;
                }
                if (vertex.count != 0U && std::abs(total - 1.0f) > 1.0e-4f) {
                    return MakeError(ErrorCode::Corrupt,
                                     "sprite skin influences are not normalized");
                }
                asset->skin.vertices.push_back(vertex);
            }
        }
        if (reader.Remaining() != 0) {
            PARCEL_TRY_DECL(
                std::uint32_t, shapeCount,
                ReadCount(reader, static_cast<std::uint32_t>(kMaxSpritePhysicsShapes), 4,
                          "sprite physics shapes"));
            asset->physics_shapes.reserve(shapeCount);
            for (std::uint32_t shapeIndex = 0; shapeIndex < shapeCount; ++shapeIndex) {
                PARCEL_TRY_DECL(
                    std::uint32_t, physicsCount,
                    ReadCount(reader, static_cast<std::uint32_t>(kMaxSpritePhysicsShapePoints), 8,
                              "sprite physics shape"));
                std::vector<Vec2> shape;
                shape.reserve(physicsCount);
                for (std::uint32_t pointIndex = 0; pointIndex < physicsCount; ++pointIndex) {
                    PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
                    shape.push_back(point);
                }
                asset->physics_shapes.push_back(std::move(shape));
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
        // source_texture is authoring metadata; the runtime package only needs
        // the cooked sheet or atlas page texture.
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
