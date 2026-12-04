#include "parcel/scene/component_codec.hpp"

#include "parcel/scene/scene_data.hpp"
#include "parcel/serialize/math_io.hpp"

#include <cmath>
#include <limits>

namespace parcel::scene {
namespace {

using core::ErrorCode;
using core::MakeError;
using serialize::BinaryReader;
using serialize::BinaryWriter;

constexpr std::uint32_t kMaxComponentEntries = 1U * 1000U * 1000U;
constexpr std::uint32_t kWheeledVehicleTuningMagic = 0x56574831U;
constexpr std::uint32_t kWheeledVehicleTuningVersion = 1U;
constexpr std::uint32_t kSpriteRendererExtensionMagic = 0x32525053U;
constexpr std::uint32_t kSpriteRendererExtensionVersion = 3U;

template <typename T> Result<T> ReadEnum(BinaryReader& reader, std::uint8_t maximum) {
    PARCEL_TRY_DECL(std::uint8_t, raw, reader.ReadU8());
    if (raw > maximum) {
        return MakeError(ErrorCode::Corrupt, "enum value is out of range");
    }
    return static_cast<T>(raw);
}

template <typename T> Result<void> WriteEnum(BinaryWriter& writer, T value) {
    return writer.WriteU8(static_cast<std::uint8_t>(value));
}

template <typename T>
Result<T> ReadBoundedEnum(BinaryReader& reader, std::uint8_t minimum, std::uint8_t maximum) {
    PARCEL_TRY_DECL(std::uint8_t, raw, reader.ReadU8());
    if (raw < minimum || raw > maximum) {
        return MakeError(ErrorCode::Corrupt, "enum value is out of range");
    }
    return static_cast<T>(raw);
}

Result<std::uint32_t> ReadEntryCount(BinaryReader& reader, std::uint32_t minimum_entry_size,
                                     const char* what) {
    PARCEL_TRY_DECL(std::uint32_t, count, reader.ReadU32());
    if (count > kMaxComponentEntries) {
        return MakeError(ErrorCode::Corrupt, std::string(what) + " count exceeds limit");
    }
    if (minimum_entry_size != 0 &&
        static_cast<std::uint64_t>(count) * minimum_entry_size > reader.Remaining()) {
        return MakeError(ErrorCode::Corrupt, std::string(what) + " count exceeds payload");
    }
    return count;
}

Result<void> Finish(BinaryReader& reader) {
    if (!reader.IsAtEnd()) {
        return MakeError(ErrorCode::Corrupt, "component payload has trailing bytes");
    }
    return {};
}

Result<void> WriteGuid(BinaryWriter& writer, const AssetGuid& guid) {
    return writer.WriteGuid128(guid);
}

Result<AssetGuid> ReadGuid(BinaryReader& reader) {
    AssetGuid guid;
    PARCEL_TRY_ASSIGN(guid, reader.ReadGuid128());
    return guid;
}

Result<void> WriteLightShadow(BinaryWriter& writer, const LightShadowSettings& value) {
    PARCEL_TRY(writer.WriteF32(value.dimmer));
    PARCEL_TRY(writer.WriteF32(value.fade_distance));
    PARCEL_TRY(writer.WriteF32(value.near_plane));
    PARCEL_TRY(writer.WriteU32(value.resolution));
    PARCEL_TRY(serialize::WriteVec3(writer, value.tint));
    PARCEL_TRY(writer.WriteBool(value.penumbra_tint));
    PARCEL_TRY(WriteEnum(writer, value.update_mode));
    PARCEL_TRY(writer.WriteBool(value.contact_shadows));
    PARCEL_TRY(writer.WriteF32(value.softness));
    PARCEL_TRY(writer.WriteU32(value.blocker_samples));
    PARCEL_TRY(writer.WriteU32(value.filter_samples));
    return {};
}

Result<LightShadowSettings> ReadLightShadow(BinaryReader& reader) {
    LightShadowSettings value;
    PARCEL_TRY_ASSIGN(value.dimmer, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.fade_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.near_plane, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.resolution, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.tint, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.penumbra_tint, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.update_mode, ReadEnum<ShadowUpdateMode>(reader, 2));
    PARCEL_TRY_ASSIGN(value.contact_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.softness, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.blocker_samples, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.filter_samples, reader.ReadU32());
    return value;
}

void AddReference(std::vector<AssetGuid>& out, const AssetGuid& guid) {
    if (!guid.IsZero()) {
        out.push_back(guid);
    }
}

Result<void> CollectScriptReferences(const ScriptComponent& value, std::vector<AssetGuid>& out) {
    AddReference(out, value.script);
    for (const ScriptProperty& property : value.properties.properties) {
        if (property.type == PropertyType::Guid) {
            AddReference(out, property.guid_value);
        }
    }
    return {};
}

Result<void> CollectTransform(std::span<const std::byte>, std::vector<AssetGuid>&) { return {}; }

Result<void> CollectCamera(std::span<const std::byte>, std::vector<AssetGuid>&) { return {}; }

Result<void> CollectLight(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(LightComponent, value, ComponentCodec<LightComponent>::Decode(payload));
    AddReference(out, value.cookie);
    AddReference(out, value.ies);
    return {};
}

Result<void> CollectMeshRenderer(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(MeshRendererComponent, value,
                    ComponentCodec<MeshRendererComponent>::Decode(payload));
    AddReference(out, value.mesh);
    for (const AssetGuid& material : value.materials) {
        AddReference(out, material);
    }
    AddReference(out, value.lightmap_atlas);
    return {};
}

Result<void> CollectSpriteRenderer(std::span<const std::byte> payload,
                                   std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(SpriteRendererComponent, value,
                    ComponentCodec<SpriteRendererComponent>::Decode(payload));
    AddReference(out, value.sprite);
    return {};
}

Result<void> CollectSpriteMask(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(SpriteMaskComponent, value,
                    ComponentCodec<SpriteMaskComponent>::Decode(payload));
    AddReference(out, value.sprite);
    return {};
}

Result<void> CollectPlanarLight(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(PlanarLightComponent, value,
                    ComponentCodec<PlanarLightComponent>::Decode(payload));
    AddReference(out, value.cookie);
    return {};
}

Result<void> CollectPlanarShadowCaster(std::span<const std::byte> payload,
                                       std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(PlanarShadowCasterComponent, value,
                    ComponentCodec<PlanarShadowCasterComponent>::Decode(payload));
    AddReference(out, value.sprite);
    return {};
}

Result<void> CollectPlanarLightSettings(std::span<const std::byte> payload,
                                        std::vector<AssetGuid>&) {
    PARCEL_TRY(ComponentCodec<PlanarLightSettingsComponent>::Decode(payload));
    return {};
}

Result<void> CollectAnimationPlayer(std::span<const std::byte> payload,
                                    std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(AnimationPlayerComponent, value,
                    ComponentCodec<AnimationPlayerComponent>::Decode(payload));
    for (const AssetGuid& clip : value.clips) {
        AddReference(out, clip);
    }
    return {};
}

Result<void> CollectSkin(std::span<const std::byte> payload, std::vector<AssetGuid>&) {
    PARCEL_TRY(ComponentCodec<SkinComponent>::Decode(payload));
    return {};
}

Result<void> CollectMorph(std::span<const std::byte> payload, std::vector<AssetGuid>&) {
    PARCEL_TRY(ComponentCodec<MorphComponent>::Decode(payload));
    return {};
}

Result<void> CollectDecal(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(DecalComponent, value, ComponentCodec<DecalComponent>::Decode(payload));
    AddReference(out, value.albedo);
    AddReference(out, value.normal);
    AddReference(out, value.mask);
    return {};
}

Result<void> CollectProbe(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(ReflectionProbeComponent, value,
                    ComponentCodec<ReflectionProbeComponent>::Decode(payload));
    AddReference(out, value.image);
    return {};
}

Result<void> CollectFog(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(LocalFogVolumeComponent, value,
                    ComponentCodec<LocalFogVolumeComponent>::Decode(payload));
    AddReference(out, value.mask);
    return {};
}

Result<void> CollectAudio(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(AudioSourceComponent, value,
                    ComponentCodec<AudioSourceComponent>::Decode(payload));
    AddReference(out, value.clip);
    return {};
}

Result<void> CollectAudioListener(std::span<const std::byte>, std::vector<AssetGuid>&) {
    return {};
}

Result<void> CollectRigidBody(std::span<const std::byte>, std::vector<AssetGuid>&) { return {}; }

Result<void> CollectCollider(std::span<const std::byte>, std::vector<AssetGuid>&) { return {}; }

Result<void> CollectScript(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(ScriptComponent, value, ComponentCodec<ScriptComponent>::Decode(payload));
    return CollectScriptReferences(value, out);
}

} // namespace

Result<std::vector<std::byte>>
ComponentCodec<TransformComponent>::Encode(const TransformComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(serialize::WriteVec3(writer, value.position));
    PARCEL_TRY(serialize::WriteQuat(writer, value.rotation));
    PARCEL_TRY(serialize::WriteVec3(writer, value.scale));
    PARCEL_TRY(writer.WriteU64(value.parent.value));
    return writer.Release();
}

Result<TransformComponent>
ComponentCodec<TransformComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    TransformComponent value;
    PARCEL_TRY_ASSIGN(value.position, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.rotation, serialize::ReadQuat(reader));
    PARCEL_TRY_ASSIGN(value.scale, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.parent.value, reader.ReadU64());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<CameraComponent>::Encode(const CameraComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.projection));
    PARCEL_TRY(writer.WriteF32(value.yfov));
    PARCEL_TRY(writer.WriteF32(value.aspect));
    PARCEL_TRY(writer.WriteF32(value.near_clip));
    PARCEL_TRY(writer.WriteF32(value.far_clip));
    PARCEL_TRY(writer.WriteF32(value.xmag));
    PARCEL_TRY(writer.WriteF32(value.ymag));
    PARCEL_TRY(serialize::WriteVec4(writer, value.clear_color));
    PARCEL_TRY(writer.WriteU32(value.culling_mask));
    PARCEL_TRY(writer.WriteI32(value.priority));
    return writer.Release();
}

