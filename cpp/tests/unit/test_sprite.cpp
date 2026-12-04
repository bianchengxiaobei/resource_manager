#include <catch_amalgamated.hpp>

#include "parcel/assets/asset_codec.hpp"
#include "parcel/assets/serializers.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/import/importers.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/import/pipeline.hpp"
#include "parcel/pack/pack.hpp"
#include "parcel/scene/component_codec.hpp"
#include "parcel/scene/scene_data.hpp"
#include "parcel/serialize/asset_file.hpp"
#include "parcel/serialize/binary.hpp"
#include "parcel/serialize/manifest.hpp"
#include "parcel/serialize/math_io.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace parcel;
using parcel::assets::AssetObject;
using parcel::assets::SpriteAsset;
using parcel::assets::TypeRegistry;
using parcel::core::AssetGuid;
using parcel::scene::ComponentCodec;
using parcel::scene::SpriteDrawMode;
using parcel::scene::SpriteMaskComponent;
using parcel::scene::SpriteMaskInteraction;
using parcel::scene::SpriteRendererComponent;
using parcel::scene::SpriteSortPoint;
using parcel::scene::SpriteTileMode;
using parcel::test::TempDir;
using parcel::test::ToUtf8;

namespace {

AssetGuid Guid(char value) {
    std::string text = "00112233445566778899aabbccddee0";
    text.push_back(value);
    return AssetGuid::FromHex(text).Value();
}

TypeRegistry MakeRegistry() {
    TypeRegistry registry;
    REQUIRE(assets::RegisterStandardAssetSerializers(registry));
    return registry;
}

void WriteTga(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
              std::span<const std::uint8_t> rgba) {
    std::vector<std::uint8_t> file(18, 0);
    file[2] = 2;
    file[12] = static_cast<std::uint8_t>(width);
    file[13] = static_cast<std::uint8_t>(width >> 8U);
    file[14] = static_cast<std::uint8_t>(height);
    file[15] = static_cast<std::uint8_t>(height >> 8U);
    file[16] = 32;
    file[17] = 8;
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        file.push_back(rgba[i + 2]);
        file.push_back(rgba[i + 1]);
        file.push_back(rgba[i]);
        file.push_back(rgba[i + 3]);
    }
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out);
    out.write(reinterpret_cast<const char*>(file.data()),
              static_cast<std::streamsize>(file.size()));
    REQUIRE(out);
}

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(out);
}

std::shared_ptr<AssetObject> DecodeAssetFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file);
    file.seekg(0, std::ios::end);
    const auto size = static_cast<std::size_t>(file.tellg());
    file.seekg(0, std::ios::beg);
    std::vector<std::byte> bytes(size);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    REQUIRE(file);
    TypeRegistry registry = MakeRegistry();
    auto decoded = assets::DecodeAssetBytes(bytes, registry);
    REQUIRE(decoded);
    return decoded.Value();
}

void CheckSpriteSheetFailure(std::string_view sheet, std::string_view expectedError) {
    TempDir directory("sprite_sheet_failure");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "hero.tga", 2, 2, pixels);
    WriteText(source / "hero.spritesheet", sheet);

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(output);
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    CHECK(summary.Value().failed == 1);
    const auto failed = std::find_if(
        summary.Value().entries.begin(), summary.Value().entries.end(),
        [](const import::ImportReportEntry& entry) { return entry.status == "failed"; });
    REQUIRE(failed != summary.Value().entries.end());
    CHECK(failed->error.find(std::string(expectedError)) != std::string::npos);
}

} // namespace

