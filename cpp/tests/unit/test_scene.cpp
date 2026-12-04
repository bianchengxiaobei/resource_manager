#include <catch_amalgamated.hpp>

#include "parcel/scene/component_codec.hpp"
#include "parcel/scene/scene_data.hpp"
#include "parcel/scene/scene_loader.hpp"
#include "parcel/serialize/math_io.hpp"

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

using parcel::core::AssetGuid;
using parcel::scene::AnimationPlayerComponent;
using parcel::scene::CameraComponent;
using parcel::scene::ColliderComponent;
using parcel::scene::ComponentChunk;
using parcel::scene::ComponentCodec;
using parcel::scene::ComponentRegistry;
using parcel::scene::LightComponent;
using parcel::scene::MorphComponent;
using parcel::scene::SceneData;
using parcel::scene::SceneEntityId;
using parcel::scene::SceneEntityRecord;
using parcel::scene::SkinComponent;
using parcel::scene::StandardComponentRegistry;
using parcel::scene::TransformComponent;

namespace {

AssetGuid Guid(char value) {
    std::string text = "00112233445566778899aabbccddee0";
    text.push_back(value);
    return AssetGuid::FromHex(text).Value();
}

template <typename T> void CheckComponentRoundTrip(const T& value) {
    const auto encoded = ComponentCodec<T>::Encode(value);
    REQUIRE(encoded);
    const auto decoded = ComponentCodec<T>::Decode(encoded.Value());
    REQUIRE(decoded);
    CHECK(decoded.Value() == value);
}

template <typename T> void AddComponent(SceneData& scene, SceneEntityId owner, const T& component) {
    const auto payload = ComponentCodec<T>::Encode(component);
    REQUIRE(payload);
    ComponentChunk* chunk = scene.FindComponent(ComponentCodec<T>::type_id);
    if (chunk == nullptr) {
        ComponentChunk created;
        created.type = ComponentCodec<T>::type_id;
        created.schema_version = ComponentCodec<T>::schema_version;
        scene.components.push_back(std::move(created));
        chunk = &scene.components.back();
    }
    chunk->owners.push_back(owner);
    chunk->payloads.push_back(payload.Value());
}

SceneData MakeScene() {
    SceneData scene;
    scene.pipeline_settings = Guid('1');
    scene.frame_settings = Guid('2');
    scene.post_process_profile = Guid('3');
    scene.shadow_settings = Guid('4');
    scene.volumetric_fog_profile = Guid('5');

    SceneEntityRecord root;
    root.id = {1};
    root.name = "Root";
    root.transform.position = {1.0f, 2.0f, 3.0f};
    scene.entities.push_back(root);

    SceneEntityRecord child;
    child.id = {2};
    child.parent = {1};
    child.name = "Child";
    child.transform.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    scene.entities.push_back(child);

    parcel::scene::TransformComponent transform;
    transform.position = {4.0f, 5.0f, 6.0f};
    transform.parent = {1};
    AddComponent(scene, {2}, transform);

    CameraComponent camera;
    camera.yfov = 0.9f;
    camera.culling_mask = 0x00ff00ffU;
    AddComponent(scene, {2}, camera);

    parcel::scene::MeshRendererComponent renderer;
    renderer.mesh = Guid('a');
    renderer.materials = {Guid('b'), Guid('c')};
    renderer.submesh_materials = {0, 1};
    AddComponent(scene, {2}, renderer);

    LightComponent light;
    light.cookie = Guid('6');
    light.ies = Guid('7');
    AddComponent(scene, {2}, light);

    AnimationPlayerComponent animation;
    animation.clips = {Guid('8'), Guid('9')};
    AddComponent(scene, {2}, animation);

    SkinComponent skin;
    skin.joints = {SceneEntityId{1}, SceneEntityId{2}};
    skin.inverse_bind_matrices.resize(2);
    skin.inverse_bind_matrices[0].m[12] = 1.0f;
    skin.inverse_bind_matrices[1].m[13] = 2.0f;
    AddComponent(scene, {2}, skin);

    MorphComponent morph;
    morph.weights = {0.25f, 0.75f};
    AddComponent(scene, {2}, morph);
    return scene;
}

class MockSceneLoader final : public parcel::scene::ISceneLoader {
  public:
    parcel::core::Result<parcel::scene::SceneInstance> Instantiate(const SceneData& scene,
                                                                   void* registry) override {
        parcel::scene::SceneInstance instance;
        instance.registry = registry;
        for (const SceneEntityRecord& entity : scene.entities) {
            if (!entity.parent.IsRoot() && scene.FindEntity(entity.parent) == nullptr) {
                return parcel::core::MakeError(parcel::core::ErrorCode::Corrupt,
                                               "unresolved parent entity");
            }
            instance.entities.push_back(entity.id);
        }
        return instance;
    }

