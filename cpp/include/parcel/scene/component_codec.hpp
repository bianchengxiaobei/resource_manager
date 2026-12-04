#pragma once

#include "parcel/core/result.hpp"
#include "parcel/scene/components.hpp"
#include "parcel/serialize/binary.hpp"

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace parcel::scene {

using core::Result;

template <typename T> struct ComponentCodec;

template <> struct ComponentCodec<TransformComponent> {
    static constexpr ComponentTypeId type_id = kTransformComponentType;
    static constexpr std::string_view type_name = "TransformComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const TransformComponent& value);
    static Result<TransformComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<CameraComponent> {
    static constexpr ComponentTypeId type_id = kCameraComponentType;
    static constexpr std::string_view type_name = "CameraComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const CameraComponent& value);
    static Result<CameraComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<LightComponent> {
    static constexpr ComponentTypeId type_id = kLightComponentType;
    static constexpr std::string_view type_name = "LightComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const LightComponent& value);
    static Result<LightComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<MeshRendererComponent> {
    static constexpr ComponentTypeId type_id = kMeshRendererComponentType;
    static constexpr std::string_view type_name = "MeshRendererComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const MeshRendererComponent& value);
    static Result<MeshRendererComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<SpriteRendererComponent> {
    static constexpr ComponentTypeId type_id = kSpriteRendererComponentType;
    static constexpr std::string_view type_name = "SpriteRendererComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const SpriteRendererComponent& value);
    static Result<SpriteRendererComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<SpriteMaskComponent> {
    static constexpr ComponentTypeId type_id = kSpriteMaskComponentType;
    static constexpr std::string_view type_name = "SpriteMaskComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const SpriteMaskComponent& value);
    static Result<SpriteMaskComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<PlanarLightComponent> {
    static constexpr ComponentTypeId type_id = kPlanarLightComponentType;
    static constexpr std::string_view type_name = "PlanarLightComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const PlanarLightComponent& value);
    static Result<PlanarLightComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<PlanarShadowCasterComponent> {
    static constexpr ComponentTypeId type_id = kPlanarShadowCasterComponentType;
    static constexpr std::string_view type_name = "PlanarShadowCasterComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const PlanarShadowCasterComponent& value);
    static Result<PlanarShadowCasterComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<PlanarLightSettingsComponent> {
    static constexpr ComponentTypeId type_id = kPlanarLightSettingsComponentType;
    static constexpr std::string_view type_name = "PlanarLightSettingsComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const PlanarLightSettingsComponent& value);
    static Result<PlanarLightSettingsComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<AnimationPlayerComponent> {
    static constexpr ComponentTypeId type_id = kAnimationPlayerComponentType;
    static constexpr std::string_view type_name = "AnimationPlayerComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const AnimationPlayerComponent& value);
    static Result<AnimationPlayerComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<SkinComponent> {
    static constexpr ComponentTypeId type_id = kSkinComponentType;
    static constexpr std::string_view type_name = "SkinComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const SkinComponent& value);
    static Result<SkinComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<MorphComponent> {
    static constexpr ComponentTypeId type_id = kMorphComponentType;
    static constexpr std::string_view type_name = "MorphComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const MorphComponent& value);
    static Result<MorphComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<DecalComponent> {
    static constexpr ComponentTypeId type_id = kDecalComponentType;
    static constexpr std::string_view type_name = "DecalComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const DecalComponent& value);
    static Result<DecalComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<ReflectionProbeComponent> {
    static constexpr ComponentTypeId type_id = kReflectionProbeComponentType;
    static constexpr std::string_view type_name = "ReflectionProbeComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const ReflectionProbeComponent& value);
    static Result<ReflectionProbeComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<LocalFogVolumeComponent> {
    static constexpr ComponentTypeId type_id = kLocalFogVolumeComponentType;
    static constexpr std::string_view type_name = "LocalFogVolumeComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const LocalFogVolumeComponent& value);
    static Result<LocalFogVolumeComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<AudioSourceComponent> {
    static constexpr ComponentTypeId type_id = kAudioSourceComponentType;
    static constexpr std::string_view type_name = "AudioSourceComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const AudioSourceComponent& value);
    static Result<AudioSourceComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<AudioSourceMixComponent> {
    static constexpr ComponentTypeId type_id = kAudioSourceMixComponentType;
    static constexpr std::string_view type_name = "AudioSourceMixComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const AudioSourceMixComponent& value);
    static Result<AudioSourceMixComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<AudioReverbZoneComponent> {
    static constexpr ComponentTypeId type_id = kAudioReverbZoneComponentType;
    static constexpr std::string_view type_name = "AudioReverbZoneComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const AudioReverbZoneComponent& value);
    static Result<AudioReverbZoneComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<AudioListenerComponent> {
    static constexpr ComponentTypeId type_id = kAudioListenerComponentType;
    static constexpr std::string_view type_name = "AudioListenerComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const AudioListenerComponent& value);
    static Result<AudioListenerComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<RigidBodyComponent> {
    static constexpr ComponentTypeId type_id = kRigidBodyComponentType;
    static constexpr std::string_view type_name = "RigidBodyComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const RigidBodyComponent& value);
    static Result<RigidBodyComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<ColliderComponent> {
    static constexpr ComponentTypeId type_id = kColliderComponentType;
    static constexpr std::string_view type_name = "ColliderComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const ColliderComponent& value);
    static Result<ColliderComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<MeshCollisionSettingsComponent> {
    static constexpr ComponentTypeId type_id = kMeshCollisionSettingsComponentType;
    static constexpr std::string_view type_name = "MeshCollisionSettingsComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const MeshCollisionSettingsComponent& value);
    static Result<MeshCollisionSettingsComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<CompoundColliderComponent> {
    static constexpr ComponentTypeId type_id = kCompoundColliderComponentType;
    static constexpr std::string_view type_name = "CompoundColliderComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const CompoundColliderComponent& value);
    static Result<CompoundColliderComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<CharacterControllerComponent> {
    static constexpr ComponentTypeId type_id = kCharacterControllerComponentType;
    static constexpr std::string_view type_name = "CharacterControllerComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const CharacterControllerComponent& value);
    static Result<CharacterControllerComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<JointComponent> {
    static constexpr ComponentTypeId type_id = kJointComponentType;
    static constexpr std::string_view type_name = "JointComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const JointComponent& value);
    static Result<JointComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<RigidBody2DComponent> {
    static constexpr ComponentTypeId type_id = kRigidBody2DComponentType;
    static constexpr std::string_view type_name = "RigidBody2DComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const RigidBody2DComponent& value);
    static Result<RigidBody2DComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<Collider2DComponent> {
    static constexpr ComponentTypeId type_id = kCollider2DComponentType;
    static constexpr std::string_view type_name = "Collider2DComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const Collider2DComponent& value);
    static Result<Collider2DComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<Joint2DComponent> {
    static constexpr ComponentTypeId type_id = kJoint2DComponentType;
    static constexpr std::string_view type_name = "Joint2DComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const Joint2DComponent& value);
    static Result<Joint2DComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<WheeledVehicle2DComponent> {
    static constexpr ComponentTypeId type_id = kWheeledVehicle2DComponentType;
    static constexpr std::string_view type_name = "WheeledVehicle2DComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const WheeledVehicle2DComponent& value);
    static Result<WheeledVehicle2DComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<WheeledVehicleComponent> {
    static constexpr ComponentTypeId type_id = kWheeledVehicleComponentType;
    static constexpr std::string_view type_name = "WheeledVehicleComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const WheeledVehicleComponent& value);
    static Result<WheeledVehicleComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<RagdollComponent> {
    static constexpr ComponentTypeId type_id = kRagdollComponentType;
    static constexpr std::string_view type_name = "RagdollComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const RagdollComponent& value);
    static Result<RagdollComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<ScriptComponent> {
    static constexpr ComponentTypeId type_id = kScriptComponentType;
    static constexpr std::string_view type_name = "ScriptComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const ScriptComponent& value);
    static Result<ScriptComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<NavAgentComponent> {
    static constexpr ComponentTypeId type_id = kNavAgentComponentType;
    static constexpr std::string_view type_name = "NavAgentComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const NavAgentComponent& value);
    static Result<NavAgentComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<NavMeshVolumeComponent> {
    static constexpr ComponentTypeId type_id = kNavMeshVolumeComponentType;
    static constexpr std::string_view type_name = "NavMeshVolumeComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const NavMeshVolumeComponent& value);
    static Result<NavMeshVolumeComponent> Decode(std::span<const std::byte> payload);
};

template <> struct ComponentCodec<BehaviorTreeComponent> {
    static constexpr ComponentTypeId type_id = kBehaviorTreeComponentType;
    static constexpr std::string_view type_name = "BehaviorTreeComponent";
    static constexpr std::uint32_t schema_version = kStandardComponentSchemaVersion;
    static Result<std::vector<std::byte>> Encode(const BehaviorTreeComponent& value);
    static Result<BehaviorTreeComponent> Decode(std::span<const std::byte> payload);
};

template <typename T> Result<std::vector<std::byte>> EncodeComponent(const T& value) {
    return ComponentCodec<T>::Encode(value);
}

template <typename T> Result<T> DecodeComponent(std::span<const std::byte> payload) {
    return ComponentCodec<T>::Decode(payload);
}

} // namespace parcel::scene
