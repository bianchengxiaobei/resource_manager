#pragma once

#include "parcel/core/guid.hpp"
#include "parcel/math.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace parcel::scene {

using ComponentTypeId = std::uint32_t;
using core::AssetGuid;
using EntityId = std::uint64_t;

inline constexpr ComponentTypeId kTransformComponentType = 1;
inline constexpr ComponentTypeId kCameraComponentType = 2;
inline constexpr ComponentTypeId kLightComponentType = 3;
inline constexpr ComponentTypeId kMeshRendererComponentType = 4;
inline constexpr ComponentTypeId kDecalComponentType = 5;
inline constexpr ComponentTypeId kReflectionProbeComponentType = 6;
inline constexpr ComponentTypeId kLocalFogVolumeComponentType = 7;
inline constexpr ComponentTypeId kAudioSourceComponentType = 8;
inline constexpr ComponentTypeId kAudioListenerComponentType = 9;
inline constexpr ComponentTypeId kRigidBodyComponentType = 10;
inline constexpr ComponentTypeId kColliderComponentType = 11;
inline constexpr ComponentTypeId kScriptComponentType = 12;
inline constexpr ComponentTypeId kAnimationPlayerComponentType = 13;
inline constexpr ComponentTypeId kSkinComponentType = 14;
inline constexpr ComponentTypeId kMorphComponentType = 15;
inline constexpr ComponentTypeId kAudioSourceMixComponentType = 16;
inline constexpr ComponentTypeId kAudioReverbZoneComponentType = 17;
inline constexpr ComponentTypeId kCharacterControllerComponentType = 18;
inline constexpr ComponentTypeId kJointComponentType = 19;
inline constexpr ComponentTypeId kWheeledVehicleComponentType = 20;
inline constexpr ComponentTypeId kRagdollComponentType = 21;
inline constexpr ComponentTypeId kMeshCollisionSettingsComponentType = 22;
inline constexpr ComponentTypeId kSpriteRendererComponentType = 23;
inline constexpr ComponentTypeId kCompoundColliderComponentType = 24;
inline constexpr ComponentTypeId kNavAgentComponentType = 25;
inline constexpr ComponentTypeId kNavMeshVolumeComponentType = 26;
inline constexpr ComponentTypeId kBehaviorTreeComponentType = 27;
inline constexpr ComponentTypeId kSpriteMaskComponentType = 28;
inline constexpr ComponentTypeId kRigidBody2DComponentType = 29;
inline constexpr ComponentTypeId kCollider2DComponentType = 30;
inline constexpr ComponentTypeId kJoint2DComponentType = 31;
inline constexpr ComponentTypeId kWheeledVehicle2DComponentType = 32;
inline constexpr ComponentTypeId kPlanarLightComponentType = 33;
inline constexpr ComponentTypeId kPlanarShadowCasterComponentType = 34;
inline constexpr ComponentTypeId kPlanarLightSettingsComponentType = 35;

inline constexpr std::uint32_t kStandardComponentSchemaVersion = 1;
inline constexpr std::uint32_t kMaxCollider2DPoints = 256;
inline constexpr std::uint32_t kMaxMorphWeights = 256;
inline constexpr std::uint32_t kMaxCompoundColliderParts = 64;
inline constexpr std::uint32_t kMaxCompoundPartVertices = 256;
inline constexpr std::uint32_t kMaxPlanarShapePoints = 256;
inline constexpr std::uint32_t kMaxPlanarTargetSortingLayers = 16;
inline constexpr std::uint32_t kMaxPlanarLightStyles = 4;

struct SceneEntityId {
    EntityId value = 0;

    [[nodiscard]] bool IsRoot() const noexcept { return value == 0; }
    friend bool operator==(const SceneEntityId&, const SceneEntityId&) = default;
    friend bool operator<(const SceneEntityId&, const SceneEntityId&) = default;
};

struct TransformData {
    Vec3 position{};
    Quat rotation = Quat::Identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};

    friend bool operator==(const TransformData&, const TransformData&) = default;
};