    parcel::core::Result<void> Destroy(parcel::scene::SceneInstance& instance) override {
        for (const SceneEntityId entity : instance.entities) {
            if (entity.IsRoot()) {
                return parcel::core::MakeError(parcel::core::ErrorCode::Corrupt,
                                               "invalid instance entity");
            }
        }
        instance.entities.clear();
        return {};
    }
};

} // namespace

TEST_CASE("standard component codecs round-trip") {
    CheckComponentRoundTrip(parcel::scene::TransformComponent{});
    CheckComponentRoundTrip(CameraComponent{});
    CheckComponentRoundTrip(parcel::scene::LightComponent{});
    CheckComponentRoundTrip(parcel::scene::MeshRendererComponent{});
    AnimationPlayerComponent animation_player;
    animation_player.clips = {Guid('8'), Guid('9')};
    CheckComponentRoundTrip(animation_player);
    SkinComponent skin;
    skin.joints = {SceneEntityId{1}, SceneEntityId{2}};
    skin.inverse_bind_matrices.resize(2);
    skin.inverse_bind_matrices[0].m[12] = 1.0f;
    CheckComponentRoundTrip(skin);
    MorphComponent morph;
    morph.weights = {0.25f, 0.75f};
    CheckComponentRoundTrip(morph);
    CheckComponentRoundTrip(parcel::scene::DecalComponent{});
    CheckComponentRoundTrip(parcel::scene::ReflectionProbeComponent{});
    CheckComponentRoundTrip(parcel::scene::LocalFogVolumeComponent{});
    CheckComponentRoundTrip(parcel::scene::AudioSourceComponent{});
    parcel::scene::AudioSourceMixComponent source_mix;
    source_mix.bus = parcel::scene::AudioBus::Music;
    source_mix.priority = 7;
    source_mix.occlusion_enabled = true;
    source_mix.occlusion_gain = 0.35f;
    source_mix.occlusion_low_pass_gain = 0.6f;
    source_mix.occlusion_low_pass_gain_high_frequency = 0.2f;
    CheckComponentRoundTrip(source_mix);
    parcel::scene::AudioReverbZoneComponent reverb_zone;
    reverb_zone.half_extents = {2.0f, 3.0f, 4.0f};
    reverb_zone.preset = parcel::scene::AudioReverbPreset::Room;
    reverb_zone.priority = 3;
    reverb_zone.transition_seconds = 0.25f;
    reverb_zone.enabled = false;
    CheckComponentRoundTrip(reverb_zone);
    CheckComponentRoundTrip(parcel::scene::AudioListenerComponent{});
    CHECK(StandardComponentRegistry().Find(parcel::scene::kAudioSourceMixComponentType) != nullptr);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kAudioReverbZoneComponentType) !=
          nullptr);
    CheckComponentRoundTrip(parcel::scene::RigidBodyComponent{});
    ColliderComponent collider;
    collider.shape = parcel::scene::ColliderShape::ConvexHull;
    CheckComponentRoundTrip(collider);
    parcel::scene::MeshCollisionSettingsComponent collision_settings;
    collision_settings.double_sided = true;
    collision_settings.convex = true;
    collision_settings.walkable = true;
    CheckComponentRoundTrip(collision_settings);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kMeshCollisionSettingsComponentType) !=
          nullptr);
    parcel::scene::CompoundColliderComponent compound;
    compound.parts.resize(4);
    compound.parts[0].shape = parcel::scene::CompoundPartShape::Box;
    compound.parts[0].center = {1.0f, 2.0f, 3.0f};
    compound.parts[0].rotation = {0.0f, 0.3826834f, 0.0f, 0.9238795f};
    compound.parts[0].size = {1.0f, 2.0f, 3.0f};
    compound.parts[1].shape = parcel::scene::CompoundPartShape::Sphere;
    compound.parts[1].center = {-1.0f, 0.5f, 0.0f};
    compound.parts[1].size = {0.5f, 0.5f, 0.5f};
    compound.parts[2].shape = parcel::scene::CompoundPartShape::Capsule;
    compound.parts[2].center = {0.0f, -0.5f, 0.0f};
    compound.parts[2].size = {0.4f, 1.5f, 0.4f};
    compound.parts[3].shape = parcel::scene::CompoundPartShape::ConvexHull;
    compound.parts[3].center = {2.0f, 0.0f, 0.0f};
    compound.parts[3].size = {1.0f, 1.0f, 1.0f};
    compound.parts[3].vertices = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.0f, 0.5f, -0.5f}, {0.0f, 0.0f, 0.5f}};
    compound.revision = 7;
    compound.trigger = true;
    compound.friction = 0.25f;
    compound.restitution = 0.4f;
    compound.layer = 3;
    compound.mask = 0x00ffU;
    CheckComponentRoundTrip(compound);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kCompoundColliderComponentType) !=
          nullptr);
    CheckComponentRoundTrip(parcel::scene::CharacterControllerComponent{});
    parcel::scene::JointComponent joint;
    joint.connected = SceneEntityId{2};
    joint.kind = parcel::scene::JointKind::Hinge;
    joint.anchor_a = {1.0f, 2.0f, 3.0f};
    joint.anchor_b = {4.0f, 5.0f, 6.0f};
    joint.axis = {0.0f, 1.0f, 0.0f};
    joint.min_distance = 0.5f;
    joint.max_distance = 2.0f;
    joint.min_angle = -0.25f;
    joint.max_angle = 0.75f;
    CheckComponentRoundTrip(joint);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kJointComponentType) != nullptr);
    parcel::scene::WheeledVehicleComponent vehicle;
    vehicle.chassis = SceneEntityId{2};
    vehicle.wheels.resize(2);
    vehicle.wheels[0].position = {-0.8f, 0.0f, 1.0f};
    vehicle.wheels[0].radius = 0.3f;
    vehicle.wheels[0].width = 0.2f;
    vehicle.wheels[0].suspension_min_length = 0.15f;
    vehicle.wheels[0].suspension_max_length = 0.45f;
    vehicle.wheels[0].steerable = true;
    vehicle.wheels[1].position = {0.8f, 0.0f, 1.0f};
    vehicle.wheels[0].max_steer_angle = 28.0f;
    vehicle.wheels[0].brake_torque = 1200.0f;
    vehicle.wheels[0].handbrake_torque = 6000.0f;
    vehicle.wheels[0].suspension_frequency = 2.2f;
    vehicle.wheels[0].suspension_damping = 0.7f;
    vehicle.wheels[0].tire_friction = 1.4f;
    vehicle.up = {0.0f, 1.0f, 0.0f};
    vehicle.forward = {0.0f, 0.0f, 1.0f};
    vehicle.max_pitch_roll_angle = 0.5f;
    vehicle.max_engine_torque = 400.0f;
    vehicle.engine_idle_rpm = 900.0f;
    vehicle.engine_max_rpm = 7000.0f;
    vehicle.engine_torque_curve = {{900.0f, 0.7f}, {4200.0f, 1.0f}, {7000.0f, 0.55f}};
    vehicle.differential_torque_split = 0.45f;
    vehicle.anti_roll_bar_stiffness = 1800.0f;
    CheckComponentRoundTrip(vehicle);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kWheeledVehicleComponentType) != nullptr);
    parcel::scene::RagdollComponent ragdoll;
    ragdoll.bones.resize(2);
    ragdoll.bones[0].entity = SceneEntityId{20};
    ragdoll.bones[0].anchor = {1.0f, 2.0f, 3.0f};
    ragdoll.bones[0].radius = 0.1f;
    ragdoll.bones[0].half_height = 0.25f;
    ragdoll.bones[0].mass = 2.0f;
    ragdoll.bones[1].entity = SceneEntityId{30};
    ragdoll.bones[1].parent = SceneEntityId{20};
    ragdoll.bones[1].anchor = {4.0f, 5.0f, 6.0f};
    ragdoll.layer = 2;
    ragdoll.mask = 0x00ffU;
    ragdoll.use_gravity = false;
    ragdoll.active = false;
    CheckComponentRoundTrip(ragdoll);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kRagdollComponentType) != nullptr);
    parcel::scene::ScriptComponent script;
    script.class_name = "Player";
    script.properties.properties.push_back(
        {"speed", parcel::scene::PropertyType::Float, false, 0, 3.5f});
    CheckComponentRoundTrip(script);
}