Result<CameraComponent>
ComponentCodec<CameraComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    CameraComponent value;
    PARCEL_TRY_ASSIGN(value.projection, ReadEnum<CameraComponent::Projection>(reader, 1));
    PARCEL_TRY_ASSIGN(value.yfov, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.aspect, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.near_clip, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.far_clip, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.xmag, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.ymag, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.clear_color, serialize::ReadVec4(reader));
    PARCEL_TRY_ASSIGN(value.culling_mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.priority, reader.ReadI32());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<LightComponent>::Encode(const LightComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.type));
    PARCEL_TRY(serialize::WriteVec3(writer, value.color));
    PARCEL_TRY(writer.WriteF32(value.intensity));
    PARCEL_TRY(writer.WriteF32(value.range));
    PARCEL_TRY(writer.WriteF32(value.inner_cone_angle));
    PARCEL_TRY(writer.WriteF32(value.outer_cone_angle));
    PARCEL_TRY(WriteEnum(writer, value.area_shape));
    PARCEL_TRY(writer.WriteF32(value.area_width));
    PARCEL_TRY(writer.WriteF32(value.area_height));
    PARCEL_TRY(writer.WriteF32(value.area_shadow_cone));
    PARCEL_TRY(writer.WriteBool(value.cast_shadows));
    PARCEL_TRY(writer.WriteBool(value.shadow_configured));
    PARCEL_TRY(writer.WriteU16(value.light_layer_mask));
    PARCEL_TRY(WriteEnum(writer, value.cookie_mode));
    PARCEL_TRY(WriteEnum(writer, value.cookie_type));
    PARCEL_TRY(serialize::WriteVec2(writer, value.cookie_scale));
    PARCEL_TRY(serialize::WriteVec2(writer, value.cookie_offset));
    PARCEL_TRY(WriteGuid(writer, value.cookie));
    PARCEL_TRY(WriteGuid(writer, value.ies));
    PARCEL_TRY(writer.WriteBool(value.has_ies));
    PARCEL_TRY(writer.WriteF32(value.ies_cut));
    PARCEL_TRY(WriteLightShadow(writer, value.shadow));
    return writer.Release();
}

Result<LightComponent> ComponentCodec<LightComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    LightComponent value;
    PARCEL_TRY_ASSIGN(value.type, ReadEnum<LightType>(reader, 3));
    PARCEL_TRY_ASSIGN(value.color, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.range, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.inner_cone_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.outer_cone_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.area_shape, ReadEnum<LightAreaShape>(reader, 2));
    PARCEL_TRY_ASSIGN(value.area_width, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.area_height, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.area_shadow_cone, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.cast_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.shadow_configured, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.light_layer_mask, reader.ReadU16());
    PARCEL_TRY_ASSIGN(value.cookie_mode, ReadEnum<LightCookieMode>(reader, 2));
    PARCEL_TRY_ASSIGN(value.cookie_type, ReadEnum<LightCookieType>(reader, 2));
    PARCEL_TRY_ASSIGN(value.cookie_scale, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.cookie_offset, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.cookie, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.ies, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.has_ies, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.ies_cut, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.shadow, ReadLightShadow(reader));
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<MeshRendererComponent>::Encode(const MeshRendererComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.mesh));
    if (value.materials.size() > std::numeric_limits<std::uint32_t>::max()) {
        return MakeError(ErrorCode::InvalidArgument, "too many material references");
    }
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.materials.size())));
    for (const AssetGuid& material : value.materials) {
        PARCEL_TRY(WriteGuid(writer, material));
    }
    if (value.submesh_materials.size() > std::numeric_limits<std::uint32_t>::max()) {
        return MakeError(ErrorCode::InvalidArgument, "too many submesh material indices");
    }
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.submesh_materials.size())));
    for (std::int32_t index : value.submesh_materials) {
        PARCEL_TRY(writer.WriteI32(index));
    }
    PARCEL_TRY(writer.WriteBool(value.cast_shadows));
    PARCEL_TRY(writer.WriteBool(value.receive_shadows));
    PARCEL_TRY(writer.WriteI32(value.sorting_layer));
    PARCEL_TRY(writer.WriteI32(value.sorting_order));
    PARCEL_TRY(writer.WriteI32(value.renderer_priority));
    PARCEL_TRY(writer.WriteU16(value.light_layer_mask));
    PARCEL_TRY(writer.WriteU8(value.decal_layer_mask));
    PARCEL_TRY(WriteGuid(writer, value.lightmap_atlas));
    PARCEL_TRY(serialize::WriteVec4(writer, value.lightmap_st));
    PARCEL_TRY(serialize::WriteVec2(writer, value.lightmap_size));
    return writer.Release();
}

Result<MeshRendererComponent>
ComponentCodec<MeshRendererComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    MeshRendererComponent value;
    PARCEL_TRY_ASSIGN(value.mesh, ReadGuid(reader));
    PARCEL_TRY_DECL(std::uint32_t, material_count, ReadEntryCount(reader, 16, "material"));
    value.materials.reserve(material_count);
    for (std::uint32_t i = 0; i < material_count; ++i) {
        PARCEL_TRY_DECL(AssetGuid, material, ReadGuid(reader));
        value.materials.push_back(material);
    }
    PARCEL_TRY_DECL(std::uint32_t, submesh_count, ReadEntryCount(reader, 4, "submesh"));
    value.submesh_materials.reserve(submesh_count);
    for (std::uint32_t i = 0; i < submesh_count; ++i) {
        PARCEL_TRY_DECL(std::int32_t, index, reader.ReadI32());
        value.submesh_materials.push_back(index);
    }
    PARCEL_TRY_ASSIGN(value.cast_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.receive_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.sorting_layer, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.sorting_order, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.renderer_priority, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.light_layer_mask, reader.ReadU16());
    PARCEL_TRY_ASSIGN(value.decal_layer_mask, reader.ReadU8());
    PARCEL_TRY_ASSIGN(value.lightmap_atlas, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.lightmap_st, serialize::ReadVec4(reader));
    PARCEL_TRY_ASSIGN(value.lightmap_size, serialize::ReadVec2(reader));
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<SpriteRendererComponent>::Encode(const SpriteRendererComponent& value) {
    if (!std::isfinite(value.normal_map_strength)) {
        return MakeError(ErrorCode::InvalidArgument,
                         "sprite renderer normal map strength is invalid");
    }
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.sprite));
    PARCEL_TRY(serialize::WriteVec4(writer, value.color));
    PARCEL_TRY(writer.WriteBool(value.flip_x));
    PARCEL_TRY(writer.WriteBool(value.flip_y));
    PARCEL_TRY(writer.WriteBool(value.alpha_clip));
    PARCEL_TRY(writer.WriteF32(value.alpha_cutoff));
    PARCEL_TRY(writer.WriteI32(value.sorting_layer));
    PARCEL_TRY(writer.WriteI32(value.sorting_order));
    PARCEL_TRY(writer.WriteI32(value.renderer_priority));
    PARCEL_TRY(writer.WriteU16(value.light_layer_mask));
    PARCEL_TRY(writer.WriteBool(value.cast_shadows));
    PARCEL_TRY(writer.WriteBool(value.receive_shadows));
    PARCEL_TRY(writer.WriteU32(kSpriteRendererExtensionMagic));
    PARCEL_TRY(writer.WriteU32(kSpriteRendererExtensionVersion));
    PARCEL_TRY(serialize::WriteVec2(writer, value.size));
    PARCEL_TRY(WriteEnum(writer, value.draw_mode));
    PARCEL_TRY(WriteEnum(writer, value.tile_mode));
    PARCEL_TRY(WriteEnum(writer, value.sort_point));
    PARCEL_TRY(WriteEnum(writer, value.mask_interaction));
    PARCEL_TRY(writer.WriteBool(value.lit));
    PARCEL_TRY(writer.WriteF32(value.normal_map_strength));
    return writer.Release();
}