struct TransformComponent {
    Vec3 position{};
    Quat rotation = Quat::Identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};
    SceneEntityId parent;

    friend bool operator==(const TransformComponent&, const TransformComponent&) = default;
};

struct CameraComponent {
    enum class Projection : std::uint8_t { Perspective, Orthographic };

    Projection projection = Projection::Perspective;
    float yfov = 1.0471975512f;
    float aspect = 1.7777778f;
    float near_clip = 0.1f;
    float far_clip = 1000.0f;
    float xmag = 1.0f;
    float ymag = 1.0f;
    Vec4 clear_color{0.0f, 0.0f, 0.0f, 1.0f};
    std::uint32_t culling_mask = 0xffffffffU;
    std::int32_t priority = 0;

    friend bool operator==(const CameraComponent&, const CameraComponent&) = default;
};

enum class LightType : std::uint8_t { Directional, Point, Spot, Area };
enum class LightCookieMode : std::uint8_t { None, Clamp, Repeat };
enum class LightCookieType : std::uint8_t { None, Spot2D, PointOctahedral };
enum class LightAreaShape : std::uint8_t { Rectangle, Tube, Disc };
enum class ShadowUpdateMode : std::uint8_t { EveryFrame = 0, OnEnable = 1, OnDemand = 2 };

struct LightShadowSettings {
    float dimmer = 1.0f;
    float fade_distance = 10000.0f;
    float near_plane = 0.1f;
    std::uint32_t resolution = 0;
    Vec3 tint{};
    bool penumbra_tint = false;
    ShadowUpdateMode update_mode = ShadowUpdateMode::EveryFrame;
    bool contact_shadows = true;
    float softness = 0.5f;
    std::uint32_t blocker_samples = 16;
    std::uint32_t filter_samples = 24;

    friend bool operator==(const LightShadowSettings&, const LightShadowSettings&) = default;
};

struct LightComponent {
    LightType type = LightType::Point;
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float inner_cone_angle = 0.0f;
    float outer_cone_angle = 0.78539816339f;
    LightAreaShape area_shape = LightAreaShape::Rectangle;
    float area_width = 1.0f;
    float area_height = 1.0f;
    float area_shadow_cone = 120.0f;
    bool cast_shadows = false;
    bool shadow_configured = false;
    std::uint16_t light_layer_mask = 0xffffU;
    LightCookieMode cookie_mode = LightCookieMode::None;
    LightCookieType cookie_type = LightCookieType::None;
    Vec2 cookie_scale{1.0f, 1.0f};
    Vec2 cookie_offset{};
    AssetGuid cookie;
    AssetGuid ies;
    bool has_ies = false;
    float ies_cut = 0.0f;
    LightShadowSettings shadow;

    friend bool operator==(const LightComponent&, const LightComponent&) = default;
};

struct MeshRendererComponent {
    AssetGuid mesh;
    std::vector<AssetGuid> materials;
    std::vector<std::int32_t> submesh_materials;
    bool cast_shadows = true;
    bool receive_shadows = true;
    std::int32_t sorting_layer = 0;
    std::int32_t sorting_order = 0;
    std::int32_t renderer_priority = 0;
    std::uint16_t light_layer_mask = 0xffffU;
    std::uint8_t decal_layer_mask = 0x7fU;
    AssetGuid lightmap_atlas;
    Vec4 lightmap_st{};
    Vec2 lightmap_size{};

    friend bool operator==(const MeshRendererComponent&, const MeshRendererComponent&) = default;
};

enum class SpriteDrawMode : std::uint8_t { Simple = 0, Sliced = 1, Tiled = 2 };
enum class SpriteTileMode : std::uint8_t { Continuous = 0, Adaptive = 1 };
enum class SpriteSortPoint : std::uint8_t { Center = 0, Pivot = 1 };
enum class SpriteMaskInteraction : std::uint8_t { None = 0, VisibleInside = 1, VisibleOutside = 2 };