TEST_CASE("planar light components round-trip") {
    parcel::scene::PlanarLightComponent light;
    light.shape = parcel::scene::PlanarLightShape::Freeform;
    light.color = {0.2f, 0.4f, 0.6f, 0.8f};
    light.intensity = 2.5f;
    light.falloff_intensity = 0.35f;
    light.falloff_distance = 1.75f;
    light.point_inner_radius = 0.25f;
    light.point_outer_radius = 4.5f;
    light.point_inner_angle = 30.0f;
    light.point_outer_angle = 120.0f;
    light.shape_path = {{-1.0f, -2.0f}, {3.0f, -2.0f}, {0.0f, 4.0f}};
    light.cookie = Guid('a');
    light.blend_style = 2;
    light.light_order = 7;
    light.overlap_operation = parcel::scene::PlanarLightOverlapOperation::AlphaBlend;
    light.use_normal_map = true;
    light.normal_map_distance = 6.0f;
    light.shadows_enabled = false;
    light.shadow_intensity = 0.8f;
    light.shadow_softness = 0.2f;
    light.shadow_softness_falloff = 0.6f;
    light.volumetric_enabled = true;
    light.volume_intensity = 0.45f;
    light.volumetric_shadows = true;
    light.shadow_volume_intensity = 0.9f;
    light.target_sorting_layers = {1, -1, 42};
    light.light_layer_mask = 0x00ffU;
    light.enabled = false;
    CheckComponentRoundTrip(light);

    parcel::scene::PlanarShadowCasterComponent caster;
    caster.sprite = Guid('b');
    caster.shape_path = {{0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 3.0f}, {0.0f, 3.0f}};
    caster.alpha_cutoff = 0.25f;
    caster.casts_shadows = false;
    caster.self_shadows = true;
    caster.target_sorting_layers = {4, 9};
    caster.light_layer_mask = 0x0101U;
    caster.enabled = false;
    CheckComponentRoundTrip(caster);

    parcel::scene::PlanarLightSettingsComponent settings;
    settings.styles[0].enabled = false;
    settings.styles[1].blend_mode = parcel::scene::PlanarLightBlendMode::Subtractive;
    settings.styles[2].mask_channel = parcel::scene::PlanarLightMaskChannel::OneMinusG;
    settings.styles[3] = {true, parcel::scene::PlanarLightBlendMode::Multiply,
                          parcel::scene::PlanarLightMaskChannel::A};
    CheckComponentRoundTrip(settings);

    const auto& registry = StandardComponentRegistry();
    const auto* lightInfo = registry.Find(parcel::scene::kPlanarLightComponentType);
    const auto* casterInfo = registry.Find(parcel::scene::kPlanarShadowCasterComponentType);
    const auto* settingsInfo = registry.Find(parcel::scene::kPlanarLightSettingsComponentType);
    REQUIRE(lightInfo != nullptr);
    REQUIRE(casterInfo != nullptr);
    REQUIRE(settingsInfo != nullptr);
    CHECK(lightInfo->id == 33);
    CHECK(casterInfo->id == 34);
    CHECK(settingsInfo->id == 35);
    CHECK(lightInfo->schema_version == 1);
    CHECK(casterInfo->schema_version == 1);
    CHECK(settingsInfo->schema_version == 1);
}

