#include <catch_amalgamated.hpp>

#include "parcel/assets/material_asset.hpp"
#include "parcel/import/importers.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/import/texture_dedup.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using parcel::assets::AlphaMode;
using parcel::assets::AssetObject;
using parcel::assets::MaterialAsset;
using parcel::assets::MaterialFeature;
using parcel::assets::TextureFilter;
using parcel::assets::TextureWrap;
using parcel::core::AssetGuid;
using parcel::import::ImportRequest;
using parcel::import::ImportResult;
using parcel::import::TextureCanonicalAsset;
using parcel::import::TextureCanonicalIndex;
using parcel::test::TempDir;
using parcel::test::ToUtf8;

namespace {

std::string Utf8(const std::filesystem::path& path) { return ToUtf8(path); }

void WriteText(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE(file);
}

AssetGuid Guid(char value) {
    AssetGuid guid;
    guid.bytes.fill(static_cast<std::uint8_t>(value));
    return guid;
}

void AddTexture(TextureCanonicalIndex& index, std::string path, AssetGuid guid) {
    const std::string key = path;
    index.by_path.emplace(key, TextureCanonicalAsset{std::move(path), guid});
}

ImportRequest Request(const std::filesystem::path& project, std::string_view file,
                      const parcel::assets::JsonValue& settings,
                      const TextureCanonicalIndex& textures) {
    ImportRequest request;
    request.project_root = Utf8(project);
    request.source_path = Utf8(project / "assets" / std::string(file));
    request.project_relative_path = "assets/" + std::string(file);
    request.source_guid = parcel::import::MakeSourceGuid(request.project_relative_path);
    request.settings = &settings;
    request.texture_index = &textures;
    return request;
}

const MaterialAsset* FindMaterial(const ImportResult& result) {
    for (const parcel::import::CookedAsset& asset : result.assets) {
        if (asset.role == "material") {
            return static_cast<const MaterialAsset*>(asset.object.get());
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("material importer round-trips fields textures and samplers") {
    TempDir temp("material");
    const std::filesystem::path project = temp.Path();
    WriteText(project / "assets/Textures/hero.png", "texture");
    WriteText(project / "assets/Textures/hero_n.png", "normal");
    WriteText(project / "assets/Materials/hero.hbnmaterial", R"({
        "schema": 1,
        "name": "Hero",
        "type": "unlit",
        "alphaMode": "mask",
        "doubleSided": true,
        "renderQueue": 2450,
        "baseColor": [0.1, 0.2, 0.3, 0.4],
        "metallic": 0.25,
        "roughness": 0.75,
        "emissive": [0.5, 0.6, 0.7],
        "emissiveStrength": 2.0,
        "normalScale": 0.8,
        "occlusionStrength": 0.9,
        "alphaCutoff": 0.35,
        "diffusionProfile": "skin",
        "maskMapPacked": false,
        "clearCoat": 0.2,
        "clearCoatRoughness": 0.1,
        "transmission": 0.3,
        "ior": 1.4,
        "anisotropy": 0.4,
        "anisotropyRotation": 0.5,
        "subsurfaceMask": 0.6,
        "textures": {
            "baseColor": {
                "path": "../Textures/hero.png",
                "uvSet": 1,
                "wrapS": "repeat",
                "wrapT": "mirror",
                "minFilter": "nearest",
                "magFilter": "nearest",
                "mipFilter": "nearest"
            },
            "normal": {"path": "../Textures/hero_n.png"}
        }
    })");

    TextureCanonicalIndex textures;
    AddTexture(textures, "assets/Textures/hero.png", Guid('a'));
    AddTexture(textures, "assets/Textures/hero_n.png", Guid('b'));
    parcel::assets::JsonValue settings;
    auto importers = parcel::import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    const auto* importer = importers.Value().FindForExtension(".hbnmaterial");
    REQUIRE(importer != nullptr);

    auto imported =
        importer->Import(Request(project, "Materials/hero.hbnmaterial", settings, textures));
    if (!imported) {
        FAIL(imported.GetError().ToString());
    }
    const MaterialAsset* material = FindMaterial(imported.Value());
    REQUIRE(material != nullptr);
    CHECK(material->name == "Hero");
    CHECK(material->type == parcel::assets::MaterialType::Unlit);
    CHECK(material->alpha_mode == AlphaMode::Mask);
    CHECK(material->double_sided);
    CHECK(material->render_queue == 2450);
    CHECK(material->base_color_factor.x == Catch::Approx(0.1f));
    CHECK(material->base_color_factor.w == Catch::Approx(0.4f));
    CHECK(material->metallic == Catch::Approx(0.25f));
    CHECK(material->roughness == Catch::Approx(0.75f));
    CHECK(material->emissive_factor.z == Catch::Approx(0.7f));
    CHECK(material->emissive_strength == Catch::Approx(2.0f));
    CHECK(material->normal_scale == Catch::Approx(0.8f));
    CHECK(material->occlusion_strength == Catch::Approx(0.9f));
    CHECK(material->alpha_cutoff == Catch::Approx(0.35f));
    CHECK(material->diffusion_profile == "skin");
    CHECK_FALSE(material->mask_map_packed);
    CHECK((material->features & parcel::assets::MaterialFeatureClearCoat) != 0);
    CHECK((material->features & parcel::assets::MaterialFeatureTransmission) != 0);
    CHECK((material->features & parcel::assets::MaterialFeatureIor) != 0);
    CHECK((material->features & parcel::assets::MaterialFeatureAnisotropy) != 0);
    CHECK((material->features & parcel::assets::MaterialFeatureSubsurface) != 0);
    CHECK(material->base_color_texture.texture == Guid('a'));
    CHECK(material->base_color_texture.uv_set == 1);
    CHECK(material->base_color_texture.sampler.wrap_s == TextureWrap::Repeat);
    CHECK(material->base_color_texture.sampler.wrap_t == TextureWrap::Mirror);
    CHECK(material->base_color_texture.sampler.min_filter == TextureFilter::Nearest);
    CHECK(material->base_color_texture.sampler.mag_filter == TextureFilter::Nearest);
    CHECK(material->base_color_texture.sampler.mip_filter ==
          parcel::assets::TextureMipFilter::Nearest);
    CHECK(material->normal_texture.texture == Guid('b'));
    CHECK(std::find(imported.Value().dependencies.begin(), imported.Value().dependencies.end(),
                    Guid('a')) != imported.Value().dependencies.end());
}

TEST_CASE("material importer merges parent and child overrides") {
    TempDir temp("material_parent");
    const std::filesystem::path project = temp.Path();
    WriteText(project / "assets/Textures/base.png", "texture");
    WriteText(project / "assets/Materials/Base.hbnmaterial", R"({
        "name": "Base",
        "baseColor": [0.2, 0.3, 0.4, 1.0],
        "roughness": 0.25,
        "textures": {"baseColor": {"path": "../Textures/base.png"}}
    })");
    WriteText(project / "assets/Materials/Child.hbnmaterial", R"({
        "parent": "Base.hbnmaterial",
        "name": "Child",
        "metallic": 0.9,
        "doubleSided": true
    })");

    TextureCanonicalIndex textures;
    AddTexture(textures, "assets/Textures/base.png", Guid('c'));
    parcel::assets::JsonValue settings;
    auto importers = parcel::import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    const auto* importer = importers.Value().FindForExtension(".hbnmaterial");
    REQUIRE(importer != nullptr);

    auto imported =
        importer->Import(Request(project, "Materials/Child.hbnmaterial", settings, textures));
    if (!imported) {
        FAIL(imported.GetError().ToString());
    }
    const MaterialAsset* material = FindMaterial(imported.Value());
    REQUIRE(material != nullptr);
    CHECK(material->name == "Child");
    CHECK(material->metallic == Catch::Approx(0.9f));
    CHECK(material->roughness == Catch::Approx(0.25f));
    CHECK(material->base_color_factor.y == Catch::Approx(0.3f));
    CHECK(material->base_color_texture.texture == Guid('c'));
    CHECK(material->double_sided);
    const AssetGuid parentGuid = parcel::import::MakeSubAssetGuid(
        parcel::import::MakeSourceGuid("assets/Materials/Base.hbnmaterial"), "material",
        "material");
    CHECK(std::find(imported.Value().dependencies.begin(), imported.Value().dependencies.end(),
                    parentGuid) != imported.Value().dependencies.end());
    REQUIRE_FALSE(imported.Value().assets.empty());
    CHECK(std::find(imported.Value().assets.front().dependencies.begin(),
                    imported.Value().assets.front().dependencies.end(),
                    parentGuid) != imported.Value().assets.front().dependencies.end());
}

TEST_CASE("material importer selects variants and reports parent cycles") {
    TempDir temp("material_variant");
    const std::filesystem::path project = temp.Path();
    WriteText(project / "assets/Materials/Look.hbnmaterial", R"({
        "baseColor": [0.1, 0.1, 0.1, 1.0],
        "metallic": 0.5,
        "variants": {
            "red": {
                "baseColor": [1.0, 0.0, 0.0, 1.0],
                "metallic": 0.1
            }
        }
    })");
    TextureCanonicalIndex textures;
    auto importers = parcel::import::CreateStandardImporterRegistry();
    REQUIRE(importers);
    const auto* importer = importers.Value().FindForExtension(".hbnmaterial");
    REQUIRE(importer != nullptr);

    auto settings = parcel::assets::ParseJson(R"({"materialVariant": "red"})");
    REQUIRE(settings);
    auto imported = importer->Import(
        Request(project, "Materials/Look.hbnmaterial", settings.Value(), textures));
    if (!imported) {
        FAIL(imported.GetError().ToString());
    }
    const MaterialAsset* material = FindMaterial(imported.Value());
    REQUIRE(material != nullptr);
    CHECK(material->base_color_factor.x == Catch::Approx(1.0f));
    CHECK(material->metallic == Catch::Approx(0.1f));

    WriteText(project / "assets/Materials/A.hbnmaterial", R"({"parent": "B.hbnmaterial"})");
    WriteText(project / "assets/Materials/B.hbnmaterial", R"({"parent": "A.hbnmaterial"})");
    auto cycle =
        importer->Import(Request(project, "Materials/A.hbnmaterial", settings.Value(), textures));
    CHECK_FALSE(cycle);
}