struct SpriteRendererComponent {
    AssetGuid sprite;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool flip_x = false;
    bool flip_y = false;
    bool alpha_clip = false;
    float alpha_cutoff = 0.5f;
    std::int32_t sorting_layer = 0;
    std::int32_t sorting_order = 0;
    std::int32_t renderer_priority = 0;
    std::uint16_t light_layer_mask = 0xffffU;
    bool cast_shadows = false;
    bool receive_shadows = false;
    Vec2 size{};
    SpriteDrawMode draw_mode = SpriteDrawMode::Simple;
    SpriteTileMode tile_mode = SpriteTileMode::Continuous;
    SpriteSortPoint sort_point = SpriteSortPoint::Center;
    SpriteMaskInteraction mask_interaction = SpriteMaskInteraction::None;
    bool lit = true;
    float normal_map_strength = 1.0f;

    friend bool operator==(const SpriteRendererComponent&,
                           const SpriteRendererComponent&) = default;
};

struct SpriteMaskComponent {
    AssetGuid sprite;
    float alpha_cutoff = 0.5f;
    std::int32_t front_range = 0;
    std::int32_t back_range = 0;
    bool enabled = true;

    friend bool operator==(const SpriteMaskComponent&, const SpriteMaskComponent&) = default;
};

enum class PlanarLightShape : std::uint8_t { Freeform = 1, Sprite = 2, Point = 3, Global = 4 };
enum class PlanarLightBlendMode : std::uint8_t { Additive, Multiply, Subtractive };
enum class PlanarLightMaskChannel : std::uint8_t {
    None,
    R,
    G,
    B,
    A,
    OneMinusR,
    OneMinusG,
    OneMinusB,
    OneMinusA,
};
enum class PlanarLightOverlapOperation : std::uint8_t { Additive, AlphaBlend };

struct PlanarLightStyle {
    bool enabled = true;
    PlanarLightBlendMode blend_mode = PlanarLightBlendMode::Additive;
    PlanarLightMaskChannel mask_channel = PlanarLightMaskChannel::None;

    friend bool operator==(const PlanarLightStyle&, const PlanarLightStyle&) = default;
};

struct PlanarLightComponent {
    PlanarLightShape shape = PlanarLightShape::Point;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float falloff_intensity = 0.5f;
    float falloff_distance = 0.5f;
    float point_inner_radius = 0.0f;
    float point_outer_radius = 1.0f;
    float point_inner_angle = 0.0f;
    float point_outer_angle = 360.0f;
    std::vector<Vec2> shape_path;
    AssetGuid cookie;
    std::int32_t blend_style = 0;
    std::int32_t light_order = 0;
    PlanarLightOverlapOperation overlap_operation = PlanarLightOverlapOperation::Additive;
    bool use_normal_map = false;
    float normal_map_distance = 3.0f;
    bool shadows_enabled = true;
    float shadow_intensity = 0.75f;
    float shadow_softness = 0.3f;
    float shadow_softness_falloff = 0.5f;
    bool volumetric_enabled = false;
    float volume_intensity = 1.0f;
    bool volumetric_shadows = false;
    float shadow_volume_intensity = 0.75f;
    std::vector<std::int32_t> target_sorting_layers;
    std::uint16_t light_layer_mask = 0xffffU;
    bool enabled = true;

    friend bool operator==(const PlanarLightComponent&, const PlanarLightComponent&) = default;
};

struct PlanarShadowCasterComponent {
    AssetGuid sprite;
    std::vector<Vec2> shape_path;
    float alpha_cutoff = 0.1f;
    bool casts_shadows = true;
    bool self_shadows = false;
    std::vector<std::int32_t> target_sorting_layers;
    std::uint16_t light_layer_mask = 0xffffU;
    bool enabled = true;

    friend bool operator==(const PlanarShadowCasterComponent&,
                           const PlanarShadowCasterComponent&) = default;
};

