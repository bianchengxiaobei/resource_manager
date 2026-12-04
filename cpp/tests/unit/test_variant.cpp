#include <catch_amalgamated.hpp>

#include "parcel/assets/asset_codec.hpp"
#include "parcel/assets/serializers.hpp"
#include "parcel/assets/texture_asset.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/pack/pack.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace parcel;
using parcel::core::AssetGuid;
using parcel::core::Hash256;
using parcel::test::TempDir;
using parcel::test::ToUtf8;

namespace {

AssetGuid GuidFrom(std::string_view name) {
    const Hash256 hash = core::Sha256("parcel.variant.test:" + std::string(name));
    std::array<std::byte, 16> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::byte>(hash.bytes[i]);
    }
    return core::Guid128::FromBytes(std::span<const std::byte, 16>(bytes));
}

void WriteFile(const std::filesystem::path& path, std::span<const std::byte> data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file);
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    REQUIRE(file);
}

void WriteText(const std::filesystem::path& path, std::string_view text) {
    WriteFile(path, std::as_bytes(std::span<const char>(text.data(), text.size())));
}

AssetGuid WriteTexture(const std::filesystem::path& root, std::string_view name,
                       const assets::TypeRegistry& registry) {
    assets::TextureAsset texture;
    texture.format = assets::TextureFormat::RGBA8;
    texture.sRGB = true;
    texture.mip_count = 1;
    assets::TextureMip mip;
    mip.width = 2;
    mip.height = 2;
    mip.row_pitch = 8;
    mip.data.assign(16, std::byte{0x42});
    texture.mips.push_back(std::move(mip));
    auto bytes = assets::EncodeAssetBytes(texture, registry);
    REQUIRE(bytes);
    const AssetGuid guid = GuidFrom(name);
    WriteFile(root / "textures" / (guid.ToHex() + ".prca"), bytes.Value());
    return guid;
}

} // namespace

TEST_CASE("asset meta v2 round-trips variants and logical GUIDs") {
    const AssetGuid source = GuidFrom("source");
    const AssetGuid default_guid = GuidFrom("default");
    const AssetGuid low_guid = GuidFrom("low");

    import::AssetMeta meta;
    meta.version = import::kAssetMetaVersionV2;
    meta.source_guid = source;
    meta.importer = "texture";
    meta.importer_version = 3;
    meta.settings.type = assets::JsonType::Object;
    meta.settings_hash = core::Sha256("settings");
    import::MetaAsset default_asset;
    default_asset.guid = default_guid;
    default_asset.type = "TextureAsset";
    default_asset.role = "texture";
    default_asset.local_id = "texture";
    meta.assets.push_back(default_asset);

    import::MetaVariant low;
    low.name = "low";
    low.settings.type = assets::JsonType::Object;
    low.settings_hash = core::Sha256("low-settings");
    import::MetaAsset low_asset;
    low_asset.guid = low_guid;
    low_asset.logical_guid = default_guid;
    low_asset.type = "TextureAsset";
    low_asset.role = "texture";
    low_asset.local_id = "texture:variant=low";
    low.assets.push_back(low_asset);
    meta.variants.push_back(low);

    const std::string text = import::SerializeAssetMeta(meta);
    CHECK(text.find("\"version\": 2") != std::string::npos);
    CHECK(text.find("\"defaultVariant\": \"default\"") != std::string::npos);
    CHECK(text.find("\"logicalGuid\": \"" + default_guid.ToHex() + "\"") != std::string::npos);

    auto parsed = import::ParseAssetMeta(text);
    REQUIRE(parsed);
    CHECK(parsed.Value().version == import::kAssetMetaVersionV2);
    REQUIRE(parsed.Value().variants.size() == 1U);
    CHECK(parsed.Value().variants[0].name == "low");
    REQUIRE(parsed.Value().variants[0].assets.size() == 1U);
    CHECK(parsed.Value().variants[0].assets[0].logical_guid == default_guid);
}