TEST_CASE("sprite asset round-trips metadata and references its texture") {
    TypeRegistry registry = MakeRegistry();
    SpriteAsset sprite;
    sprite.name = "hero";
    sprite.texture = Guid('a');
    sprite.rect = Vec4{4.0f, 8.0f, 32.0f, 16.0f};
    sprite.pivot = Vec2{0.25f, 0.75f};
    sprite.pixels_per_unit = 16.0f;
    sprite.border = Vec4{1.0f, 2.0f, 3.0f, 4.0f};
    sprite.outline = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}};
    sprite.physics_shape = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.5f, 0.75f}};
    sprite.physics_shapes = {{{0.1f, 0.1f}, {0.4f, 0.1f}, {0.4f, 0.4f}},
                             {{0.6f, 0.6f}, {0.9f, 0.6f}, {0.9f, 0.9f}}};
    sprite.secondary_textures = {{"_NormalMap", Guid('b')}, {"_AlphaTex", Guid('c')}};
    sprite.source_texture = Guid('d');
    sprite.source_rect = {2.0f, 4.0f, 8.0f, 16.0f};
    sprite.atlas_page = 2;
    sprite.bones = {{"root", "Root", "", {8.0f, 8.0f}, 0.0f, 8.0f},
                    {"tip", "Tip", "root", {8.0f, 0.0f}, 45.0f, 4.0f}};
    sprite.skin.columns = 1;
    sprite.skin.rows = 1;
    sprite.skin.vertices.resize(4);
    for (std::size_t index = 0; index < sprite.skin.vertices.size(); ++index) {
        sprite.skin.vertices[index].count = 1;
        sprite.skin.vertices[index].influences[0] =
            parcel::assets::SpriteSkinWeight{static_cast<std::uint16_t>(index / 2U), 1.0f};
    }

    const auto encoded = assets::EncodeAssetBytes(sprite, registry);
    REQUIRE(encoded);
    const auto decoded = assets::DecodeAssetBytes(encoded.Value(), registry);
    REQUIRE(decoded);
    const auto* result = dynamic_cast<const SpriteAsset*>(decoded.Value().get());
    REQUIRE(result != nullptr);
    CHECK(result->name == sprite.name);
    CHECK(result->texture == sprite.texture);
    CHECK(result->rect == sprite.rect);
    CHECK(result->pivot == sprite.pivot);
    CHECK(result->pixels_per_unit == sprite.pixels_per_unit);
    CHECK(result->border == sprite.border);
    CHECK(result->outline == sprite.outline);
    CHECK(result->physics_shape == sprite.physics_shape);
    CHECK(result->physics_shapes == sprite.physics_shapes);
    CHECK(result->secondary_textures == sprite.secondary_textures);
    CHECK(result->source_texture == sprite.source_texture);
    CHECK(result->source_rect == sprite.source_rect);
    CHECK(result->atlas_page == sprite.atlas_page);
    CHECK(result->bones == sprite.bones);
    CHECK(result->skin == sprite.skin);

    const assets::ITypeSerializer* serializer = registry.Find(assets::kSpriteAssetType);
    REQUIRE(serializer != nullptr);
    CHECK(serializer->TypeName() == "SpriteAsset");
    CHECK(serializer->Version() == 6);
    CHECK(serializer->SupportsVersion(1));
    CHECK(serializer->SupportsVersion(2));
    CHECK(serializer->SupportsVersion(3));
    CHECK(serializer->SupportsVersion(4));
    CHECK(serializer->SupportsVersion(5));
    CHECK(serializer->SupportsVersion(6));
    std::vector<AssetGuid> references;
    REQUIRE(serializer->CollectReferences(sprite, references));
    REQUIRE(references.size() == 3);
    CHECK(references[0] == sprite.texture);
    CHECK(references[1] == sprite.secondary_textures[0].texture);
    CHECK(references[2] == sprite.secondary_textures[1].texture);
}

TEST_CASE("sprite renderer component round-trips") {
    SpriteRendererComponent renderer;
    renderer.sprite = Guid('b');
    renderer.color = Vec4{0.5f, 0.25f, 1.0f, 0.75f};
    renderer.flip_x = true;
    renderer.alpha_clip = true;
    renderer.alpha_cutoff = 0.25f;
    renderer.sorting_layer = 3;
    renderer.sorting_order = -2;
    renderer.renderer_priority = 7;
    renderer.light_layer_mask = 0x00ffU;
    renderer.receive_shadows = true;
    renderer.size = Vec2{3.5f, 2.0f};
    renderer.draw_mode = SpriteDrawMode::Tiled;
    renderer.tile_mode = SpriteTileMode::Adaptive;
    renderer.sort_point = SpriteSortPoint::Pivot;
    renderer.mask_interaction = SpriteMaskInteraction::VisibleOutside;

    const auto encoded = ComponentCodec<SpriteRendererComponent>::Encode(renderer);
    REQUIRE(encoded);
    const auto decoded = ComponentCodec<SpriteRendererComponent>::Decode(encoded.Value());
    REQUIRE(decoded);
    CHECK(decoded.Value() == renderer);
}

TEST_CASE("sprite renderer component decodes legacy payloads") {
    SpriteRendererComponent expected;
    expected.sprite = Guid('c');
    expected.color = Vec4{0.25f, 0.5f, 0.75f, 1.0f};
    expected.flip_x = true;
    expected.alpha_clip = true;
    expected.alpha_cutoff = 0.125f;
    expected.sorting_layer = 2;
    expected.sorting_order = -1;
    expected.renderer_priority = 6;
    expected.light_layer_mask = 0x0033U;
    expected.receive_shadows = true;

    parcel::serialize::BinaryWriter writer;
    REQUIRE(writer.WriteGuid128(expected.sprite).HasValue());
    REQUIRE(parcel::serialize::WriteVec4(writer, expected.color).HasValue());
    REQUIRE(writer.WriteBool(expected.flip_x).HasValue());
    REQUIRE(writer.WriteBool(expected.flip_y).HasValue());
    REQUIRE(writer.WriteBool(expected.alpha_clip).HasValue());
    REQUIRE(writer.WriteF32(expected.alpha_cutoff).HasValue());
    REQUIRE(writer.WriteI32(expected.sorting_layer).HasValue());
    REQUIRE(writer.WriteI32(expected.sorting_order).HasValue());
    REQUIRE(writer.WriteI32(expected.renderer_priority).HasValue());
    REQUIRE(writer.WriteU16(expected.light_layer_mask).HasValue());
    REQUIRE(writer.WriteBool(expected.cast_shadows).HasValue());
    REQUIRE(writer.WriteBool(expected.receive_shadows).HasValue());

    const auto decoded = ComponentCodec<SpriteRendererComponent>::Decode(writer.Release());
    REQUIRE(decoded);
    CHECK(decoded.Value() == expected);
    CHECK(decoded.Value().draw_mode == SpriteDrawMode::Simple);
    CHECK(decoded.Value().tile_mode == SpriteTileMode::Continuous);
    CHECK(decoded.Value().sort_point == SpriteSortPoint::Center);
    CHECK(decoded.Value().mask_interaction == SpriteMaskInteraction::None);
}