Result<SpriteRendererComponent>
ComponentCodec<SpriteRendererComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    SpriteRendererComponent value;
    PARCEL_TRY_ASSIGN(value.sprite, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.color, serialize::ReadVec4(reader));
    PARCEL_TRY_ASSIGN(value.flip_x, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.flip_y, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.alpha_clip, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.alpha_cutoff, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.sorting_layer, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.sorting_order, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.renderer_priority, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.light_layer_mask, reader.ReadU16());
    PARCEL_TRY_ASSIGN(value.cast_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.receive_shadows, reader.ReadBool());
    if (!reader.IsAtEnd()) {
        PARCEL_TRY_DECL(std::uint32_t, magic, reader.ReadU32());
        if (magic != kSpriteRendererExtensionMagic) {
            return MakeError(ErrorCode::Corrupt, "sprite renderer extension magic is invalid");
        }
        PARCEL_TRY_DECL(std::uint32_t, version, reader.ReadU32());
        if (version == 0U || version > kSpriteRendererExtensionVersion) {
            return MakeError(ErrorCode::Unsupported,
                             "sprite renderer extension version is unsupported");
        }
        PARCEL_TRY_ASSIGN(value.size, serialize::ReadVec2(reader));
        PARCEL_TRY_ASSIGN(
            value.draw_mode,
            ReadEnum<SpriteDrawMode>(reader, static_cast<std::uint8_t>(SpriteDrawMode::Tiled)));
        PARCEL_TRY_ASSIGN(
            value.tile_mode,
            ReadEnum<SpriteTileMode>(reader, static_cast<std::uint8_t>(SpriteTileMode::Adaptive)));
        PARCEL_TRY_ASSIGN(
            value.sort_point,
            ReadEnum<SpriteSortPoint>(reader, static_cast<std::uint8_t>(SpriteSortPoint::Pivot)));
        if (version >= 2U) {
            PARCEL_TRY_ASSIGN(
                value.mask_interaction,
                ReadEnum<SpriteMaskInteraction>(
                    reader, static_cast<std::uint8_t>(SpriteMaskInteraction::VisibleOutside)));
        }
        if (version >= 3U) {
            PARCEL_TRY_ASSIGN(value.lit, reader.ReadBool());
            PARCEL_TRY_ASSIGN(value.normal_map_strength, reader.ReadF32());
            if (!std::isfinite(value.normal_map_strength)) {
                return MakeError(ErrorCode::Corrupt,
                                 "sprite renderer normal map strength is invalid");
            }
        }
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<PlanarLightComponent>::Encode(const PlanarLightComponent& value) {
    if (value.shape_path.size() > kMaxPlanarShapePoints) {
        return MakeError(ErrorCode::InvalidArgument, "too many planar light shape points");
    }
    if (value.target_sorting_layers.size() > kMaxPlanarTargetSortingLayers) {
        return MakeError(ErrorCode::InvalidArgument, "too many planar light target sorting layers");
    }
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.shape));
    PARCEL_TRY(serialize::WriteVec4(writer, value.color));
    PARCEL_TRY(writer.WriteF32(value.intensity));
    PARCEL_TRY(writer.WriteF32(value.falloff_intensity));
    PARCEL_TRY(writer.WriteF32(value.falloff_distance));
    PARCEL_TRY(writer.WriteF32(value.point_inner_radius));
    PARCEL_TRY(writer.WriteF32(value.point_outer_radius));
    PARCEL_TRY(writer.WriteF32(value.point_inner_angle));
    PARCEL_TRY(writer.WriteF32(value.point_outer_angle));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.shape_path.size())));
    for (const Vec2 point : value.shape_path) {
        PARCEL_TRY(serialize::WriteVec2(writer, point));
    }
    PARCEL_TRY(WriteGuid(writer, value.cookie));
    PARCEL_TRY(writer.WriteI32(value.blend_style));
    PARCEL_TRY(writer.WriteI32(value.light_order));
    PARCEL_TRY(WriteEnum(writer, value.overlap_operation));
    PARCEL_TRY(writer.WriteBool(value.use_normal_map));
    PARCEL_TRY(writer.WriteF32(value.normal_map_distance));
    PARCEL_TRY(writer.WriteBool(value.shadows_enabled));
    PARCEL_TRY(writer.WriteF32(value.shadow_intensity));
    PARCEL_TRY(writer.WriteF32(value.shadow_softness));
    PARCEL_TRY(writer.WriteF32(value.shadow_softness_falloff));
    PARCEL_TRY(writer.WriteBool(value.volumetric_enabled));
    PARCEL_TRY(writer.WriteF32(value.volume_intensity));
    PARCEL_TRY(writer.WriteBool(value.volumetric_shadows));
    PARCEL_TRY(writer.WriteF32(value.shadow_volume_intensity));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.target_sorting_layers.size())));
    for (const std::int32_t layer : value.target_sorting_layers) {
        PARCEL_TRY(writer.WriteI32(layer));
    }
    PARCEL_TRY(writer.WriteU16(value.light_layer_mask));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<PlanarLightComponent>
ComponentCodec<PlanarLightComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PlanarLightComponent value;
    PARCEL_TRY_ASSIGN(value.shape, ReadBoundedEnum<PlanarLightShape>(reader, 1, 4));
    PARCEL_TRY_ASSIGN(value.color, serialize::ReadVec4(reader));
    PARCEL_TRY_ASSIGN(value.intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.falloff_intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.falloff_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.point_inner_radius, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.point_outer_radius, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.point_inner_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.point_outer_angle, reader.ReadF32());
    PARCEL_TRY_DECL(std::uint32_t, shape_count,
                    ReadEntryCount(reader, 8, "planar light shape point"));
    if (shape_count > kMaxPlanarShapePoints) {
        return MakeError(ErrorCode::Corrupt, "planar light shape point count exceeds limit");
    }
    value.shape_path.reserve(shape_count);
    for (std::uint32_t index = 0; index < shape_count; ++index) {
        PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
        value.shape_path.push_back(point);
    }
    PARCEL_TRY_ASSIGN(value.cookie, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.blend_style, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.light_order, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.overlap_operation, ReadEnum<PlanarLightOverlapOperation>(reader, 1));
    PARCEL_TRY_ASSIGN(value.use_normal_map, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.normal_map_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.shadows_enabled, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.shadow_intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.shadow_softness, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.shadow_softness_falloff, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.volumetric_enabled, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.volume_intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.volumetric_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.shadow_volume_intensity, reader.ReadF32());
    PARCEL_TRY_DECL(std::uint32_t, target_count,
                    ReadEntryCount(reader, 4, "planar light target sorting layer"));
    if (target_count > kMaxPlanarTargetSortingLayers) {
        return MakeError(ErrorCode::Corrupt,
                         "planar light target sorting layer count exceeds limit");
    }
    value.target_sorting_layers.reserve(target_count);
    for (std::uint32_t index = 0; index < target_count; ++index) {
        PARCEL_TRY_DECL(std::int32_t, layer, reader.ReadI32());
        value.target_sorting_layers.push_back(layer);
    }
    PARCEL_TRY_ASSIGN(value.light_layer_mask, reader.ReadU16());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<PlanarShadowCasterComponent>::Encode(const PlanarShadowCasterComponent& value) {
    if (value.shape_path.size() > kMaxPlanarShapePoints) {
        return MakeError(ErrorCode::InvalidArgument, "too many planar shadow caster shape points");
    }
    if (value.target_sorting_layers.size() > kMaxPlanarTargetSortingLayers) {
        return MakeError(ErrorCode::InvalidArgument,
                         "too many planar shadow caster target sorting layers");
    }
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.sprite));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.shape_path.size())));
    for (const Vec2 point : value.shape_path) {
        PARCEL_TRY(serialize::WriteVec2(writer, point));
    }
    PARCEL_TRY(writer.WriteF32(value.alpha_cutoff));
    PARCEL_TRY(writer.WriteBool(value.casts_shadows));
    PARCEL_TRY(writer.WriteBool(value.self_shadows));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.target_sorting_layers.size())));
    for (const std::int32_t layer : value.target_sorting_layers) {
        PARCEL_TRY(writer.WriteI32(layer));
    }
    PARCEL_TRY(writer.WriteU16(value.light_layer_mask));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<PlanarShadowCasterComponent>
ComponentCodec<PlanarShadowCasterComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PlanarShadowCasterComponent value;
    PARCEL_TRY_ASSIGN(value.sprite, ReadGuid(reader));
    PARCEL_TRY_DECL(std::uint32_t, shape_count,
                    ReadEntryCount(reader, 8, "planar shadow caster shape point"));
    if (shape_count > kMaxPlanarShapePoints) {
        return MakeError(ErrorCode::Corrupt,
                         "planar shadow caster shape point count exceeds limit");
    }
    value.shape_path.reserve(shape_count);
    for (std::uint32_t index = 0; index < shape_count; ++index) {
        PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
        value.shape_path.push_back(point);
    }
    PARCEL_TRY_ASSIGN(value.alpha_cutoff, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.casts_shadows, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.self_shadows, reader.ReadBool());
    PARCEL_TRY_DECL(std::uint32_t, target_count,
                    ReadEntryCount(reader, 4, "planar shadow caster target sorting layer"));
    if (target_count > kMaxPlanarTargetSortingLayers) {
        return MakeError(ErrorCode::Corrupt,
                         "planar shadow caster target sorting layer count exceeds limit");
    }
    value.target_sorting_layers.reserve(target_count);
    for (std::uint32_t index = 0; index < target_count; ++index) {
        PARCEL_TRY_DECL(std::int32_t, layer, reader.ReadI32());
        value.target_sorting_layers.push_back(layer);
    }
    PARCEL_TRY_ASSIGN(value.light_layer_mask, reader.ReadU16());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<PlanarLightSettingsComponent>::Encode(const PlanarLightSettingsComponent& value) {
    BinaryWriter writer;
    for (const PlanarLightStyle& style : value.styles) {
        PARCEL_TRY(writer.WriteBool(style.enabled));
        PARCEL_TRY(WriteEnum(writer, style.blend_mode));
        PARCEL_TRY(WriteEnum(writer, style.mask_channel));
    }
    return writer.Release();
}

Result<PlanarLightSettingsComponent>
ComponentCodec<PlanarLightSettingsComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PlanarLightSettingsComponent value;
    for (PlanarLightStyle& style : value.styles) {
        PARCEL_TRY_ASSIGN(style.enabled, reader.ReadBool());
        PARCEL_TRY_ASSIGN(style.blend_mode, ReadEnum<PlanarLightBlendMode>(reader, 2));
        PARCEL_TRY_ASSIGN(style.mask_channel, ReadEnum<PlanarLightMaskChannel>(reader, 8));
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<SpriteMaskComponent>::Encode(const SpriteMaskComponent& value) {
    if (!std::isfinite(value.alpha_cutoff) || value.alpha_cutoff < 0.0f ||
        value.alpha_cutoff > 1.0f) {
        return MakeError(ErrorCode::InvalidArgument, "sprite mask alpha cutoff is invalid");
    }
    if (value.front_range < 0 || value.back_range < 0) {
        return MakeError(ErrorCode::InvalidArgument, "sprite mask range is negative");
    }
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.sprite));
    PARCEL_TRY(writer.WriteF32(value.alpha_cutoff));
    PARCEL_TRY(writer.WriteI32(value.front_range));
    PARCEL_TRY(writer.WriteI32(value.back_range));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<SpriteMaskComponent>
ComponentCodec<SpriteMaskComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    SpriteMaskComponent value;
    PARCEL_TRY_ASSIGN(value.sprite, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.alpha_cutoff, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.front_range, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.back_range, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    if (!std::isfinite(value.alpha_cutoff) || value.alpha_cutoff < 0.0f ||
        value.alpha_cutoff > 1.0f) {
        return MakeError(ErrorCode::Corrupt, "sprite mask alpha cutoff is invalid");
    }
    if (value.front_range < 0 || value.back_range < 0) {
        return MakeError(ErrorCode::Corrupt, "sprite mask range is negative");
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<AnimationPlayerComponent>::Encode(const AnimationPlayerComponent& value) {
    if (value.clips.size() > kMaxComponentEntries) {
        return MakeError(ErrorCode::InvalidArgument, "animation clip count exceeds limit");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.clips.size())));
    for (const AssetGuid& clip : value.clips) {
        PARCEL_TRY(WriteGuid(writer, clip));
    }
    return writer.Release();
}