struct PlanarLightSettingsComponent {
    std::array<PlanarLightStyle, kMaxPlanarLightStyles> styles{{
        PlanarLightStyle{true, PlanarLightBlendMode::Additive, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Multiply, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Subtractive, PlanarLightMaskChannel::None},
        PlanarLightStyle{true, PlanarLightBlendMode::Additive, PlanarLightMaskChannel::None},
    }};

    friend bool operator==(const PlanarLightSettingsComponent&,
                           const PlanarLightSettingsComponent&) = default;
};

struct AnimationPlayerComponent {
    std::vector<AssetGuid> clips;

    friend bool operator==(const AnimationPlayerComponent&,
                           const AnimationPlayerComponent&) = default;
};

struct SkinComponent {
    std::vector<SceneEntityId> joints;
    std::vector<Mat4> inverse_bind_matrices;

    friend bool operator==(const SkinComponent&, const SkinComponent&) = default;
};

struct MorphComponent {
    std::vector<float> weights;

    friend bool operator==(const MorphComponent&, const MorphComponent&) = default;
};

struct DecalComponent {
    AssetGuid albedo;
    AssetGuid normal;
    AssetGuid mask;
    Vec3 position{};
    Vec3 rotation{};
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec4 base_color{1.0f, 1.0f, 1.0f, 1.0f};
    float opacity = 1.0f;
    float angle_fade = 0.0f;
    float normal_blend = 0.0f;
    float metallic = 0.0f;
    float ambient_occlusion = 1.0f;
    float roughness = 0.5f;
    std::uint32_t layer_mask = 0x7fU;
    std::uint32_t channel_mask = 0x1fU;
    bool enabled = true;

    friend bool operator==(const DecalComponent&, const DecalComponent&) = default;
};

struct ReflectionProbeComponent {
    AssetGuid image;
    Vec3 position{};
    Vec3 rotation{};
    Vec3 box_extents{1.0f, 1.0f, 1.0f};
    float blend_distance = 0.1f;
    float intensity = 1.0f;
    bool enabled = true;

    friend bool operator==(const ReflectionProbeComponent&,
                           const ReflectionProbeComponent&) = default;
};

enum class LocalFogShape : std::uint8_t { Box, Sphere };
enum class LocalFogFalloff : std::uint8_t { Linear, Exponential };
enum class LocalFogMaskPlane : std::uint8_t { XY, XZ, YZ };

struct LocalFogVolumeComponent {
    bool enabled = true;
    LocalFogShape shape = LocalFogShape::Box;
    Vec3 center{};
    Vec3 rotation{};
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec3 albedo{1.0f, 1.0f, 1.0f};
    float mean_free_path = 10.0f;
    float anisotropy = 0.0f;
    Vec3 positive_fade{0.1f, 0.1f, 0.1f};
    Vec3 negative_fade{0.1f, 0.1f, 0.1f};
    bool invert_fade = false;
    LocalFogFalloff falloff = LocalFogFalloff::Linear;
    float distance_fade_start = 10000.0f;
    float distance_fade_end = 10000.0f;
    AssetGuid mask;
    Vec3 mask_tiling{1.0f, 1.0f, 1.0f};
    Vec3 mask_scroll{};
    LocalFogMaskPlane mask_plane = LocalFogMaskPlane::XZ;
    float mask_intensity = 1.0f;
    bool mask_invert = false;

    friend bool operator==(const LocalFogVolumeComponent&,
                           const LocalFogVolumeComponent&) = default;
};

enum class AudioRolloffMode : std::uint8_t { Logarithmic, Linear };

struct AudioSourceComponent {
    AssetGuid clip;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool play_on_awake = true;
    bool spatial = true;
    float min_distance = 1.0f;
    float max_distance = 500.0f;
    AudioRolloffMode rolloff = AudioRolloffMode::Logarithmic;

    friend bool operator==(const AudioSourceComponent&, const AudioSourceComponent&) = default;
};

struct AudioListenerComponent {
    bool enabled = true;

    friend bool operator==(const AudioListenerComponent&, const AudioListenerComponent&) = default;
};

enum class AudioBus : std::uint8_t { Master = 0, Music, Sfx, Voice };