TEST_CASE("planar light codec rejects excessive shape and sorting layers") {
    parcel::scene::PlanarLightComponent light;
    light.shape_path.assign(parcel::scene::kMaxPlanarShapePoints + 1, parcel::Vec2{});
    CHECK_FALSE(ComponentCodec<parcel::scene::PlanarLightComponent>::Encode(light));

    light.shape_path.clear();
    light.target_sorting_layers.assign(parcel::scene::kMaxPlanarTargetSortingLayers + 1, 0);
    CHECK_FALSE(ComponentCodec<parcel::scene::PlanarLightComponent>::Encode(light));

    parcel::scene::PlanarShadowCasterComponent caster;
    caster.shape_path.assign(parcel::scene::kMaxPlanarShapePoints + 1, parcel::Vec2{});
    CHECK_FALSE(ComponentCodec<parcel::scene::PlanarShadowCasterComponent>::Encode(caster));

    const auto encoded = ComponentCodec<parcel::scene::PlanarLightComponent>::Encode({});
    REQUIRE(encoded);
    std::vector<std::byte> payload = encoded.Value();
    payload[0] = std::byte{0};
    CHECK_FALSE(ComponentCodec<parcel::scene::PlanarLightComponent>::Decode(payload));
}

TEST_CASE("planar light references include cookie and caster sprite") {
    SceneData scene = MakeScene();
    parcel::scene::PlanarLightComponent light;
    light.cookie = Guid('c');
    AddComponent(scene, {2}, light);
    parcel::scene::PlanarShadowCasterComponent caster;
    caster.sprite = Guid('d');
    AddComponent(scene, {2}, caster);

    std::vector<AssetGuid> references;
    REQUIRE(parcel::scene::CollectSceneReferences(scene, StandardComponentRegistry(), references));
    CHECK(std::find(references.begin(), references.end(), Guid('c')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('d')) != references.end());

    const auto encoded = parcel::scene::EncodeScene(scene, StandardComponentRegistry());
    REQUIRE(encoded);
    const auto decoded = parcel::scene::DecodeScene(encoded.Value(), StandardComponentRegistry());
    REQUIRE(decoded);
    CHECK(decoded.Value().FindComponent(parcel::scene::kPlanarLightComponentType) != nullptr);
    CHECK(decoded.Value().FindComponent(parcel::scene::kPlanarShadowCasterComponentType) !=
          nullptr);
}