Result<AnimationPlayerComponent>
ComponentCodec<AnimationPlayerComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, count, ReadEntryCount(reader, 16, "animation clip"));
    AnimationPlayerComponent value;
    value.clips.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        PARCEL_TRY_DECL(AssetGuid, clip, ReadGuid(reader));
        value.clips.push_back(clip);
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<SkinComponent>::Encode(const SkinComponent& value) {
    if (value.joints.size() != value.inverse_bind_matrices.size()) {
        return MakeError(ErrorCode::InvalidArgument,
                         "skin joint and inverse bind matrix counts differ");
    }
    if (value.joints.size() > 65536) {
        return MakeError(ErrorCode::InvalidArgument, "skin joint count exceeds limit");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.joints.size())));
    for (std::size_t index = 0; index < value.joints.size(); ++index) {
        if (value.joints[index].IsRoot()) {
            return MakeError(ErrorCode::InvalidArgument, "skin joint entity is invalid");
        }
        for (float element : value.inverse_bind_matrices[index].m) {
            if (!std::isfinite(element)) {
                return MakeError(ErrorCode::InvalidArgument, "skin inverse bind matrix is invalid");
            }
        }
        PARCEL_TRY(writer.WriteU64(value.joints[index].value));
        PARCEL_TRY(serialize::WriteMat4(writer, value.inverse_bind_matrices[index]));
    }
    return writer.Release();
}

Result<SkinComponent> ComponentCodec<SkinComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, count, ReadEntryCount(reader, 72, "skin joint"));
    if (count == 0 || count > 65536) {
        return MakeError(ErrorCode::Corrupt, "skin component joint count is invalid");
    }
    SkinComponent value;
    value.joints.resize(count);
    value.inverse_bind_matrices.resize(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        PARCEL_TRY_ASSIGN(value.joints[index].value, reader.ReadU64());
        if (value.joints[index].IsRoot()) {
            return MakeError(ErrorCode::Corrupt, "skin joint entity is invalid");
        }
        PARCEL_TRY_ASSIGN(value.inverse_bind_matrices[index], serialize::ReadMat4(reader));
        for (float element : value.inverse_bind_matrices[index].m) {
            if (!std::isfinite(element)) {
                return MakeError(ErrorCode::Corrupt, "skin inverse bind matrix is invalid");
            }
        }
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<MorphComponent>::Encode(const MorphComponent& value) {
    if (value.weights.size() > kMaxMorphWeights) {
        return MakeError(ErrorCode::InvalidArgument, "morph weight count exceeds limit");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.weights.size())));
    for (float weight : value.weights) {
        if (!std::isfinite(weight)) {
            return MakeError(ErrorCode::InvalidArgument, "morph weight is invalid");
        }
        PARCEL_TRY(writer.WriteF32(weight));
    }
    return writer.Release();
}

Result<MorphComponent> ComponentCodec<MorphComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, count, ReadEntryCount(reader, 4, "morph weight"));
    if (count > kMaxMorphWeights) {
        return MakeError(ErrorCode::Corrupt, "morph weight count exceeds limit");
    }
    MorphComponent value;
    value.weights.resize(count);
    for (float& weight : value.weights) {
        PARCEL_TRY_ASSIGN(weight, reader.ReadF32());
        if (!std::isfinite(weight)) {
            return MakeError(ErrorCode::Corrupt, "morph weight is invalid");
        }
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<DecalComponent>::Encode(const DecalComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.albedo));
    PARCEL_TRY(WriteGuid(writer, value.normal));
    PARCEL_TRY(WriteGuid(writer, value.mask));
    PARCEL_TRY(serialize::WriteVec3(writer, value.position));
    PARCEL_TRY(serialize::WriteVec3(writer, value.rotation));
    PARCEL_TRY(serialize::WriteVec3(writer, value.size));
    PARCEL_TRY(serialize::WriteVec4(writer, value.base_color));
    PARCEL_TRY(writer.WriteF32(value.opacity));
    PARCEL_TRY(writer.WriteF32(value.angle_fade));
    PARCEL_TRY(writer.WriteF32(value.normal_blend));
    PARCEL_TRY(writer.WriteF32(value.metallic));
    PARCEL_TRY(writer.WriteF32(value.ambient_occlusion));
    PARCEL_TRY(writer.WriteF32(value.roughness));
    PARCEL_TRY(writer.WriteU32(value.layer_mask));
    PARCEL_TRY(writer.WriteU32(value.channel_mask));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<DecalComponent> ComponentCodec<DecalComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    DecalComponent value;
    PARCEL_TRY_ASSIGN(value.albedo, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.normal, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.mask, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.position, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.rotation, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.size, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.base_color, serialize::ReadVec4(reader));
    PARCEL_TRY_ASSIGN(value.opacity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.angle_fade, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.normal_blend, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.metallic, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.ambient_occlusion, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.roughness, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.layer_mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.channel_mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<ReflectionProbeComponent>::Encode(const ReflectionProbeComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.image));
    PARCEL_TRY(serialize::WriteVec3(writer, value.position));
    PARCEL_TRY(serialize::WriteVec3(writer, value.rotation));
    PARCEL_TRY(serialize::WriteVec3(writer, value.box_extents));
    PARCEL_TRY(writer.WriteF32(value.blend_distance));
    PARCEL_TRY(writer.WriteF32(value.intensity));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<ReflectionProbeComponent>
ComponentCodec<ReflectionProbeComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    ReflectionProbeComponent value;
    PARCEL_TRY_ASSIGN(value.image, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.position, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.rotation, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.box_extents, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.blend_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<LocalFogVolumeComponent>::Encode(const LocalFogVolumeComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteBool(value.enabled));
    PARCEL_TRY(WriteEnum(writer, value.shape));
    PARCEL_TRY(serialize::WriteVec3(writer, value.center));
    PARCEL_TRY(serialize::WriteVec3(writer, value.rotation));
    PARCEL_TRY(serialize::WriteVec3(writer, value.size));
    PARCEL_TRY(serialize::WriteVec3(writer, value.albedo));
    PARCEL_TRY(writer.WriteF32(value.mean_free_path));
    PARCEL_TRY(writer.WriteF32(value.anisotropy));
    PARCEL_TRY(serialize::WriteVec3(writer, value.positive_fade));
    PARCEL_TRY(serialize::WriteVec3(writer, value.negative_fade));
    PARCEL_TRY(writer.WriteBool(value.invert_fade));
    PARCEL_TRY(WriteEnum(writer, value.falloff));
    PARCEL_TRY(writer.WriteF32(value.distance_fade_start));
    PARCEL_TRY(writer.WriteF32(value.distance_fade_end));
    PARCEL_TRY(WriteGuid(writer, value.mask));
    PARCEL_TRY(serialize::WriteVec3(writer, value.mask_tiling));
    PARCEL_TRY(serialize::WriteVec3(writer, value.mask_scroll));
    PARCEL_TRY(WriteEnum(writer, value.mask_plane));
    PARCEL_TRY(writer.WriteF32(value.mask_intensity));
    PARCEL_TRY(writer.WriteBool(value.mask_invert));
    return writer.Release();
}

Result<LocalFogVolumeComponent>
ComponentCodec<LocalFogVolumeComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    LocalFogVolumeComponent value;
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.shape, ReadEnum<LocalFogShape>(reader, 1));
    PARCEL_TRY_ASSIGN(value.center, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.rotation, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.size, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.albedo, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.mean_free_path, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.anisotropy, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.positive_fade, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.negative_fade, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.invert_fade, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.falloff, ReadEnum<LocalFogFalloff>(reader, 1));
    PARCEL_TRY_ASSIGN(value.distance_fade_start, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.distance_fade_end, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.mask, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.mask_tiling, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.mask_scroll, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.mask_plane, ReadEnum<LocalFogMaskPlane>(reader, 2));
    PARCEL_TRY_ASSIGN(value.mask_intensity, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.mask_invert, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<AudioSourceComponent>::Encode(const AudioSourceComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.clip));
    PARCEL_TRY(writer.WriteF32(value.volume));
    PARCEL_TRY(writer.WriteF32(value.pitch));
    PARCEL_TRY(writer.WriteBool(value.loop));
    PARCEL_TRY(writer.WriteBool(value.play_on_awake));
    PARCEL_TRY(writer.WriteBool(value.spatial));
    PARCEL_TRY(writer.WriteF32(value.min_distance));
    PARCEL_TRY(writer.WriteF32(value.max_distance));
    PARCEL_TRY(WriteEnum(writer, value.rolloff));
    return writer.Release();
}

Result<AudioSourceComponent>
ComponentCodec<AudioSourceComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    AudioSourceComponent value;
    PARCEL_TRY_ASSIGN(value.clip, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.volume, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.pitch, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.loop, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.play_on_awake, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.spatial, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.min_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.rolloff, ReadEnum<AudioRolloffMode>(reader, 1));
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<AudioSourceMixComponent>::Encode(const AudioSourceMixComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.bus));
    PARCEL_TRY(writer.WriteI32(value.priority));
    PARCEL_TRY(writer.WriteBool(value.occlusion_enabled));
    PARCEL_TRY(writer.WriteF32(value.occlusion_gain));
    PARCEL_TRY(writer.WriteF32(value.occlusion_low_pass_gain));
    PARCEL_TRY(writer.WriteF32(value.occlusion_low_pass_gain_high_frequency));
    return writer.Release();
}