TEST_CASE("sprite mask component round-trips and validates") {
    SpriteMaskComponent mask;
    mask.sprite = Guid('d');
    mask.alpha_cutoff = 0.25f;
    mask.front_range = 3;
    mask.back_range = 2;
    mask.enabled = false;

    const auto encoded = ComponentCodec<SpriteMaskComponent>::Encode(mask);
    REQUIRE(encoded);
    const auto decoded = ComponentCodec<SpriteMaskComponent>::Decode(encoded.Value());
    REQUIRE(decoded);
    CHECK(decoded.Value() == mask);

    SpriteMaskComponent invalid = mask;
    invalid.alpha_cutoff = 1.5f;
    CHECK_FALSE(ComponentCodec<SpriteMaskComponent>::Encode(invalid));
    invalid = mask;
    invalid.front_range = -1;
    CHECK_FALSE(ComponentCodec<SpriteMaskComponent>::Encode(invalid));

    std::vector<AssetGuid> references;
    const parcel::scene::ComponentTypeInfo* info =
        parcel::scene::StandardComponentRegistry().Find(parcel::scene::kSpriteMaskComponentType);
    REQUIRE(info != nullptr);
    REQUIRE(info->collect_references != nullptr);
    REQUIRE(info->collect_references(encoded.Value(), references));
    REQUIRE(references.size() == 1);
    CHECK(references[0] == mask.sprite);
}

TEST_CASE("sprite importer resolves a texture dependency and metadata") {
    TempDir directory("sprite_import");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "hero.tga", 2, 2, pixels);
    WriteTga(source / "hero_normal.tga", 2, 2, pixels);
    WriteTga(source / "hero_mask.tga", 2, 2, pixels);
    WriteText(source / "hero.sprite", R"({
        "texture": "hero.tga",
        "rect": [1, 0, 1, 2],
        "pivot": [0.25, 0.75],
        "pixelsPerUnit": 16,
        "border": [1, 2, 3, 4],
        "outline": [[0, 0], [1, 0], [1, 1], [0, 1]],
        "physicsShapes": [
            [[0.1, 0.1], [0.4, 0.1], [0.4, 0.4]],
            [[0.6, 0.6], [0.9, 0.6], [0.9, 0.9]]
        ],
        "secondaryTextures": [
            {"name": "_NormalMap", "texture": "hero_normal.tga"},
            {"name": "_AlphaTex", "texture": "hero_mask.tga"}
        ],
        "name": "hero"
    })");

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(output);
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    CHECK(summary.Value().failed == 0);

    auto spriteMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.sprite.parcelmeta"));
    REQUIRE(spriteMeta);
    REQUIRE(spriteMeta.Value().assets.size() == 1);
    const AssetGuid spriteGuid = spriteMeta.Value().assets[0].guid;
    const std::string spritePath = ToUtf8(output / (spriteGuid.ToHex() + ".prca"));
    const auto spriteObject = DecodeAssetFile(spritePath);
    const auto* sprite = dynamic_cast<const SpriteAsset*>(spriteObject.get());
    REQUIRE(sprite != nullptr);
    CHECK(sprite->name == "hero");
    CHECK(sprite->rect == (Vec4{1.0f, 0.0f, 1.0f, 2.0f}));
    CHECK(sprite->pivot == (Vec2{0.25f, 0.75f}));
    CHECK(sprite->pixels_per_unit == 16.0f);
    CHECK(sprite->border == (Vec4{1.0f, 2.0f, 3.0f, 4.0f}));
    CHECK(sprite->outline.size() == 4);
    CHECK(sprite->physics_shape.size() == 3);
    REQUIRE(sprite->physics_shapes.size() == 2);
    CHECK(sprite->physics_shapes[0].size() == 3);
    CHECK(sprite->physics_shapes[1][0] == (Vec2{0.6f, 0.6f}));
    CHECK(sprite->physics_shape == sprite->physics_shapes.front());
    REQUIRE(sprite->secondary_textures.size() == 2);
    CHECK(sprite->secondary_textures[0].name == "_NormalMap");
    CHECK(sprite->secondary_textures[1].name == "_AlphaTex");

    auto textureMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.tga.parcelmeta"));
    auto normalMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero_normal.tga.parcelmeta"));
    auto maskMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero_mask.tga.parcelmeta"));
    REQUIRE(textureMeta);
    REQUIRE(normalMeta);
    REQUIRE(maskMeta);
    REQUIRE(textureMeta.Value().assets.size() == 1);
    REQUIRE(normalMeta.Value().assets.size() == 1);
    REQUIRE(maskMeta.Value().assets.size() == 1);
    CHECK(sprite->texture == textureMeta.Value().assets[0].guid);
    CHECK(sprite->secondary_textures[0].texture == normalMeta.Value().assets[0].guid);
    CHECK(sprite->secondary_textures[1].texture == maskMeta.Value().assets[0].guid);
    for (const AssetGuid dependency : {sprite->texture, sprite->secondary_textures[0].texture,
                                       sprite->secondary_textures[1].texture}) {
        CHECK(std::find(spriteMeta.Value().dependencies.begin(),
                        spriteMeta.Value().dependencies.end(),
                        dependency) != spriteMeta.Value().dependencies.end());
    }
}