TEST_CASE("sprite renderer v3 round-trips lit and normal map strength") {
    parcel::scene::SpriteRendererComponent sprite;
    sprite.sprite = Guid('a');
    sprite.size = {2.0f, 3.0f};
    sprite.mask_interaction = parcel::scene::SpriteMaskInteraction::VisibleOutside;
    sprite.lit = false;
    sprite.normal_map_strength = 0.35f;
    CheckComponentRoundTrip(sprite);
}

TEST_CASE("sprite renderer decodes v2 extension without planar fields") {
    parcel::serialize::BinaryWriter writer;
    REQUIRE(writer.WriteGuid128(Guid('a')));
    REQUIRE(parcel::serialize::WriteVec4(writer, {1.0f, 1.0f, 1.0f, 1.0f}));
    REQUIRE(writer.WriteBool(false));
    REQUIRE(writer.WriteBool(false));
    REQUIRE(writer.WriteBool(false));
    REQUIRE(writer.WriteF32(0.5f));
    REQUIRE(writer.WriteI32(0));
    REQUIRE(writer.WriteI32(0));
    REQUIRE(writer.WriteI32(0));
    REQUIRE(writer.WriteU16(0xffffU));
    REQUIRE(writer.WriteBool(false));
    REQUIRE(writer.WriteBool(false));
    REQUIRE(writer.WriteU32(0x32525053U));
    REQUIRE(writer.WriteU32(2U));
    REQUIRE(parcel::serialize::WriteVec2(writer, {2.0f, 3.0f}));
    REQUIRE(writer.WriteU8(0));
    REQUIRE(writer.WriteU8(0));
    REQUIRE(writer.WriteU8(0));
    REQUIRE(writer.WriteU8(2));
    const auto decoded =
        ComponentCodec<parcel::scene::SpriteRendererComponent>::Decode(writer.Release());
    REQUIRE(decoded);
    CHECK(decoded.Value().lit);
    CHECK(decoded.Value().normal_map_strength == Catch::Approx(1.0f));
    CHECK(decoded.Value().mask_interaction == parcel::scene::SpriteMaskInteraction::VisibleOutside);
}