struct AudioSourceMixComponent {
    AudioBus bus = AudioBus::Sfx;
    std::int32_t priority = 0;
    bool occlusion_enabled = false;
    float occlusion_gain = 0.4f;
    float occlusion_low_pass_gain = 1.0f;
    float occlusion_low_pass_gain_high_frequency = 0.25f;

    friend bool operator==(const AudioSourceMixComponent&,
                           const AudioSourceMixComponent&) = default;
};

enum class AudioReverbPreset : std::uint8_t {
    Off = 0,
    Generic,
    Room,
    Hall,
    Cave,
    Outdoor,
};

struct AudioReverbZoneComponent {
    Vec3 half_extents{1.0f, 1.0f, 1.0f};
    AudioReverbPreset preset = AudioReverbPreset::Generic;
    std::int32_t priority = 0;
    float transition_seconds = 0.5f;
    bool enabled = true;

    friend bool operator==(const AudioReverbZoneComponent&,
                           const AudioReverbZoneComponent&) = default;
};

enum class MotionType : std::uint8_t { Static, Kinematic, Dynamic };
enum class RigidBodyInterpolation : std::uint8_t { None, Interpolate, Extrapolate };

struct RigidBodyComponent {
    MotionType motion_type = MotionType::Dynamic;
    float mass = 1.0f;
    float drag = 0.0f;
    float angular_drag = 0.05f;
    bool use_gravity = true;
    std::uint32_t constraints = 0;
    RigidBodyInterpolation interpolation = RigidBodyInterpolation::None;

    friend bool operator==(const RigidBodyComponent&, const RigidBodyComponent&) = default;
};

enum class ColliderShape : std::uint8_t { Box, Sphere, Capsule, Mesh, ConvexHull };

struct ColliderComponent {
    ColliderShape shape = ColliderShape::Box;
    Vec3 size{1.0f, 1.0f, 1.0f};
    Vec3 center{};
    bool trigger = false;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;

    friend bool operator==(const ColliderComponent&, const ColliderComponent&) = default;
};

struct MeshCollisionSettingsComponent {
    bool double_sided = false;
    bool convex = false;
    bool walkable = false;

    friend bool operator==(const MeshCollisionSettingsComponent&,
                           const MeshCollisionSettingsComponent&) = default;
};

enum class CompoundPartShape : std::uint8_t { Box, Sphere, Capsule, ConvexHull };

struct CompoundColliderPart {
    CompoundPartShape shape = CompoundPartShape::Box;
    Vec3 center{};
    Quat rotation = Quat::Identity();
    Vec3 size{1.0f, 1.0f, 1.0f};
    std::vector<Vec3> vertices;

    friend bool operator==(const CompoundColliderPart&, const CompoundColliderPart&) = default;
};

struct CompoundColliderComponent {
    std::vector<CompoundColliderPart> parts;
    std::uint64_t revision = 0;
    bool trigger = false;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;

    friend bool operator==(const CompoundColliderComponent&,
                           const CompoundColliderComponent&) = default;
};

struct CharacterControllerComponent {
    float radius = 0.4f;
    float height = 1.8f;
    float mass = 70.0f;
    float max_strength = 100.0f;
    float max_slope_angle = 50.0f;
    std::uint32_t mask = 0xffffffffU;
    bool use_gravity = true;

    friend bool operator==(const CharacterControllerComponent&,
                           const CharacterControllerComponent&) = default;
};

enum class JointKind : std::uint8_t { Fixed, Hinge, Distance };

struct JointComponent {
    SceneEntityId connected;
    JointKind kind = JointKind::Fixed;
    Vec3 anchor_a{};
    Vec3 anchor_b{};
    Vec3 axis{0.0f, 1.0f, 0.0f};
    float min_distance = -1.0f;
    float max_distance = -1.0f;
    float min_angle = -3.14159265f;
    float max_angle = 3.14159265f;

    friend bool operator==(const JointComponent&, const JointComponent&) = default;
};