TEST_CASE("spritesheet importer cooks multiple sprites with stable sub-asset ids") {
    TempDir directory("sprite_sheet_import");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "hero.tga", 2, 2, pixels);
    WriteTga(source / "hero_normal.tga", 2, 2, pixels);
    const std::string sheet = R"({
        "texture": "hero.tga",
        "pixelsPerUnit": 8,
        "secondaryTextures": [{"name": "_NormalMap", "texture": "hero_normal.tga"}],
        "sprites": [
            {"id": "frame_a", "name": "A", "rect": [0, 0, 1, 1], "alignment": "top-left",
             "bones": [{"id": "root", "name": "Root", "position": [0.5, 0.5],
                        "rotation": 0, "length": 0.5}],
             "skin": {"columns": 1, "rows": 1, "weights": [
                [{"bone": "root", "weight": 1}], [{"bone": "root", "weight": 1}],
                [{"bone": "root", "weight": 1}], [{"bone": "root", "weight": 1}]
             ]}},
            {"id": "frame_b", "name": "B", "rect": [1, 0, 1, 1], "border": [1, 0, 0, 0],
             "outline": [[0, 0], [1, 0], [1, 1]],
             "physicsShapes": [
                [[0.1, 0.1], [0.4, 0.1], [0.4, 0.4]],
                [[0.6, 0.6], [0.9, 0.6], [0.9, 0.9]]
             ]},
            {"id": "frame_c", "name": "C", "rect": [0, 1, 1, 1], "pivot": [0.25, 0.75]},
            {"id": "frame_d", "name": "D", "rect": [1, 1, 1, 1], "alignment": "custom",
             "pivot": [1, 0]}
        ]
    })";
    WriteText(source / "hero.spritesheet", sheet);

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(output);
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    CHECK(summary.Value().failed == 0);

    auto sheetMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.spritesheet.parcelmeta"));
    REQUIRE(sheetMeta);
    REQUIRE(sheetMeta.Value().assets.size() == 4);
    std::map<std::string, AssetGuid> ids;
    for (const import::MetaAsset& asset : sheetMeta.Value().assets) {
        CHECK(asset.type == "SpriteAsset");
        CHECK(asset.role == "spritesheet");
        CHECK(!asset.local_id.empty());
        ids.emplace(asset.local_id, asset.guid);
    }
    REQUIRE(ids.size() == 4);
    CHECK(ids.contains("frame_a"));
    CHECK(ids.contains("frame_b"));
    CHECK(ids.contains("frame_c"));
    CHECK(ids.contains("frame_d"));

    auto textureMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.tga.parcelmeta"));
    auto normalMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero_normal.tga.parcelmeta"));
    REQUIRE(textureMeta);
    REQUIRE(normalMeta);
    REQUIRE(textureMeta.Value().assets.size() == 1);
    REQUIRE(normalMeta.Value().assets.size() == 1);
    const AssetGuid textureGuid = textureMeta.Value().assets[0].guid;
    const AssetGuid normalGuid = normalMeta.Value().assets[0].guid;
    CHECK(std::find(sheetMeta.Value().dependencies.begin(), sheetMeta.Value().dependencies.end(),
                    textureGuid) != sheetMeta.Value().dependencies.end());
    CHECK(std::find(sheetMeta.Value().dependencies.begin(), sheetMeta.Value().dependencies.end(),
                    normalGuid) != sheetMeta.Value().dependencies.end());

    const auto decode = [&](std::string_view id) {
        const std::string path = ToUtf8(output / (ids.at(std::string(id)).ToHex() + ".prca"));
        const auto object = DecodeAssetFile(path);
        const auto* sprite = dynamic_cast<const SpriteAsset*>(object.get());
        REQUIRE(sprite != nullptr);
        if (sprite == nullptr) {
            return SpriteAsset{};
        }
        return *sprite;
    };

    const SpriteAsset frameA = decode("frame_a");
    CHECK(frameA.name == "A");
    CHECK(frameA.texture == textureGuid);
    CHECK(frameA.source_texture.IsZero());
    CHECK(frameA.atlas_page == 0U);
    CHECK(frameA.rect == (Vec4{0.0f, 0.0f, 1.0f, 1.0f}));
    CHECK(frameA.pivot == (Vec2{0.0f, 1.0f}));
    CHECK(frameA.pixels_per_unit == 8.0f);
    REQUIRE(frameA.secondary_textures.size() == 1);
    CHECK(frameA.secondary_textures[0].name == "_NormalMap");
    CHECK(frameA.secondary_textures[0].texture == normalGuid);
    REQUIRE(frameA.bones.size() == 1);
    CHECK(frameA.bones[0].id == "root");
    CHECK(frameA.bones[0].name == "Root");
    CHECK(frameA.bones[0].position == (Vec2{0.5f, 0.5f}));
    CHECK(frameA.skin.columns == 1U);
    CHECK(frameA.skin.rows == 1U);
    REQUIRE(frameA.skin.vertices.size() == 4);
    CHECK(frameA.skin.vertices[0].count == 1U);
    CHECK(frameA.skin.vertices[0].influences[0].bone == 0U);
    CHECK(frameA.skin.vertices[0].influences[0].weight == 1.0f);

    const SpriteAsset frameB = decode("frame_b");
    CHECK(frameB.name == "B");
    CHECK(frameB.rect == (Vec4{1.0f, 0.0f, 1.0f, 1.0f}));
    CHECK(frameB.pivot == (Vec2{0.5f, 0.5f}));
    CHECK(frameB.border == (Vec4{1.0f, 0.0f, 0.0f, 0.0f}));
    CHECK(frameB.outline.size() == 3);
    CHECK(frameB.physics_shape.size() == 3);
    REQUIRE(frameB.physics_shapes.size() == 2);
    CHECK(frameB.physics_shapes[1].size() == 3);
    CHECK(frameB.physics_shape == frameB.physics_shapes.front());

    const SpriteAsset frameC = decode("frame_c");
    CHECK(frameC.pivot == (Vec2{0.25f, 0.75f}));
    const SpriteAsset frameD = decode("frame_d");
    CHECK(frameD.pivot == (Vec2{1.0f, 0.0f}));

    WriteText(source / "hero.spritesheet", R"({
        "texture": "hero.tga",
        "pixelsPerUnit": 8,
        "sprites": [
            {"id": "frame_a", "name": "A2", "rect": [0, 0, 1, 1], "alignment": "top-left"},
            {"id": "frame_b", "name": "B", "rect": [1, 0, 1, 1], "border": [1, 0, 0, 0]},
            {"id": "frame_c", "name": "C", "rect": [0, 1, 1, 1], "pivot": [0.25, 0.75]},
            {"id": "frame_d", "name": "D", "rect": [1, 1, 1, 1], "alignment": "custom",
             "pivot": [1, 0]}
        ]
    })");
    options.force = true;
    auto reimport = import::RunImport(options, importers.Value());
    REQUIRE(reimport);
    CHECK(reimport.Value().failed == 0);
    auto reimportedMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.spritesheet.parcelmeta"));
    REQUIRE(reimportedMeta);
    REQUIRE(reimportedMeta.Value().assets.size() == 4);
    std::map<std::string, AssetGuid> reimportedIds;
    for (const import::MetaAsset& asset : reimportedMeta.Value().assets) {
        reimportedIds.emplace(asset.local_id, asset.guid);
    }
    CHECK(reimportedIds == ids);
    CHECK(decode("frame_a").name == "A2");
}