TEST_CASE("pack reports logical guid and variant with unique addresses") {
    TempDir directory{"variant_pack"};
    const std::filesystem::path project = directory.Path() / "project";
    const std::filesystem::path cooked = project / "cooked";
    assets::TypeRegistry registry;
    REQUIRE(assets::RegisterStandardAssetSerializers(registry));

    const AssetGuid default_guid = WriteTexture(cooked, "default", registry);
    const AssetGuid low_guid = WriteTexture(cooked, "low", registry);
    const AssetGuid source_guid = GuidFrom("hero-source");
    const std::string zero_hash = "sha256:" + std::string(64, '0');
    const std::string meta_text =
        "{\n"
        "  \"version\": 2,\n"
        "  \"sourceGuid\": \"" +
        source_guid.ToHex() +
        "\",\n"
        "  \"importer\": \"texture\",\n"
        "  \"importerVersion\": 3,\n"
        "  \"sourceHash\": \"" +
        zero_hash +
        "\",\n"
        "  \"settingsHash\": \"" +
        zero_hash +
        "\",\n"
        "  \"defaultVariant\": \"default\",\n"
        "  \"settings\": {},\n"
        "  \"assets\": [\n"
        "    {\"guid\": \"" +
        default_guid.ToHex() +
        "\", \"type\": \"TextureAsset\", \"role\": \"texture\", \"localId\": \"texture\"}\n"
        "  ],\n"
        "  \"dependencies\": [],\n"
        "  \"variants\": [\n"
        "    {\n"
        "      \"name\": \"low\",\n"
        "      \"settings\": {},\n"
        "      \"settingsHash\": \"" +
        zero_hash +
        "\",\n"
        "      \"assets\": [\n"
        "        {\"guid\": \"" +
        low_guid.ToHex() + "\", \"logicalGuid\": \"" + default_guid.ToHex() +
        "\", \"type\": \"TextureAsset\", \"role\": \"texture\", "
        "\"localId\": \"texture:variant=low\"}\n"
        "      ],\n"
        "      \"dependencies\": []\n"
        "    }\n"
        "  ]\n"
        "}\n";
    WriteText(project / "assets" / "Hero.png.parcelmeta", meta_text);

    pack::PackConfig config;
    config.project_root = ToUtf8(project);
    config.source_root = "assets";
    config.cooked_root = ToUtf8(cooked);
    config.output_root = ToUtf8(directory.Path() / "build");
    config.package_name = "variant";
    config.package_version = "1.0.0";
    config.target = "windows";
    config.jobs = 1;
    pack::CollectorConfig collector;
    collector.name = "textures";
    collector.type = pack::CollectorType::Main;
    collector.path = "textures";
    collector.address_rule = pack::AddressRule::AssetPath;
    config.collectors.push_back(collector);

    auto packed = pack::RunPack(config);
    REQUIRE(packed);
    const auto& report = packed.Value().report;
    REQUIRE(report.assets.size() == 2U);

    const auto find_asset = [&](const AssetGuid& guid) -> const pack::PackAssetReport& {
        const auto found =
            std::find_if(report.assets.begin(), report.assets.end(),
                         [&](const pack::PackAssetReport& asset) { return asset.guid == guid; });
        REQUIRE(found != report.assets.end());
        return *found;
    };
    const pack::PackAssetReport& default_report = find_asset(default_guid);
    CHECK(default_report.logical_guid == default_guid);
    CHECK(default_report.variant == "default");
    CHECK(default_report.address == "assets/Hero.png");

    const pack::PackAssetReport& low_report = find_asset(low_guid);
    CHECK(low_report.logical_guid == default_guid);
    CHECK(low_report.variant == "low");
    CHECK(low_report.address == "assets/Hero.png#v=low");

    std::set<std::string> addresses;
    for (const pack::PackAssetReport& asset : report.assets) {
        CHECK(addresses.insert(asset.address).second);
    }
}