TEST_CASE("compound collider codec rejects excessive parts") {
    parcel::scene::CompoundColliderComponent too_many;
    too_many.parts.assign(parcel::scene::kMaxCompoundColliderParts + 1,
                          parcel::scene::CompoundColliderPart{});
    CHECK_FALSE(ComponentCodec<parcel::scene::CompoundColliderComponent>::Encode(too_many));
}

TEST_CASE("wheeled vehicle codec reads legacy payload without tuning fields") {
    parcel::serialize::BinaryWriter writer;
    REQUIRE(writer.WriteU64(2));
    REQUIRE(writer.WriteU32(1));
    REQUIRE(parcel::serialize::WriteVec3(writer, {0.0f, 0.5f, 0.0f}));
    REQUIRE(writer.WriteF32(1.0f));
    REQUIRE(writer.WriteF32(0.2f));
    REQUIRE(writer.WriteF32(0.1f));
    REQUIRE(writer.WriteF32(0.3f));
    REQUIRE(writer.WriteBool(true));
    REQUIRE(parcel::serialize::WriteVec3(writer, {0.0f, 1.0f, 0.0f}));
    REQUIRE(parcel::serialize::WriteVec3(writer, {0.0f, 0.0f, 1.0f}));
    REQUIRE(writer.WriteF32(0.25f));
    REQUIRE(writer.WriteF32(300.0f));
    const std::vector<std::byte> legacy = writer.Release();

    const auto decoded = ComponentCodec<parcel::scene::WheeledVehicleComponent>::Decode(legacy);
    REQUIRE(decoded);
    const auto& vehicle = decoded.Value();
    REQUIRE(vehicle.wheels.size() == 1);
    CHECK(vehicle.wheels[0].steerable);
    CHECK(vehicle.wheels[0].max_steer_angle == Catch::Approx(35.0f));
    CHECK(vehicle.wheels[0].brake_torque == Catch::Approx(1500.0f));
    CHECK(vehicle.wheels[0].suspension_frequency == Catch::Approx(1.5f));
    CHECK(vehicle.wheels[0].tire_friction == Catch::Approx(1.0f));
    CHECK(vehicle.engine_idle_rpm == Catch::Approx(1000.0f));
    CHECK(vehicle.engine_max_rpm == Catch::Approx(6000.0f));
    CHECK(vehicle.differential_torque_split == Catch::Approx(0.5f));
    CHECK(vehicle.anti_roll_bar_stiffness == Catch::Approx(0.0f));
    CHECK(vehicle.engine_torque_curve.empty());
}

TEST_CASE("morph component codec rejects excessive or non-finite weights") {
    MorphComponent too_many;
    too_many.weights.assign(parcel::scene::kMaxMorphWeights + 1, 0.0f);
    CHECK_FALSE(ComponentCodec<MorphComponent>::Encode(too_many));

    MorphComponent not_finite;
    not_finite.weights = {std::numeric_limits<float>::quiet_NaN()};
    CHECK_FALSE(ComponentCodec<MorphComponent>::Encode(not_finite));
}

TEST_CASE("component codec rejects truncated and trailing payloads") {
    const auto encoded = ComponentCodec<CameraComponent>::Encode(CameraComponent{});
    REQUIRE(encoded);
    std::vector<std::byte> payload = encoded.Value();
    payload.push_back(std::byte{0});
    CHECK_FALSE(ComponentCodec<CameraComponent>::Decode(payload));
    payload.pop_back();
    payload.pop_back();
    CHECK_FALSE(ComponentCodec<CameraComponent>::Decode(payload));
}

TEST_CASE("scene codec round-trips entities and components") {
    const SceneData scene = MakeScene();
    const auto encoded = parcel::scene::EncodeScene(scene, StandardComponentRegistry());
    REQUIRE(encoded);
    const auto decoded = parcel::scene::DecodeScene(encoded.Value(), StandardComponentRegistry());
    REQUIRE(decoded);
    CHECK(decoded.Value().entities.size() == 2);
    CHECK(decoded.Value().entities[1].parent == SceneEntityId{1});
    CHECK(decoded.Value().pipeline_settings == Guid('1'));
    REQUIRE(decoded.Value().FindComponent(parcel::scene::kCameraComponentType) != nullptr);
    const auto& chunk = *decoded.Value().FindComponent(parcel::scene::kCameraComponentType);
    REQUIRE(chunk.payloads.size() == 1);
    const auto camera = ComponentCodec<CameraComponent>::Decode(chunk.payloads[0]);
    REQUIRE(camera);
    CHECK(camera.Value().yfov == 0.9f);
}

