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
    std::uint32_t Version() const noexcept override { return 1; }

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
        PARCEL_TRY(Finish(reader, "sprite asset"));
        return std::static_pointer_cast<AssetObject>(asset);
    }

    Result<void> CollectReferences(const AssetObject& object,
                                   std::vector<AssetGuid>& out) const override {
        const auto& asset = static_cast<const SpriteAsset&>(object);
        if (!asset.texture.IsZero()) {
            out.push_back(asset.texture);
        }
        return {};
    }
};

} // namespace

std::shared_ptr<const ITypeSerializer> MakeSpriteAssetSerializer() {
    return std::make_shared<SpriteAssetSerializer>();
}

} // namespace parcel::assets::detail
