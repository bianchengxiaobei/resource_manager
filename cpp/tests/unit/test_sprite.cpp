#include <catch_amalgamated.hpp>

#include "parcel/assets/asset_codec.hpp"
#include "parcel/assets/serializers.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/import/importers.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/import/pipeline.hpp"
#include "parcel/scene/component_codec.hpp"
#include "parcel/serialize/asset_file.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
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
using parcel::scene::SpriteRendererComponent;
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

    const assets::ITypeSerializer* serializer = registry.Find(assets::kSpriteAssetType);
    REQUIRE(serializer != nullptr);
    CHECK(serializer->TypeName() == "SpriteAsset");
    std::vector<AssetGuid> references;
    REQUIRE(serializer->CollectReferences(sprite, references));
    REQUIRE(references.size() == 1);
    CHECK(references[0] == sprite.texture);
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

    const auto encoded = ComponentCodec<SpriteRendererComponent>::Encode(renderer);
    REQUIRE(encoded);
    const auto decoded = ComponentCodec<SpriteRendererComponent>::Decode(encoded.Value());
    REQUIRE(decoded);
    CHECK(decoded.Value() == renderer);
}

TEST_CASE("sprite importer resolves a texture dependency and metadata") {
    TempDir directory("sprite_import");
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path source = project / "assets";
    const std::filesystem::path output = directory.Path() / "cooked";
    std::filesystem::create_directories(source);

    const std::array<std::uint8_t, 16> pixels = {
        255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
    WriteTga(source / "hero.tga", 2, 2, pixels);
    WriteText(source / "hero.sprite", R"({
        "texture": "hero.tga",
        "rect": [1, 0, 1, 2],
        "pivot": [0.25, 0.75],
        "pixelsPerUnit": 16,
        "border": [1, 2, 3, 4],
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

    auto textureMeta = import::LoadAssetMetaFile(ToUtf8(source / "hero.tga.parcelmeta"));
    REQUIRE(textureMeta);
    REQUIRE(textureMeta.Value().assets.size() == 1);
    CHECK(sprite->texture == textureMeta.Value().assets[0].guid);
    CHECK(std::find(spriteMeta.Value().dependencies.begin(), spriteMeta.Value().dependencies.end(),
                    sprite->texture) != spriteMeta.Value().dependencies.end());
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