TEST_CASE("scene validation rejects unknown type version and cycles") {
    SceneData scene = MakeScene();
    scene.components[0].type = 999;
    CHECK_FALSE(parcel::scene::EncodeScene(scene, StandardComponentRegistry()));

    scene = MakeScene();
    scene.components[0].schema_version = 99;
    CHECK_FALSE(parcel::scene::EncodeScene(scene, StandardComponentRegistry()));

    scene = MakeScene();
    scene.entities[0].parent = {2};
    CHECK_FALSE(parcel::scene::EncodeScene(scene, StandardComponentRegistry()));

    scene = MakeScene();
    ComponentChunk& skin_chunk = *scene.FindComponent(parcel::scene::kSkinComponentType);
    SkinComponent orphan_skin;
    orphan_skin.joints = {SceneEntityId{99}};
    orphan_skin.inverse_bind_matrices.resize(1);
    skin_chunk.payloads[0] = ComponentCodec<SkinComponent>::Encode(orphan_skin).Value();
    CHECK_FALSE(parcel::scene::EncodeScene(scene, StandardComponentRegistry()));

    scene = MakeScene();
    TransformComponent orphan_transform;
    orphan_transform.parent = {99};
    ComponentChunk& transform_chunk = scene.components[0];
    transform_chunk.payloads[0] =
        ComponentCodec<TransformComponent>::Encode(orphan_transform).Value();
    CHECK_FALSE(parcel::scene::EncodeScene(scene, StandardComponentRegistry()));
}

TEST_CASE("scene references include assets and settings") {
    SceneData scene = MakeScene();
    std::vector<AssetGuid> references;
    const auto result =
        parcel::scene::CollectSceneReferences(scene, StandardComponentRegistry(), references);
    REQUIRE(result);
    CHECK(std::find(references.begin(), references.end(), Guid('a')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('b')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('4')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('6')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('7')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('8')) != references.end());
    CHECK(std::find(references.begin(), references.end(), Guid('9')) != references.end());
}

TEST_CASE("scene loader contract creates and destroys a mock instance") {
    const SceneData scene = MakeScene();
    MockSceneLoader loader;
    auto instance = loader.Instantiate(scene, nullptr);
    REQUIRE(instance);
    CHECK(instance.Value().entities.size() == 2);
    CHECK(loader.Destroy(instance.Value()));
    CHECK(instance.Value().entities.empty());
}

TEST_CASE("AI component codecs and references round-trip") {
    parcel::scene::NavAgentComponent agent;
    agent.agent_type = 1;
    agent.speed = 5.0f;
    agent.avoidance = parcel::scene::NavAgentAvoidance::Crowd;
    CheckComponentRoundTrip(agent);

    parcel::scene::NavMeshVolumeComponent volume;
    volume.center = {1.0f, 0.0f, 2.0f};
    volume.extents = {10.0f, 4.0f, 6.0f};
    volume.source = parcel::scene::NavMeshVolumeSource::Collision;
    CheckComponentRoundTrip(volume);

    parcel::scene::BehaviorTreeComponent tree;
    tree.asset = Guid('f');
    tree.tick_interval = 0.25f;
    parcel::scene::BlackboardValue bool_value;
    bool_value.name = "alert";
    bool_value.type = parcel::scene::BlackboardValueType::Bool;
    bool_value.bool_value = true;
    tree.blackboard.push_back(bool_value);
    parcel::scene::BlackboardValue vec_value;
    vec_value.name = "home";
    vec_value.type = parcel::scene::BlackboardValueType::Vec3;
    vec_value.vec3_value = {1.0f, 2.0f, 3.0f};
    tree.blackboard.push_back(vec_value);
    CheckComponentRoundTrip(tree);

    CHECK(StandardComponentRegistry().Find(parcel::scene::kNavAgentComponentType) != nullptr);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kNavMeshVolumeComponentType) != nullptr);
    CHECK(StandardComponentRegistry().Find(parcel::scene::kBehaviorTreeComponentType) != nullptr);

    SceneData scene = MakeScene();
    AddComponent(scene, {2}, agent);
    AddComponent(scene, {2}, volume);
    AddComponent(scene, {2}, tree);

    std::vector<AssetGuid> references;
    REQUIRE(parcel::scene::CollectSceneReferences(scene, StandardComponentRegistry(), references));
    CHECK(std::find(references.begin(), references.end(), Guid('f')) != references.end());

    const auto encoded = parcel::scene::EncodeScene(scene, StandardComponentRegistry());
    REQUIRE(encoded);
    const auto decoded = parcel::scene::DecodeScene(encoded.Value(), StandardComponentRegistry());
    REQUIRE(decoded);
    CHECK(decoded.Value().FindComponent(parcel::scene::kNavAgentComponentType) != nullptr);
    CHECK(decoded.Value().FindComponent(parcel::scene::kNavMeshVolumeComponentType) != nullptr);
    CHECK(decoded.Value().FindComponent(parcel::scene::kBehaviorTreeComponentType) != nullptr);
}