TEST_CASE("spritesheet atlas cook generates pages and remaps runtime rects") {
    TempDir directory("sprite_sheet_atlas");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    std::array<std::uint8_t, 32U * 32U * 4U> pixels{};
    for (std::uint32_t y = 0; y < 32; ++y) {
        for (std::uint32_t x = 0; x < 32; ++x) {
            const std::size_t offset = (static_cast<std::size_t>(y) * 32U + x) * 4U;
            pixels[offset + 0U] = static_cast<std::uint8_t>(x * 8U);
            pixels[offset + 1U] = static_cast<std::uint8_t>(y * 8U);
            pixels[offset + 2U] = 0;
            pixels[offset + 3U] = 255;
        }
    }
    WriteTga(source / "atlas.tga", 32, 32, pixels);
    WriteText(source / "atlas.spritesheet", R"({
        "version": 6,
        "texture": "atlas.tga",
        "pixelsPerUnit": 16,
        "atlas": {"mode": "multi", "maxSize": 16, "padding": 0},
        "sprites": [
            {"id": "a", "name": "A", "rect": [0, 0, 16, 16]},
            {"id": "b", "name": "B", "rect": [16, 0, 16, 16]}
        ]
    })");

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(output);
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    REQUIRE(summary.Value().failed == 0);

    auto sheetMeta = import::LoadAssetMetaFile(ToUtf8(source / "atlas.spritesheet.parcelmeta"));
    auto sourceMeta = import::LoadAssetMetaFile(ToUtf8(source / "atlas.tga.parcelmeta"));
    REQUIRE(sheetMeta);
    REQUIRE(sourceMeta);
    REQUIRE(sourceMeta.Value().assets.size() == 1);
    const AssetGuid sourceTextureGuid = sourceMeta.Value().assets[0].guid;

    std::map<std::string, AssetGuid> spriteGuids;
    std::map<std::string, AssetGuid> pageGuids;
    for (const import::MetaAsset& asset : sheetMeta.Value().assets) {
        if (asset.type == "SpriteAsset") {
            spriteGuids.emplace(asset.local_id, asset.guid);
        } else if (asset.type == "TextureAsset" && asset.role == "atlas") {
            pageGuids.emplace(asset.local_id, asset.guid);
        }
    }
    REQUIRE(spriteGuids.size() == 2U);
    REQUIRE(pageGuids.size() == 2U);
    REQUIRE(pageGuids.contains("atlas:page:0"));
    REQUIRE(pageGuids.contains("atlas:page:1"));
    for (const auto& [id, guid] : pageGuids) {
        (void)id;
        CHECK(std::find(sheetMeta.Value().dependencies.begin(),
                        sheetMeta.Value().dependencies.end(),
                        guid) != sheetMeta.Value().dependencies.end());
    }
    CHECK(std::find(sheetMeta.Value().dependencies.begin(), sheetMeta.Value().dependencies.end(),
                    sourceTextureGuid) == sheetMeta.Value().dependencies.end());

    const auto decodeSprite = [&](std::string_view id) {
        const std::string path =
            ToUtf8(output / (spriteGuids.at(std::string(id)).ToHex() + ".prca"));
        const auto object = DecodeAssetFile(path);
        const auto* sprite = dynamic_cast<const SpriteAsset*>(object.get());
        REQUIRE(sprite != nullptr);
        return sprite == nullptr ? SpriteAsset{} : *sprite;
    };
    const auto decodePage = [&](std::string_view id) {
        const std::string path = ToUtf8(output / (pageGuids.at(std::string(id)).ToHex() + ".prca"));
        const auto object = DecodeAssetFile(path);
        auto texture = std::dynamic_pointer_cast<parcel::assets::TextureAsset>(object);
        REQUIRE(texture != nullptr);
        return texture;
    };

    const SpriteAsset a = decodeSprite("a");
    CHECK(a.texture == pageGuids["atlas:page:0"]);
    CHECK(a.rect == (Vec4{0.0f, 0.0f, 16.0f, 16.0f}));
    CHECK(a.source_texture == sourceTextureGuid);
    CHECK(a.source_rect == (Vec4{0.0f, 0.0f, 16.0f, 16.0f}));
    CHECK(a.atlas_page == 0U);
    const SpriteAsset b = decodeSprite("b");
    CHECK(b.texture == pageGuids["atlas:page:1"]);
    CHECK(b.rect == (Vec4{0.0f, 0.0f, 16.0f, 16.0f}));
    CHECK(b.source_rect == (Vec4{16.0f, 0.0f, 16.0f, 16.0f}));
    CHECK(b.atlas_page == 1U);

    const auto page0 = decodePage("atlas:page:0");
    const auto page1 = decodePage("atlas:page:1");
    REQUIRE(page0 != nullptr);
    REQUIRE(page1 != nullptr);
    REQUIRE(page0->mips.size() >= 1U);
    REQUIRE(page1->mips.size() >= 1U);
    CHECK(page0->mips.front().width == 16U);
    CHECK(page0->mips.front().height == 16U);
    CHECK(page1->mips.front().width == 16U);
    CHECK(page1->mips.front().height == 16U);
    const auto pixel = [](const parcel::assets::TextureMip& mip, std::uint32_t x, std::uint32_t y,
                          std::uint32_t channel) {
        return std::to_integer<std::uint8_t>(mip.data[static_cast<std::size_t>(y) * mip.row_pitch +
                                                      static_cast<std::size_t>(x) * 4U + channel]);
    };
    CHECK(pixel(page0->mips.front(), 0, 0, 0) == 0U);
    CHECK(pixel(page0->mips.front(), 8, 0, 0) == 64U);
    CHECK(static_cast<int>(pixel(page0->mips.front(), 0, 8, 1)) == 184);
    CHECK(pixel(page1->mips.front(), 0, 0, 0) == 128U);
    CHECK(static_cast<int>(pixel(page1->mips.front(), 0, 0, 1)) == 248);

    pack::PackConfig config;
    config.project_root = ToUtf8(project);
    config.cooked_root = ToUtf8(output);
    config.output_root = ToUtf8(directory.Path() / "package");
    config.package_name = "sprite_atlas";
    config.package_version = "1.0.0";
    config.jobs = 1;
    pack::CollectorConfig collector;
    collector.name = "all";
    collector.type = pack::CollectorType::Main;
    collector.address_rule = pack::AddressRule::AssetPath;
    config.collectors.push_back(std::move(collector));
    auto packed = pack::RunPack(config);
    REQUIRE(packed);
    auto manifest =
        serialize::LoadManifestFile(packed.Value().output_directory + "/manifest.bytes", true);
    REQUIRE(manifest);
    const auto* pageAsset = manifest.Value().FindAssetByGuid(pageGuids["atlas:page:0"]);
    REQUIRE(pageAsset != nullptr);
    CHECK_FALSE(pageAsset->address.empty());
    const auto* spriteAsset = manifest.Value().FindAssetByGuid(spriteGuids["a"]);
    REQUIRE(spriteAsset != nullptr);
    CHECK(std::string(spriteAsset->address) == "assets/atlas.spritesheet#a");
}