Result<AudioSourceMixComponent>
ComponentCodec<AudioSourceMixComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    AudioSourceMixComponent value;
    PARCEL_TRY_ASSIGN(value.bus, ReadEnum<AudioBus>(reader, 3));
    PARCEL_TRY_ASSIGN(value.priority, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.occlusion_enabled, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.occlusion_gain, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.occlusion_low_pass_gain, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.occlusion_low_pass_gain_high_frequency, reader.ReadF32());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<AudioReverbZoneComponent>::Encode(const AudioReverbZoneComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(serialize::WriteVec3(writer, value.half_extents));
    PARCEL_TRY(WriteEnum(writer, value.preset));
    PARCEL_TRY(writer.WriteI32(value.priority));
    PARCEL_TRY(writer.WriteF32(value.transition_seconds));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<AudioReverbZoneComponent>
ComponentCodec<AudioReverbZoneComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    AudioReverbZoneComponent value;
    PARCEL_TRY_ASSIGN(value.half_extents, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.preset, ReadEnum<AudioReverbPreset>(reader, 5));
    PARCEL_TRY_ASSIGN(value.priority, reader.ReadI32());
    PARCEL_TRY_ASSIGN(value.transition_seconds, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<AudioListenerComponent>::Encode(const AudioListenerComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<AudioListenerComponent>
ComponentCodec<AudioListenerComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    AudioListenerComponent value;
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<RigidBodyComponent>::Encode(const RigidBodyComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.motion_type));
    PARCEL_TRY(writer.WriteF32(value.mass));
    PARCEL_TRY(writer.WriteF32(value.drag));
    PARCEL_TRY(writer.WriteF32(value.angular_drag));
    PARCEL_TRY(writer.WriteBool(value.use_gravity));
    PARCEL_TRY(writer.WriteU32(value.constraints));
    PARCEL_TRY(WriteEnum(writer, value.interpolation));
    return writer.Release();
}

Result<RigidBodyComponent>
ComponentCodec<RigidBodyComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    RigidBodyComponent value;
    PARCEL_TRY_ASSIGN(value.motion_type, ReadEnum<MotionType>(reader, 2));
    PARCEL_TRY_ASSIGN(value.mass, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.drag, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.angular_drag, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.use_gravity, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.constraints, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.interpolation, ReadEnum<RigidBodyInterpolation>(reader, 2));
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<ColliderComponent>::Encode(const ColliderComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.shape));
    PARCEL_TRY(serialize::WriteVec3(writer, value.size));
    PARCEL_TRY(serialize::WriteVec3(writer, value.center));
    PARCEL_TRY(writer.WriteBool(value.trigger));
    PARCEL_TRY(writer.WriteF32(value.friction));
    PARCEL_TRY(writer.WriteF32(value.restitution));
    PARCEL_TRY(writer.WriteU32(value.layer));
    PARCEL_TRY(writer.WriteU32(value.mask));
    return writer.Release();
}

Result<ColliderComponent>
ComponentCodec<ColliderComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    ColliderComponent value;
    PARCEL_TRY_ASSIGN(value.shape, ReadEnum<ColliderShape>(reader, 4));
    PARCEL_TRY_ASSIGN(value.size, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.center, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.trigger, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.friction, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.restitution, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.layer, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.mask, reader.ReadU32());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<MeshCollisionSettingsComponent>::Encode(
    const MeshCollisionSettingsComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteBool(value.double_sided));
    PARCEL_TRY(writer.WriteBool(value.convex));
    PARCEL_TRY(writer.WriteBool(value.walkable));
    return writer.Release();
}

Result<MeshCollisionSettingsComponent>
ComponentCodec<MeshCollisionSettingsComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    MeshCollisionSettingsComponent value;
    PARCEL_TRY_ASSIGN(value.double_sided, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.convex, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.walkable, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<CompoundColliderComponent>::Encode(const CompoundColliderComponent& value) {
    if (value.parts.size() > kMaxCompoundColliderParts) {
        return MakeError(ErrorCode::InvalidArgument, "too many compound collider parts");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.parts.size())));
    for (const CompoundColliderPart& part : value.parts) {
        if (part.vertices.size() > kMaxCompoundPartVertices) {
            return MakeError(ErrorCode::InvalidArgument, "too many compound part vertices");
        }
        PARCEL_TRY(WriteEnum(writer, part.shape));
        PARCEL_TRY(serialize::WriteVec3(writer, part.center));
        PARCEL_TRY(serialize::WriteQuat(writer, part.rotation));
        PARCEL_TRY(serialize::WriteVec3(writer, part.size));
        PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(part.vertices.size())));
        for (const Vec3 vertex : part.vertices) {
            PARCEL_TRY(serialize::WriteVec3(writer, vertex));
        }
    }
    PARCEL_TRY(writer.WriteU64(value.revision));
    PARCEL_TRY(writer.WriteBool(value.trigger));
    PARCEL_TRY(writer.WriteF32(value.friction));
    PARCEL_TRY(writer.WriteF32(value.restitution));
    PARCEL_TRY(writer.WriteU32(value.layer));
    PARCEL_TRY(writer.WriteU32(value.mask));
    return writer.Release();
}

Result<CompoundColliderComponent>
ComponentCodec<CompoundColliderComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, part_count,
                    ReadEntryCount(reader, 45, "compound collider part"));
    if (part_count > kMaxCompoundColliderParts) {
        return MakeError(ErrorCode::Corrupt, "compound collider part count exceeds limit");
    }
    CompoundColliderComponent value;
    value.parts.reserve(part_count);
    for (std::uint32_t index = 0; index < part_count; ++index) {
        CompoundColliderPart part;
        PARCEL_TRY_ASSIGN(part.shape, ReadEnum<CompoundPartShape>(reader, 3));
        PARCEL_TRY_ASSIGN(part.center, serialize::ReadVec3(reader));
        PARCEL_TRY_ASSIGN(part.rotation, serialize::ReadQuat(reader));
        PARCEL_TRY_ASSIGN(part.size, serialize::ReadVec3(reader));
        PARCEL_TRY_DECL(std::uint32_t, vertex_count,
                        ReadEntryCount(reader, 12, "compound part vertex"));
        if (vertex_count > kMaxCompoundPartVertices) {
            return MakeError(ErrorCode::Corrupt, "compound part vertex count exceeds limit");
        }
        part.vertices.reserve(vertex_count);
        for (std::uint32_t vertex = 0; vertex < vertex_count; ++vertex) {
            PARCEL_TRY_DECL(Vec3, point, serialize::ReadVec3(reader));
            part.vertices.push_back(point);
        }
        value.parts.push_back(part);
    }
    PARCEL_TRY_ASSIGN(value.revision, reader.ReadU64());
    PARCEL_TRY_ASSIGN(value.trigger, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.friction, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.restitution, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.layer, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.mask, reader.ReadU32());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<CharacterControllerComponent>::Encode(const CharacterControllerComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteF32(value.radius));
    PARCEL_TRY(writer.WriteF32(value.height));
    PARCEL_TRY(writer.WriteF32(value.mass));
    PARCEL_TRY(writer.WriteF32(value.max_strength));
    PARCEL_TRY(writer.WriteF32(value.max_slope_angle));
    PARCEL_TRY(writer.WriteU32(value.mask));
    PARCEL_TRY(writer.WriteBool(value.use_gravity));
    return writer.Release();
}

Result<CharacterControllerComponent>
ComponentCodec<CharacterControllerComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    CharacterControllerComponent value;
    PARCEL_TRY_ASSIGN(value.radius, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.height, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.mass, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_strength, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_slope_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.use_gravity, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>> ComponentCodec<JointComponent>::Encode(const JointComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU64(value.connected.value));
    PARCEL_TRY(WriteEnum(writer, value.kind));
    PARCEL_TRY(serialize::WriteVec3(writer, value.anchor_a));
    PARCEL_TRY(serialize::WriteVec3(writer, value.anchor_b));
    PARCEL_TRY(serialize::WriteVec3(writer, value.axis));
    PARCEL_TRY(writer.WriteF32(value.min_distance));
    PARCEL_TRY(writer.WriteF32(value.max_distance));
    PARCEL_TRY(writer.WriteF32(value.min_angle));
    PARCEL_TRY(writer.WriteF32(value.max_angle));
    return writer.Release();
}

Result<JointComponent> ComponentCodec<JointComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    JointComponent value;
    PARCEL_TRY_ASSIGN(value.connected.value, reader.ReadU64());
    PARCEL_TRY_ASSIGN(value.kind, ReadEnum<JointKind>(reader, 2));
    PARCEL_TRY_ASSIGN(value.anchor_a, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.anchor_b, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.axis, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.min_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.min_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_angle, reader.ReadF32());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<RigidBody2DComponent>::Encode(const RigidBody2DComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.motion_type));
    PARCEL_TRY(writer.WriteF32(value.mass));
    PARCEL_TRY(writer.WriteF32(value.gravity_scale));
    PARCEL_TRY(writer.WriteF32(value.linear_damping));
    PARCEL_TRY(writer.WriteF32(value.angular_damping));
    PARCEL_TRY(writer.WriteBool(value.fixed_rotation));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    PARCEL_TRY(writer.WriteBool(value.continuous));
    return writer.Release();
}

Result<RigidBody2DComponent>
ComponentCodec<RigidBody2DComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    RigidBody2DComponent value;
    PARCEL_TRY_ASSIGN(value.motion_type, ReadEnum<MotionType>(reader, 2));
    PARCEL_TRY_ASSIGN(value.mass, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.gravity_scale, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.linear_damping, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.angular_damping, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.fixed_rotation, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    if (!reader.IsAtEnd()) {
        PARCEL_TRY_ASSIGN(value.continuous, reader.ReadBool());
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<Collider2DComponent>::Encode(const Collider2DComponent& value) {
    if (value.points.size() > kMaxCollider2DPoints) {
        return MakeError(ErrorCode::InvalidArgument, "too many collider2d points");
    }
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.shape));
    PARCEL_TRY(serialize::WriteVec2(writer, value.size));
    PARCEL_TRY(writer.WriteF32(value.radius));
    PARCEL_TRY(serialize::WriteVec2(writer, value.offset));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.points.size())));
    for (const Vec2 point : value.points) {
        PARCEL_TRY(serialize::WriteVec2(writer, point));
    }
    PARCEL_TRY(writer.WriteBool(value.trigger));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    PARCEL_TRY(writer.WriteF32(value.friction));
    PARCEL_TRY(writer.WriteF32(value.restitution));
    PARCEL_TRY(writer.WriteU32(value.layer));
    PARCEL_TRY(writer.WriteU32(value.mask));
    PARCEL_TRY(writer.WriteBool(value.one_way));
    return writer.Release();
}