struct RigidBody2DComponent {
    MotionType motion_type = MotionType::Dynamic;
    float mass = 1.0f;
    float gravity_scale = 1.0f;
    float linear_damping = 0.0f;
    float angular_damping = 0.05f;
    bool fixed_rotation = false;
    bool enabled = true;
    // Reserved trailing flag for continuous collision (Box2D bullet).
    bool continuous = false;

    friend bool operator==(const RigidBody2DComponent&, const RigidBody2DComponent&) = default;
};

enum class Collider2DShape : std::uint8_t { Box, Circle, Capsule, Polygon, Edge, Sprite };

struct Collider2DComponent {
    Collider2DShape shape = Collider2DShape::Box;
    Vec2 size{1.0f, 1.0f};
    float radius = 0.5f;
    Vec2 offset{};
    std::vector<Vec2> points;
    bool trigger = false;
    bool enabled = true;
    float friction = 0.6f;
    float restitution = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool one_way = false;

    friend bool operator==(const Collider2DComponent&, const Collider2DComponent&) = default;
};

enum class Joint2DKind : std::uint8_t { Distance, Revolute, Prismatic, Weld, Wheel };

struct WheeledVehicle2DWheelComponent {
    SceneEntityId wheel;
    Vec2 anchor_a{};
    Vec2 anchor_b{};
    Vec2 axis{0.0f, 1.0f};
    float frequency = 4.0f;
    float damping = 0.7f;
    bool enable_limit = false;
    float min_limit = -1.0f;
    float max_limit = 1.0f;
    bool enable_motor = true;
    float max_motor_torque = 1000.0f;
    bool drive = true;

    friend bool operator==(const WheeledVehicle2DWheelComponent&,
                           const WheeledVehicle2DWheelComponent&) = default;
};

struct WheeledVehicle2DComponent {
    std::vector<WheeledVehicle2DWheelComponent> wheels;
    float motor_speed = 0.0f;
    bool enabled = true;

    friend bool operator==(const WheeledVehicle2DComponent&,
                           const WheeledVehicle2DComponent&) = default;
};

struct Joint2DComponent {
    SceneEntityId connected;
    Joint2DKind kind = Joint2DKind::Distance;
    Vec2 anchor_a{};
    Vec2 anchor_b{};
    Vec2 axis{1.0f, 0.0f};
    float length = 1.0f;
    bool enable_limit = false;
    float min_limit = -1.0f;
    float max_limit = 1.0f;
    bool enable_motor = false;
    float motor_speed = 0.0f;
    float max_motor_force = 1000.0f;
    float frequency = 0.0f;
    float damping = 0.0f;
    bool collide_connected = false;
    bool enabled = true;

    friend bool operator==(const Joint2DComponent&, const Joint2DComponent&) = default;
};

enum class ScriptLanguage : std::uint8_t { CSharp, Lua, Native };
enum class PropertyType : std::uint8_t { Bool, Int, Float, String, Vec2, Vec3, Vec4, Guid };

struct ScriptProperty {
    std::string name;
    PropertyType type = PropertyType::Bool;
    bool bool_value = false;
    std::int64_t int_value = 0;
    float float_value = 0.0f;
    std::string string_value;
    Vec2 vec2_value{};
    Vec3 vec3_value{};
    Vec4 vec4_value{};
    AssetGuid guid_value;

    friend bool operator==(const ScriptProperty&, const ScriptProperty&) = default;
};

struct PropertyBag {
    std::vector<ScriptProperty> properties;

    friend bool operator==(const PropertyBag&, const PropertyBag&) = default;
};

struct WheeledVehicleWheelComponent {
    Vec3 position{};
    float radius = 0.3f;
    float width = 0.1f;
    float suspension_min_length = 0.15f;
    float suspension_max_length = 0.5f;
    bool steerable = false;
    float max_steer_angle = 35.0f;
    float brake_torque = 1500.0f;
    float handbrake_torque = 4000.0f;
    float suspension_frequency = 1.5f;
    float suspension_damping = 0.5f;
    float tire_friction = 1.0f;