TEST_CASE("spritesheet atlas page leaves transparent padding") {
    TempDir directory("sprite_sheet_atlas_padding");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "atlas.tga", 2, 2, pixels);
    WriteText(source / "atlas.spritesheet", R"({
        "version": 6,
        "texture": "atlas.tga",
        "atlas": {"mode": "multi", "maxSize": 16, "padding": 1},
        "sprites": [{"id": "a", "name": "A", "rect": [0, 0, 2, 2]}]
    })");

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(output);
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    REQUIRE(summary.Value().failed == 0);

    auto sheetMeta = import::LoadAssetMetaFile(ToUtf8(source / "atlas.spritesheet.parcelmeta"));
    REQUIRE(sheetMeta);
    AssetGuid spriteGuid;
    AssetGuid pageGuid;
    for (const import::MetaAsset& asset : sheetMeta.Value().assets) {
        if (asset.type == "SpriteAsset") {
            spriteGuid = asset.guid;
        } else if (asset.type == "TextureAsset" && asset.role == "atlas") {
            pageGuid = asset.guid;
        }
    }
    REQUIRE_FALSE(spriteGuid.IsZero());
    REQUIRE_FALSE(pageGuid.IsZero());

    const auto spriteObject = DecodeAssetFile(output / (spriteGuid.ToHex() + ".prca"));
    const auto* sprite = dynamic_cast<const SpriteAsset*>(spriteObject.get());
    REQUIRE(sprite != nullptr);
    CHECK(sprite->texture == pageGuid);
    CHECK(sprite->rect == (Vec4{1.0f, 1.0f, 2.0f, 2.0f}));

    const auto pageObject = DecodeAssetFile(output / (pageGuid.ToHex() + ".prca"));
    const auto* page = dynamic_cast<const parcel::assets::TextureAsset*>(pageObject.get());
    REQUIRE(page != nullptr);
    REQUIRE(page->mips.size() >= 1U);
    const auto& mip = page->mips.front();
    CHECK(mip.width == 16U);
    CHECK(mip.height == 4U);
    const auto alphaAt = [&](std::uint32_t x, std::uint32_t y) {
        return std::to_integer<std::uint8_t>(mip.data[static_cast<std::size_t>(y) * mip.row_pitch +
                                                      static_cast<std::size_t>(x) * 4U + 3U]);
    };
    CHECK(alphaAt(0, 0) == 0U);
    CHECK(alphaAt(1, 1) == 255U);
    CHECK(alphaAt(2, 2) == 255U);
    CHECK(alphaAt(3, 3) == 0U);
}