Result<Collider2DComponent>
ComponentCodec<Collider2DComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    Collider2DComponent value;
    PARCEL_TRY_ASSIGN(value.shape, ReadEnum<Collider2DShape>(reader, 5));
    PARCEL_TRY_ASSIGN(value.size, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.radius, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.offset, serialize::ReadVec2(reader));
    PARCEL_TRY_DECL(std::uint32_t, point_count, ReadEntryCount(reader, 8, "collider2d point"));
    if (point_count > kMaxCollider2DPoints) {
        return MakeError(ErrorCode::Corrupt, "collider2d point count exceeds limit");
    }
    value.points.reserve(point_count);
    for (std::uint32_t index = 0; index < point_count; ++index) {
        PARCEL_TRY_DECL(Vec2, point, serialize::ReadVec2(reader));
        value.points.push_back(point);
    }
    PARCEL_TRY_ASSIGN(value.trigger, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.friction, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.restitution, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.layer, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.mask, reader.ReadU32());
    if (!reader.IsAtEnd()) {
        PARCEL_TRY_ASSIGN(value.one_way, reader.ReadBool());
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<WheeledVehicle2DComponent>::Encode(const WheeledVehicle2DComponent& value) {
    if (value.wheels.size() > 64) {
        return MakeError(ErrorCode::InvalidArgument, "too many wheeled vehicle 2d wheels");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.wheels.size())));
    for (const WheeledVehicle2DWheelComponent& wheel : value.wheels) {
        PARCEL_TRY(writer.WriteU64(wheel.wheel.value));
        PARCEL_TRY(serialize::WriteVec2(writer, wheel.anchor_a));
        PARCEL_TRY(serialize::WriteVec2(writer, wheel.anchor_b));
        PARCEL_TRY(serialize::WriteVec2(writer, wheel.axis));
        PARCEL_TRY(writer.WriteF32(wheel.frequency));
        PARCEL_TRY(writer.WriteF32(wheel.damping));
        PARCEL_TRY(writer.WriteBool(wheel.enable_limit));
        PARCEL_TRY(writer.WriteF32(wheel.min_limit));
        PARCEL_TRY(writer.WriteF32(wheel.max_limit));
        PARCEL_TRY(writer.WriteBool(wheel.enable_motor));
        PARCEL_TRY(writer.WriteF32(wheel.max_motor_torque));
        PARCEL_TRY(writer.WriteBool(wheel.drive));
    }
    PARCEL_TRY(writer.WriteF32(value.motor_speed));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<WheeledVehicle2DComponent>
ComponentCodec<WheeledVehicle2DComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, wheel_count,
                    ReadEntryCount(reader, 8, "wheeled vehicle 2d wheel"));
    if (wheel_count > 64) {
        return MakeError(ErrorCode::Corrupt, "wheeled vehicle 2d wheel count exceeds limit");
    }
    WheeledVehicle2DComponent value;
    value.wheels.reserve(wheel_count);
    for (std::uint32_t index = 0; index < wheel_count; ++index) {
        WheeledVehicle2DWheelComponent wheel;
        PARCEL_TRY_ASSIGN(wheel.wheel.value, reader.ReadU64());
        PARCEL_TRY_ASSIGN(wheel.anchor_a, serialize::ReadVec2(reader));
        PARCEL_TRY_ASSIGN(wheel.anchor_b, serialize::ReadVec2(reader));
        PARCEL_TRY_ASSIGN(wheel.axis, serialize::ReadVec2(reader));
        PARCEL_TRY_ASSIGN(wheel.frequency, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.damping, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.enable_limit, reader.ReadBool());
        PARCEL_TRY_ASSIGN(wheel.min_limit, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.max_limit, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.enable_motor, reader.ReadBool());
        PARCEL_TRY_ASSIGN(wheel.max_motor_torque, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.drive, reader.ReadBool());
        value.wheels.push_back(wheel);
    }
    PARCEL_TRY_ASSIGN(value.motor_speed, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<Joint2DComponent>::Encode(const Joint2DComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU64(value.connected.value));
    PARCEL_TRY(WriteEnum(writer, value.kind));
    PARCEL_TRY(serialize::WriteVec2(writer, value.anchor_a));
    PARCEL_TRY(serialize::WriteVec2(writer, value.anchor_b));
    PARCEL_TRY(serialize::WriteVec2(writer, value.axis));
    PARCEL_TRY(writer.WriteF32(value.length));
    PARCEL_TRY(writer.WriteBool(value.enable_limit));
    PARCEL_TRY(writer.WriteF32(value.min_limit));
    PARCEL_TRY(writer.WriteF32(value.max_limit));
    PARCEL_TRY(writer.WriteBool(value.enable_motor));
    PARCEL_TRY(writer.WriteF32(value.motor_speed));
    PARCEL_TRY(writer.WriteF32(value.max_motor_force));
    PARCEL_TRY(writer.WriteF32(value.frequency));
    PARCEL_TRY(writer.WriteF32(value.damping));
    PARCEL_TRY(writer.WriteBool(value.collide_connected));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<Joint2DComponent>
ComponentCodec<Joint2DComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    Joint2DComponent value;
    PARCEL_TRY_ASSIGN(value.connected.value, reader.ReadU64());
    PARCEL_TRY_ASSIGN(value.kind, ReadEnum<Joint2DKind>(reader, 4));
    PARCEL_TRY_ASSIGN(value.anchor_a, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.anchor_b, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.axis, serialize::ReadVec2(reader));
    PARCEL_TRY_ASSIGN(value.length, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enable_limit, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.min_limit, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_limit, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enable_motor, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.motor_speed, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_motor_force, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.frequency, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.damping, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.collide_connected, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<WheeledVehicleComponent>::Encode(const WheeledVehicleComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU64(value.chassis.value));
    if (value.wheels.size() > std::numeric_limits<std::uint32_t>::max()) {
        return MakeError(ErrorCode::InvalidArgument, "too many vehicle wheels");
    }
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.wheels.size())));
    for (const WheeledVehicleWheelComponent& wheel : value.wheels) {
        PARCEL_TRY(serialize::WriteVec3(writer, wheel.position));
        PARCEL_TRY(writer.WriteF32(wheel.radius));
        PARCEL_TRY(writer.WriteF32(wheel.width));
        PARCEL_TRY(writer.WriteF32(wheel.suspension_min_length));
        PARCEL_TRY(writer.WriteF32(wheel.suspension_max_length));
        PARCEL_TRY(writer.WriteBool(wheel.steerable));
    }
    PARCEL_TRY(serialize::WriteVec3(writer, value.up));
    PARCEL_TRY(serialize::WriteVec3(writer, value.forward));
    PARCEL_TRY(writer.WriteF32(value.max_pitch_roll_angle));
    PARCEL_TRY(writer.WriteF32(value.max_engine_torque));
    PARCEL_TRY(writer.WriteU32(kWheeledVehicleTuningMagic));
    PARCEL_TRY(writer.WriteU32(kWheeledVehicleTuningVersion));
    for (const WheeledVehicleWheelComponent& wheel : value.wheels) {
        PARCEL_TRY(writer.WriteF32(wheel.max_steer_angle));
        PARCEL_TRY(writer.WriteF32(wheel.brake_torque));
        PARCEL_TRY(writer.WriteF32(wheel.handbrake_torque));
        PARCEL_TRY(writer.WriteF32(wheel.suspension_frequency));
        PARCEL_TRY(writer.WriteF32(wheel.suspension_damping));
        PARCEL_TRY(writer.WriteF32(wheel.tire_friction));
    }
    PARCEL_TRY(writer.WriteF32(value.engine_idle_rpm));
    PARCEL_TRY(writer.WriteF32(value.engine_max_rpm));
    PARCEL_TRY(writer.WriteF32(value.differential_torque_split));
    PARCEL_TRY(writer.WriteF32(value.anti_roll_bar_stiffness));
    if (value.engine_torque_curve.size() > kMaxComponentEntries) {
        return MakeError(ErrorCode::InvalidArgument, "too many vehicle torque points");
    }
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.engine_torque_curve.size())));
    for (const WheeledVehicleTorquePointComponent& point : value.engine_torque_curve) {
        PARCEL_TRY(writer.WriteF32(point.rpm));
        PARCEL_TRY(writer.WriteF32(point.torque_ratio));
    }
    return writer.Release();
}