    friend bool operator==(const WheeledVehicleWheelComponent&,
                           const WheeledVehicleWheelComponent&) = default;
};

struct WheeledVehicleTorquePointComponent {
    float rpm = 0.0f;
    float torque_ratio = 1.0f;

    friend bool operator==(const WheeledVehicleTorquePointComponent&,
                           const WheeledVehicleTorquePointComponent&) = default;
};

struct WheeledVehicleComponent {
    SceneEntityId chassis;
    std::vector<WheeledVehicleWheelComponent> wheels;
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    float max_pitch_roll_angle = 0.7f;
    float max_engine_torque = 500.0f;
    float engine_idle_rpm = 1000.0f;
    float engine_max_rpm = 6000.0f;
    std::vector<WheeledVehicleTorquePointComponent> engine_torque_curve;
    float differential_torque_split = 0.5f;
    float anti_roll_bar_stiffness = 0.0f;

    friend bool operator==(const WheeledVehicleComponent&,
                           const WheeledVehicleComponent&) = default;
};

struct RagdollBoneComponent {
    SceneEntityId entity;
    SceneEntityId parent;
    Vec3 anchor{};
    float radius = 0.08f;
    float half_height = 0.2f;
    float mass = 5.0f;

    friend bool operator==(const RagdollBoneComponent&, const RagdollBoneComponent&) = default;
};

struct RagdollComponent {
    std::vector<RagdollBoneComponent> bones;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool use_gravity = true;
    bool active = true;

    friend bool operator==(const RagdollComponent&, const RagdollComponent&) = default;
};

struct ScriptComponent {
    ScriptLanguage language = ScriptLanguage::CSharp;
    AssetGuid script;
    std::string class_name;
    std::string module_name;
    bool enabled = true;
    PropertyBag properties;

    friend bool operator==(const ScriptComponent&, const ScriptComponent&) = default;
};

enum class NavAgentAvoidance : std::uint8_t { None = 0, Steering = 1, Crowd = 2 };

struct NavAgentComponent {
    std::uint32_t agent_type = 0;
    float radius = 0.4f;
    float height = 1.8f;
    float speed = 3.5f;
    float acceleration = 8.0f;
    float angular_speed = 360.0f;
    float stopping_distance = 0.5f;
    std::uint32_t area_mask = 0xffffffffU;
    NavAgentAvoidance avoidance = NavAgentAvoidance::Steering;
    bool enabled = true;

    friend bool operator==(const NavAgentComponent&, const NavAgentComponent&) = default;
};

enum class NavMeshVolumeSource : std::uint8_t { Render = 0, Collision = 1, Both = 2 };

struct NavMeshVolumeComponent {
    Vec3 center{};
    Vec3 extents{8.0f, 4.0f, 8.0f};
    std::uint32_t agent_type = 0;
    std::uint8_t area = 0;
    std::uint32_t include_layers = 0xffffffffU;
    std::uint32_t exclude_layers = 0;
    NavMeshVolumeSource source = NavMeshVolumeSource::Both;
    bool enabled = true;

    friend bool operator==(const NavMeshVolumeComponent&, const NavMeshVolumeComponent&) = default;
};

enum class BlackboardValueType : std::uint8_t { Bool = 0, Int, Float, String, Vec3 };

struct BlackboardValue {
    std::string name;
    BlackboardValueType type = BlackboardValueType::Bool;
    bool bool_value = false;
    std::int64_t int_value = 0;
    float float_value = 0.0f;
    std::string string_value;
    Vec3 vec3_value{};

    friend bool operator==(const BlackboardValue&, const BlackboardValue&) = default;
};

struct BehaviorTreeComponent {
    AssetGuid asset;
    float tick_interval = 0.1f;
    bool enabled = true;
    std::vector<BlackboardValue> blackboard;

    friend bool operator==(const BehaviorTreeComponent&, const BehaviorTreeComponent&) = default;
};

} // namespace parcel::scene