TEST_CASE("spritesheet atlas single mode rejects overflow") {
    TempDir directory("sprite_sheet_atlas_single");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    std::filesystem::create_directories(source);

    std::array<std::uint8_t, 32U * 32U * 4U> pixels{};
    for (std::size_t index = 0; index < pixels.size(); index += 4U) {
        pixels[index + 3U] = 255;
    }
    WriteTga(source / "atlas.tga", 32, 32, pixels);
    WriteText(source / "atlas.spritesheet", R"({
        "version": 6,
        "texture": "atlas.tga",
        "atlas": {"mode": "single", "maxSize": 16, "padding": 0},
        "sprites": [
            {"id": "a", "rect": [0, 0, 16, 16]},
            {"id": "b", "rect": [16, 0, 16, 16]}
        ]
    })");

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(directory.Path() / "cooked");
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    CHECK(summary.Value().failed == 1);
    const auto failed = std::find_if(
        summary.Value().entries.begin(), summary.Value().entries.end(),
        [](const import::ImportReportEntry& entry) { return entry.status == "failed"; });
    REQUIRE(failed != summary.Value().entries.end());
    CHECK(failed->error.find("multiple pages") != std::string::npos);
}

TEST_CASE("spritesheet sub-assets use source based addresses") {
    TempDir directory("sprite_sheet_addresses");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "hero.tga", 2, 2, pixels);
    WriteText(source / "hero.spritesheet", R"({
        "texture": "hero.tga",
        "sprites": [
            {"id": "frame_a", "name": "A", "rect": [0, 0, 1, 1]},
            {"id": "frame_b", "name": "B", "rect": [1, 0, 1, 1]},
            {"id": "frame_c", "name": "C", "rect": [0, 1, 1, 1]},
            {"id": "frame_d", "name": "D", "rect": [1, 1, 1, 1]}
        ]
    })");

    import::ImportOptions import_options;
    import_options.project_root = ToUtf8(project);
    import_options.source_root = ToUtf8(source);
    import_options.output_root = ToUtf8(output);
    import_options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto imported = import::RunImport(import_options, importers.Value());
    REQUIRE(imported);
    REQUIRE(imported.Value().failed == 0);

    pack::PackConfig config;
    config.project_root = ToUtf8(project);
    config.cooked_root = ToUtf8(output);
    config.output_root = ToUtf8(directory.Path() / "package");
    config.package_name = "sprite_sheet";
    config.package_version = "1.0.0";
    config.jobs = 1;
    pack::CollectorConfig collector;
    collector.name = "all";
    collector.type = pack::CollectorType::Main;
    collector.address_rule = pack::AddressRule::AssetPath;
    config.collectors.push_back(std::move(collector));
    auto packed = pack::RunPack(config);
    REQUIRE(packed);

    auto manifest =
        serialize::LoadManifestFile(packed.Value().output_directory + "/manifest.bytes", true);
    REQUIRE(manifest);
    std::size_t sprite_count = 0;
    std::size_t addressed = 0;
    for (const serialize::ManifestAssetView& asset : manifest.Value().Assets()) {
        if (asset.type_name != "SpriteAsset") {
            continue;
        }
        ++sprite_count;
        const std::string address(asset.address);
        if (address.rfind("assets/hero.spritesheet#", 0) == 0) {
            ++addressed;
        }
    }
    CHECK(sprite_count == 4);
    CHECK(addressed == 4);
    CHECK(manifest.Value().FindAssetByAddress("assets/hero.spritesheet") == nullptr);
    CHECK(manifest.Value().FindAssetByAddress("assets/hero.spritesheet#frame_b") != nullptr);
}