Result<WheeledVehicleComponent>
ComponentCodec<WheeledVehicleComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    WheeledVehicleComponent value;
    PARCEL_TRY_ASSIGN(value.chassis.value, reader.ReadU64());
    PARCEL_TRY_DECL(std::uint32_t, wheel_count, ReadEntryCount(reader, 29, "vehicle wheel"));
    value.wheels.reserve(wheel_count);
    for (std::uint32_t i = 0; i < wheel_count; ++i) {
        WheeledVehicleWheelComponent wheel;
        PARCEL_TRY_ASSIGN(wheel.position, serialize::ReadVec3(reader));
        PARCEL_TRY_ASSIGN(wheel.radius, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.width, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.suspension_min_length, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.suspension_max_length, reader.ReadF32());
        PARCEL_TRY_ASSIGN(wheel.steerable, reader.ReadBool());
        value.wheels.push_back(wheel);
    }
    PARCEL_TRY_ASSIGN(value.up, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.forward, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.max_pitch_roll_angle, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.max_engine_torque, reader.ReadF32());
    if (reader.Remaining() != 0) {
        PARCEL_TRY_DECL(std::uint32_t, magic, reader.ReadU32());
        if (magic != kWheeledVehicleTuningMagic) {
            return MakeError(ErrorCode::Corrupt, "vehicle tuning payload has invalid magic");
        }
        PARCEL_TRY_DECL(std::uint32_t, version, reader.ReadU32());
        if (version != kWheeledVehicleTuningVersion) {
            return MakeError(ErrorCode::Corrupt, "vehicle tuning payload version is unsupported");
        }
        for (WheeledVehicleWheelComponent& wheel : value.wheels) {
            PARCEL_TRY_ASSIGN(wheel.max_steer_angle, reader.ReadF32());
            PARCEL_TRY_ASSIGN(wheel.brake_torque, reader.ReadF32());
            PARCEL_TRY_ASSIGN(wheel.handbrake_torque, reader.ReadF32());
            PARCEL_TRY_ASSIGN(wheel.suspension_frequency, reader.ReadF32());
            PARCEL_TRY_ASSIGN(wheel.suspension_damping, reader.ReadF32());
            PARCEL_TRY_ASSIGN(wheel.tire_friction, reader.ReadF32());
        }
        PARCEL_TRY_ASSIGN(value.engine_idle_rpm, reader.ReadF32());
        PARCEL_TRY_ASSIGN(value.engine_max_rpm, reader.ReadF32());
        PARCEL_TRY_ASSIGN(value.differential_torque_split, reader.ReadF32());
        PARCEL_TRY_ASSIGN(value.anti_roll_bar_stiffness, reader.ReadF32());
        PARCEL_TRY_DECL(std::uint32_t, torque_count,
                        ReadEntryCount(reader, 8, "vehicle torque point"));
        value.engine_torque_curve.reserve(torque_count);
        for (std::uint32_t i = 0; i < torque_count; ++i) {
            WheeledVehicleTorquePointComponent point;
            PARCEL_TRY_ASSIGN(point.rpm, reader.ReadF32());
            PARCEL_TRY_ASSIGN(point.torque_ratio, reader.ReadF32());
            value.engine_torque_curve.push_back(point);
        }
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<RagdollComponent>::Encode(const RagdollComponent& value) {
    if (value.bones.size() > kMaxComponentEntries) {
        return MakeError(ErrorCode::InvalidArgument, "too many ragdoll bones");
    }
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.bones.size())));
    for (const RagdollBoneComponent& bone : value.bones) {
        PARCEL_TRY(writer.WriteU64(bone.entity.value));
        PARCEL_TRY(writer.WriteU64(bone.parent.value));
        PARCEL_TRY(serialize::WriteVec3(writer, bone.anchor));
        PARCEL_TRY(writer.WriteF32(bone.radius));
        PARCEL_TRY(writer.WriteF32(bone.half_height));
        PARCEL_TRY(writer.WriteF32(bone.mass));
    }
    PARCEL_TRY(writer.WriteU32(value.layer));
    PARCEL_TRY(writer.WriteU32(value.mask));
    PARCEL_TRY(writer.WriteBool(value.use_gravity));
    PARCEL_TRY(writer.WriteBool(value.active));
    return writer.Release();
}

Result<RagdollComponent>
ComponentCodec<RagdollComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    PARCEL_TRY_DECL(std::uint32_t, bone_count, ReadEntryCount(reader, 40, "ragdoll bone"));
    RagdollComponent value;
    value.bones.reserve(bone_count);
    for (std::uint32_t index = 0; index < bone_count; ++index) {
        RagdollBoneComponent bone;
        PARCEL_TRY_ASSIGN(bone.entity.value, reader.ReadU64());
        PARCEL_TRY_ASSIGN(bone.parent.value, reader.ReadU64());
        PARCEL_TRY_ASSIGN(bone.anchor, serialize::ReadVec3(reader));
        PARCEL_TRY_ASSIGN(bone.radius, reader.ReadF32());
        PARCEL_TRY_ASSIGN(bone.half_height, reader.ReadF32());
        PARCEL_TRY_ASSIGN(bone.mass, reader.ReadF32());
        value.bones.push_back(bone);
    }
    PARCEL_TRY_ASSIGN(value.layer, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.use_gravity, reader.ReadBool());
    PARCEL_TRY_ASSIGN(value.active, reader.ReadBool());
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<ScriptComponent>::Encode(const ScriptComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteEnum(writer, value.language));
    PARCEL_TRY(WriteGuid(writer, value.script));
    PARCEL_TRY(writer.WriteString(value.class_name));
    PARCEL_TRY(writer.WriteString(value.module_name));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    if (value.properties.properties.size() > std::numeric_limits<std::uint32_t>::max()) {
        return MakeError(ErrorCode::InvalidArgument, "too many script properties");
    }
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.properties.properties.size())));
    for (const ScriptProperty& property : value.properties.properties) {
        if (property.name.empty()) {
            return MakeError(ErrorCode::InvalidArgument, "script property name is empty");
        }
        PARCEL_TRY(writer.WriteString(property.name));
        PARCEL_TRY(WriteEnum(writer, property.type));
        switch (property.type) {
        case PropertyType::Bool:
            PARCEL_TRY(writer.WriteBool(property.bool_value));
            break;
        case PropertyType::Int:
            PARCEL_TRY(writer.WriteI64(property.int_value));
            break;
        case PropertyType::Float:
            PARCEL_TRY(writer.WriteF32(property.float_value));
            break;
        case PropertyType::String:
            PARCEL_TRY(writer.WriteString(property.string_value));
            break;
        case PropertyType::Vec2:
            PARCEL_TRY(serialize::WriteVec2(writer, property.vec2_value));
            break;
        case PropertyType::Vec3:
            PARCEL_TRY(serialize::WriteVec3(writer, property.vec3_value));
            break;
        case PropertyType::Vec4:
            PARCEL_TRY(serialize::WriteVec4(writer, property.vec4_value));
            break;
        case PropertyType::Guid:
            PARCEL_TRY(WriteGuid(writer, property.guid_value));
            break;
        default:
            return MakeError(ErrorCode::InvalidArgument, "unknown script property type");
        }
    }
    return writer.Release();
}