TEST_CASE("2d physics components roundtrip") {
    parcel::scene::RigidBody2DComponent body;
    body.motion_type = parcel::scene::MotionType::Kinematic;
    body.mass = 2.5f;
    body.gravity_scale = 0.25f;
    body.linear_damping = 0.1f;
    body.angular_damping = 0.2f;
    body.fixed_rotation = true;
    body.enabled = false;
    body.continuous = true;
    CheckComponentRoundTrip(body);

    parcel::scene::Collider2DComponent collider;
    collider.shape = parcel::scene::Collider2DShape::Polygon;
    collider.size = {2.0f, 3.0f};
    collider.radius = 0.75f;
    collider.offset = {0.5f, -0.25f};
    collider.points = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}};
    collider.trigger = true;
    collider.enabled = false;
    collider.friction = 0.2f;
    collider.restitution = 0.4f;
    collider.layer = 3;
    collider.mask = 0x12U;
    collider.one_way = true;
    CheckComponentRoundTrip(collider);

    parcel::scene::WheeledVehicle2DComponent vehicle2d;
    parcel::scene::WheeledVehicle2DWheelComponent vehicleWheel;
    vehicleWheel.wheel = SceneEntityId{43};
    vehicleWheel.anchor_a = {1.0f, -0.5f};
    vehicleWheel.anchor_b = {0.0f, 0.0f};
    vehicleWheel.axis = {0.0f, 1.0f};
    vehicleWheel.frequency = 3.0f;
    vehicleWheel.damping = 0.5f;
    vehicleWheel.enable_limit = true;
    vehicleWheel.min_limit = -0.5f;
    vehicleWheel.max_limit = 0.5f;
    vehicleWheel.enable_motor = true;
    vehicleWheel.max_motor_torque = 250.0f;
    vehicleWheel.drive = true;
    vehicle2d.wheels.push_back(vehicleWheel);
    vehicle2d.motor_speed = 2.0f;
    vehicle2d.enabled = false;
    CheckComponentRoundTrip(vehicle2d);

    parcel::scene::Joint2DComponent joint;
    joint.connected = SceneEntityId{42};
    joint.kind = parcel::scene::Joint2DKind::Revolute;
    joint.anchor_a = {0.1f, 0.2f};
    joint.anchor_b = {-0.3f, 0.4f};
    joint.axis = {0.0f, 1.0f};
    joint.length = 2.0f;
    joint.enable_limit = true;
    joint.min_limit = -1.0f;
    joint.max_limit = 1.0f;
    joint.enable_motor = true;
    joint.motor_speed = 3.0f;
    joint.max_motor_force = 50.0f;
    joint.frequency = 4.0f;
    joint.damping = 0.7f;
    joint.collide_connected = true;
    joint.enabled = false;
    CheckComponentRoundTrip(joint);

    const auto& registry = StandardComponentRegistry();
    CHECK(registry.Find(parcel::scene::kRigidBody2DComponentType) != nullptr);
    CHECK(registry.Find(parcel::scene::kCollider2DComponentType) != nullptr);
    CHECK(registry.Find(parcel::scene::kJoint2DComponentType) != nullptr);
    CHECK(registry.Find(parcel::scene::kWheeledVehicle2DComponentType) != nullptr);
}