TEST_CASE("spritesheet importer rejects invalid atlas mode") {
    CheckSpriteSheetFailure(R"({
        "version": 6,
        "texture": "hero.tga",
        "atlas": {"mode": "invalid"},
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1]}]
    })",
                            "mode must be");
}

TEST_CASE("spritesheet importer rejects duplicate identifiers and names") {
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [
            {"id": "frame", "name": "A", "rect": [0, 0, 1, 1]},
            {"id": "frame", "name": "B", "rect": [1, 0, 1, 1]}
        ]
    })",
                            "duplicates");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [
            {"id": "frame_a", "name": "A", "rect": [0, 0, 1, 1]},
            {"id": "frame_b", "name": "A", "rect": [1, 0, 1, 1]}
        ]
    })",
                            "duplicates");
}

TEST_CASE("spritesheet importer validates secondary texture entries") {
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "secondaryTextures": [{"name": "_MainTex", "texture": "hero.tga"}],
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1]}]
    })",
                            "reserved");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "secondaryTextures": [
            {"name": "_NormalMap", "texture": "hero.tga"},
            {"name": "_NormalMap", "texture": "hero.tga"}
        ],
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1]}]
    })",
                            "duplicates");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "secondaryTextures": [{"name": "_NormalMap", "texture": "missing.tga"}],
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1]}]
    })",
                            "does not exist");
}

TEST_CASE("spritesheet importer validates skin weights") {
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "bones": [{"id": "root", "position": [0.5, 0.5]}],
                     "skin": {"columns": 1, "rows": 1, "weights": [
                        [{"bone": "missing", "weight": 1}], [{"bone": "missing", "weight": 1}],
                        [{"bone": "missing", "weight": 1}], [{"bone": "missing", "weight": 1}]
                     ]}}]
    })",
                            "unknown bone");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "bones": [{"id": "root", "position": [0.5, 0.5]}],
                     "skin": {"columns": 1, "rows": 1, "weights": [
                        [{"bone": "root", "weight": 0.5}], [{"bone": "root", "weight": 1}],
                        [{"bone": "root", "weight": 1}], [{"bone": "root", "weight": 1}]
                     ]}}]
    })",
                            "sum to 1");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "skin": {"columns": 1, "rows": 1, "weights": [
                        [{"bone": "root", "weight": 1}], [{"bone": "root", "weight": 1}],
                        [{"bone": "root", "weight": 1}], [{"bone": "root", "weight": 1}]
                     ]}}]
    })",
                            "requires at least one bone");
}

TEST_CASE("spritesheet importer rejects invalid rect border and pivot") {
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [2, 0, 1, 1]}]
    })",
                            "outside the texture bounds");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "border": [1, 0, 1, 0]}]
    })",
                            "border");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "pivot": [1.5, 0.5]}]
    })",
                            "pivot");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "alignment": "center", "pivot": [1.5, 0.5]}]
    })",
                            "pivot");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 0, 1]}]
    })",
                            "width and height");
    CheckSpriteSheetFailure(R"({
        "texture": "hero.tga",
        "sprites": [{"id": "frame", "name": "A", "rect": [0, 0, 1, 1],
                     "physicsShape": [[0, 0], [2, 0], [0, 1]]}]
    })",
                            "normalized");
}

TEST_CASE("sprite importer rejects a texture outside the import set") {
    TempDir directory("sprite_missing_texture");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    std::filesystem::create_directories(source);
    WriteText(source / "hero.sprite", R"({"texture": "missing.tga"})");

    import::ImportOptions options;
    options.project_root = ToUtf8(project);
    options.source_root = ToUtf8(source);
    options.output_root = ToUtf8(directory.Path() / "cooked");
    options.db_path = ToUtf8(directory.Path() / "import.db");
    auto importers = import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    auto summary = import::RunImport(options, importers.Value());
    REQUIRE(summary);
    CHECK(summary.Value().failed == 1);
    REQUIRE(summary.Value().entries.size() == 1);
    CHECK(summary.Value().entries[0].status == "failed");
}