Result<ScriptComponent>
ComponentCodec<ScriptComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    ScriptComponent value;
    PARCEL_TRY_ASSIGN(value.language, ReadEnum<ScriptLanguage>(reader, 2));
    PARCEL_TRY_ASSIGN(value.script, ReadGuid(reader));
    PARCEL_TRY_DECL(std::string_view, class_name, reader.ReadString());
    value.class_name.assign(class_name);
    PARCEL_TRY_DECL(std::string_view, module_name, reader.ReadString());
    value.module_name.assign(module_name);
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    PARCEL_TRY_DECL(std::uint32_t, property_count, ReadEntryCount(reader, 6, "script property"));
    value.properties.properties.reserve(property_count);
    for (std::uint32_t i = 0; i < property_count; ++i) {
        ScriptProperty property;
        PARCEL_TRY_DECL(std::string_view, name, reader.ReadString());
        if (name.empty()) {
            return MakeError(ErrorCode::Corrupt, "script property name is empty");
        }
        property.name.assign(name);
        PARCEL_TRY_ASSIGN(property.type, ReadEnum<PropertyType>(reader, 7));
        switch (property.type) {
        case PropertyType::Bool:
            PARCEL_TRY_ASSIGN(property.bool_value, reader.ReadBool());
            break;
        case PropertyType::Int:
            PARCEL_TRY_ASSIGN(property.int_value, reader.ReadI64());
            break;
        case PropertyType::Float:
            PARCEL_TRY_ASSIGN(property.float_value, reader.ReadF32());
            break;
        case PropertyType::String: {
            PARCEL_TRY_DECL(std::string_view, string_value, reader.ReadString());
            property.string_value.assign(string_value);
            break;
        }
        case PropertyType::Vec2:
            PARCEL_TRY_ASSIGN(property.vec2_value, serialize::ReadVec2(reader));
            break;
        case PropertyType::Vec3:
            PARCEL_TRY_ASSIGN(property.vec3_value, serialize::ReadVec3(reader));
            break;
        case PropertyType::Vec4:
            PARCEL_TRY_ASSIGN(property.vec4_value, serialize::ReadVec4(reader));
            break;
        case PropertyType::Guid:
            PARCEL_TRY_ASSIGN(property.guid_value, ReadGuid(reader));
            break;
        default:
            return MakeError(ErrorCode::Corrupt, "unknown script property type");
        }
        value.properties.properties.push_back(std::move(property));
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<NavAgentComponent>::Encode(const NavAgentComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(writer.WriteU32(value.agent_type));
    PARCEL_TRY(writer.WriteF32(value.radius));
    PARCEL_TRY(writer.WriteF32(value.height));
    PARCEL_TRY(writer.WriteF32(value.speed));
    PARCEL_TRY(writer.WriteF32(value.acceleration));
    PARCEL_TRY(writer.WriteF32(value.angular_speed));
    PARCEL_TRY(writer.WriteF32(value.stopping_distance));
    PARCEL_TRY(writer.WriteU32(value.area_mask));
    PARCEL_TRY(WriteEnum(writer, value.avoidance));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<NavAgentComponent>
ComponentCodec<NavAgentComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    NavAgentComponent value;
    PARCEL_TRY_ASSIGN(value.agent_type, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.radius, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.height, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.speed, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.acceleration, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.angular_speed, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.stopping_distance, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.area_mask, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.avoidance, ReadEnum<NavAgentAvoidance>(reader, 2));
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    if (!std::isfinite(value.radius) || value.radius <= 0.0f || !std::isfinite(value.height) ||
        value.height <= 0.0f || !std::isfinite(value.speed) || value.speed < 0.0f ||
        !std::isfinite(value.acceleration) || value.acceleration < 0.0f ||
        !std::isfinite(value.angular_speed) || value.angular_speed < 0.0f ||
        !std::isfinite(value.stopping_distance) || value.stopping_distance < 0.0f) {
        return MakeError(ErrorCode::Corrupt, "nav agent values are invalid");
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<NavMeshVolumeComponent>::Encode(const NavMeshVolumeComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(serialize::WriteVec3(writer, value.center));
    PARCEL_TRY(serialize::WriteVec3(writer, value.extents));
    PARCEL_TRY(writer.WriteU32(value.agent_type));
    PARCEL_TRY(writer.WriteU8(value.area));
    PARCEL_TRY(writer.WriteU32(value.include_layers));
    PARCEL_TRY(writer.WriteU32(value.exclude_layers));
    PARCEL_TRY(WriteEnum(writer, value.source));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    return writer.Release();
}

Result<NavMeshVolumeComponent>
ComponentCodec<NavMeshVolumeComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    NavMeshVolumeComponent value;
    PARCEL_TRY_ASSIGN(value.center, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.extents, serialize::ReadVec3(reader));
    PARCEL_TRY_ASSIGN(value.agent_type, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.area, reader.ReadU8());
    PARCEL_TRY_ASSIGN(value.include_layers, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.exclude_layers, reader.ReadU32());
    PARCEL_TRY_ASSIGN(value.source, ReadEnum<NavMeshVolumeSource>(reader, 2));
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    if (!std::isfinite(value.extents.x) || value.extents.x < 0.0f ||
        !std::isfinite(value.extents.y) || value.extents.y < 0.0f ||
        !std::isfinite(value.extents.z) || value.extents.z < 0.0f) {
        return MakeError(ErrorCode::Corrupt, "nav mesh volume extents are invalid");
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<std::vector<std::byte>>
ComponentCodec<BehaviorTreeComponent>::Encode(const BehaviorTreeComponent& value) {
    BinaryWriter writer;
    PARCEL_TRY(WriteGuid(writer, value.asset));
    PARCEL_TRY(writer.WriteF32(value.tick_interval));
    PARCEL_TRY(writer.WriteBool(value.enabled));
    PARCEL_TRY(writer.WriteU32(static_cast<std::uint32_t>(value.blackboard.size())));
    for (const BlackboardValue& entry : value.blackboard) {
        PARCEL_TRY(writer.WriteString(entry.name));
        PARCEL_TRY(WriteEnum(writer, entry.type));
        switch (entry.type) {
        case BlackboardValueType::Bool:
            PARCEL_TRY(writer.WriteBool(entry.bool_value));
            break;
        case BlackboardValueType::Int:
            PARCEL_TRY(writer.WriteI64(entry.int_value));
            break;
        case BlackboardValueType::Float:
            PARCEL_TRY(writer.WriteF32(entry.float_value));
            break;
        case BlackboardValueType::String:
            PARCEL_TRY(writer.WriteString(entry.string_value));
            break;
        case BlackboardValueType::Vec3:
            PARCEL_TRY(serialize::WriteVec3(writer, entry.vec3_value));
            break;
        default:
            return MakeError(ErrorCode::InvalidArgument, "unknown blackboard value type");
        }
    }
    return writer.Release();
}

Result<BehaviorTreeComponent>
ComponentCodec<BehaviorTreeComponent>::Decode(std::span<const std::byte> payload) {
    BinaryReader reader(payload);
    BehaviorTreeComponent value;
    PARCEL_TRY_ASSIGN(value.asset, ReadGuid(reader));
    PARCEL_TRY_ASSIGN(value.tick_interval, reader.ReadF32());
    PARCEL_TRY_ASSIGN(value.enabled, reader.ReadBool());
    if (!std::isfinite(value.tick_interval) || value.tick_interval < 0.0f) {
        return MakeError(ErrorCode::Corrupt, "behavior tree tick interval is invalid");
    }
    PARCEL_TRY_DECL(std::uint32_t, count, ReadEntryCount(reader, 6, "blackboard value"));
    value.blackboard.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        BlackboardValue entry;
        PARCEL_TRY_DECL(std::string_view, name, reader.ReadString());
        if (name.empty()) {
            return MakeError(ErrorCode::Corrupt, "blackboard value name is empty");
        }
        entry.name.assign(name);
        PARCEL_TRY_ASSIGN(entry.type, ReadEnum<BlackboardValueType>(reader, 4));
        switch (entry.type) {
        case BlackboardValueType::Bool:
            PARCEL_TRY_ASSIGN(entry.bool_value, reader.ReadBool());
            break;
        case BlackboardValueType::Int:
            PARCEL_TRY_ASSIGN(entry.int_value, reader.ReadI64());
            break;
        case BlackboardValueType::Float:
            PARCEL_TRY_ASSIGN(entry.float_value, reader.ReadF32());
            break;
        case BlackboardValueType::String: {
            PARCEL_TRY_DECL(std::string_view, text, reader.ReadString());
            entry.string_value.assign(text);
            break;
        }
        case BlackboardValueType::Vec3:
            PARCEL_TRY_ASSIGN(entry.vec3_value, serialize::ReadVec3(reader));
            break;
        default:
            return MakeError(ErrorCode::Corrupt, "unknown blackboard value type");
        }
        value.blackboard.push_back(std::move(entry));
    }
    PARCEL_TRY(Finish(reader));
    return value;
}

Result<void> CollectBehaviorTree(std::span<const std::byte> payload, std::vector<AssetGuid>& out) {
    PARCEL_TRY_DECL(BehaviorTreeComponent, value,
                    ComponentCodec<BehaviorTreeComponent>::Decode(payload));
    AddReference(out, value.asset);
    return {};
}

ComponentRegistry StandardRegistry() {
    ComponentRegistry registry;
    const auto add = [&registry](ComponentTypeInfo info) { registry.Register(info).Value(); };
    add({kTransformComponentType, std::string(ComponentCodec<TransformComponent>::type_name),
         kStandardComponentSchemaVersion, CollectTransform});
    add({kCameraComponentType, std::string(ComponentCodec<CameraComponent>::type_name),
         kStandardComponentSchemaVersion, CollectCamera});
    add({kLightComponentType, std::string(ComponentCodec<LightComponent>::type_name),
         kStandardComponentSchemaVersion, CollectLight});
    add({kMeshRendererComponentType, std::string(ComponentCodec<MeshRendererComponent>::type_name),
         kStandardComponentSchemaVersion, CollectMeshRenderer});
    add({kSpriteRendererComponentType,
         std::string(ComponentCodec<SpriteRendererComponent>::type_name),
         kStandardComponentSchemaVersion, CollectSpriteRenderer});
    add({kSpriteMaskComponentType, std::string(ComponentCodec<SpriteMaskComponent>::type_name),
         kStandardComponentSchemaVersion, CollectSpriteMask});
    add({kPlanarLightComponentType, std::string(ComponentCodec<PlanarLightComponent>::type_name),
         kStandardComponentSchemaVersion, CollectPlanarLight});
    add({kPlanarShadowCasterComponentType,
         std::string(ComponentCodec<PlanarShadowCasterComponent>::type_name),
         kStandardComponentSchemaVersion, CollectPlanarShadowCaster});
    add({kPlanarLightSettingsComponentType,
         std::string(ComponentCodec<PlanarLightSettingsComponent>::type_name),
         kStandardComponentSchemaVersion, CollectPlanarLightSettings});
    add({kAnimationPlayerComponentType,
         std::string(ComponentCodec<AnimationPlayerComponent>::type_name),
         kStandardComponentSchemaVersion, CollectAnimationPlayer});
    add({kSkinComponentType, std::string(ComponentCodec<SkinComponent>::type_name),
         kStandardComponentSchemaVersion, CollectSkin});
    add({kMorphComponentType, std::string(ComponentCodec<MorphComponent>::type_name),
         kStandardComponentSchemaVersion, CollectMorph});
    add({kDecalComponentType, std::string(ComponentCodec<DecalComponent>::type_name),
         kStandardComponentSchemaVersion, CollectDecal});
    add({kReflectionProbeComponentType,
         std::string(ComponentCodec<ReflectionProbeComponent>::type_name),
         kStandardComponentSchemaVersion, CollectProbe});
    add({kLocalFogVolumeComponentType,
         std::string(ComponentCodec<LocalFogVolumeComponent>::type_name),
         kStandardComponentSchemaVersion, CollectFog});
    add({kAudioSourceComponentType, std::string(ComponentCodec<AudioSourceComponent>::type_name),
         kStandardComponentSchemaVersion, CollectAudio});
    add({kAudioSourceMixComponentType,
         std::string(ComponentCodec<AudioSourceMixComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kAudioReverbZoneComponentType,
         std::string(ComponentCodec<AudioReverbZoneComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kAudioListenerComponentType,
         std::string(ComponentCodec<AudioListenerComponent>::type_name),
         kStandardComponentSchemaVersion, CollectAudioListener});
    add({kRigidBodyComponentType, std::string(ComponentCodec<RigidBodyComponent>::type_name),
         kStandardComponentSchemaVersion, CollectRigidBody});
    add({kColliderComponentType, std::string(ComponentCodec<ColliderComponent>::type_name),
         kStandardComponentSchemaVersion, CollectCollider});
    add({kCharacterControllerComponentType,
         std::string(ComponentCodec<CharacterControllerComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kMeshCollisionSettingsComponentType,
         std::string(ComponentCodec<MeshCollisionSettingsComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kCompoundColliderComponentType,
         std::string(ComponentCodec<CompoundColliderComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kJointComponentType, std::string(ComponentCodec<JointComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kRigidBody2DComponentType, std::string(ComponentCodec<RigidBody2DComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kCollider2DComponentType, std::string(ComponentCodec<Collider2DComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kJoint2DComponentType, std::string(ComponentCodec<Joint2DComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kWheeledVehicle2DComponentType,
         std::string(ComponentCodec<WheeledVehicle2DComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kWheeledVehicleComponentType,
         std::string(ComponentCodec<WheeledVehicleComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kRagdollComponentType, std::string(ComponentCodec<RagdollComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kScriptComponentType, std::string(ComponentCodec<ScriptComponent>::type_name),
         kStandardComponentSchemaVersion, CollectScript});
    add({kNavAgentComponentType, std::string(ComponentCodec<NavAgentComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kNavMeshVolumeComponentType,
         std::string(ComponentCodec<NavMeshVolumeComponent>::type_name),
         kStandardComponentSchemaVersion, nullptr});
    add({kBehaviorTreeComponentType, std::string(ComponentCodec<BehaviorTreeComponent>::type_name),
         kStandardComponentSchemaVersion, CollectBehaviorTree});
    return registry;
}

const ComponentRegistry& StandardComponentRegistry() {
    static const ComponentRegistry registry = StandardRegistry();
    return registry;
}

} // namespace parcel::scene
