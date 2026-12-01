#include "parcel/assets/json.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/core/error.hpp"
#include "parcel/core/path.hpp"
#include "parcel/core/platform_file.hpp"
#include "parcel/import/importer.hpp"
#include "parcel/import/texture_dedup.hpp"
#include "texture_decode.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace parcel::import {
namespace {

using core::ErrorCode;
using core::MakeError;

std::string DirectoryOf(std::string_view path) {
    const std::string normalized = core::path::Normalize(path);
    const auto slash = normalized.find_last_of('/');
    if (slash == std::string::npos) {
        return {};
    }
    if (slash == 0) {
        return "/";
    }
    if (slash == 2 && normalized[1] == ':') {
        return normalized.substr(0, 2);
    }
    return normalized.substr(0, slash);
}

std::filesystem::path Utf8Path(std::string_view path) {
    return std::filesystem::path(std::u8string(path.begin(), path.end()));
}

core::Result<std::string> ReadText(std::string_view path) {
    core::PlatformFile platform;
    auto file = platform.OpenRead(path);
    if (!file) {
        return std::move(file).TakeError();
    }
    auto bytes = core::ReadAll(*file.Value());
    if (!bytes) {
        return std::move(bytes).TakeError();
    }
    return std::string(reinterpret_cast<const char*>(bytes.Value().data()), bytes.Value().size());
}

core::Result<std::vector<std::byte>> ReadBytes(std::string_view path) {
    core::PlatformFile platform;
    auto file = platform.OpenRead(path);
    if (!file) {
        return std::move(file).TakeError();
    }
    return core::ReadAll(*file.Value());
}

core::Result<float> ReadNumber(const assets::JsonValue* value, std::string_view context,
                               float fallback) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value) ||
        std::abs(value->number_value) > std::numeric_limits<float>::max()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be a finite number");
    }
    return static_cast<float>(value->number_value);
}

core::Result<Vec2> ReadVec2(const assets::JsonValue* value, std::string_view context,
                            Vec2 fallback) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsArray() || value->array_value.size() != 2) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be an array of two numbers");
    }
    Vec2 result;
    float* components[2] = {&result.x, &result.y};
    for (std::size_t index = 0; index < 2; ++index) {
        const assets::JsonValue& component = value->array_value[index];
        if (!component.IsNumber() || !std::isfinite(component.number_value) ||
            std::abs(component.number_value) > std::numeric_limits<float>::max()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + " must contain finite numbers");
        }
        *components[index] = static_cast<float>(component.number_value);
    }
    return result;
}

core::Result<Vec4> ReadVec4(const assets::JsonValue* value, std::string_view context,
                            Vec4 fallback) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsArray() || value->array_value.size() != 4) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be an array of four numbers");
    }
    Vec4 result;
    float* components[4] = {&result.x, &result.y, &result.z, &result.w};
    for (std::size_t index = 0; index < 4; ++index) {
        const assets::JsonValue& component = value->array_value[index];
        if (!component.IsNumber() || !std::isfinite(component.number_value) ||
            std::abs(component.number_value) > std::numeric_limits<float>::max()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + " must contain finite numbers");
        }
        *components[index] = static_cast<float>(component.number_value);
    }
    return result;
}

core::Result<std::vector<Vec2>> ReadShapePoints(const assets::JsonValue* value,
                                                std::string_view context) {
    std::vector<Vec2> points;
    if (value == nullptr) {
        return points;
    }
    if (!value->IsArray()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be an array of [x, y] points");
    }
    constexpr std::size_t kMaxShapePoints = 4096;
    if (value->array_value.size() > kMaxShapePoints) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " has too many points");
    }
    points.reserve(value->array_value.size());
    for (std::size_t index = 0; index < value->array_value.size(); ++index) {
        const std::string pointContext = std::string(context) + "[" + std::to_string(index) + "]";
        auto point = ReadVec2(&value->array_value[index], pointContext, Vec2{});
        if (!point) {
            return std::move(point).TakeError();
        }
        const Vec2 resolved = point.Value();
        if (resolved.x < 0.0f || resolved.x > 1.0f || resolved.y < 0.0f || resolved.y > 1.0f) {
            return MakeError(ErrorCode::InvalidArgument,
                             pointContext + " must be normalized to [0, 1]");
        }
        points.push_back(resolved);
    }
    return points;
}

enum class SpriteAlignment : std::uint8_t {
    Center = 0,
    TopLeft = 1,
    TopCenter = 2,
    TopRight = 3,
    LeftCenter = 4,
    RightCenter = 5,
    BottomLeft = 6,
    BottomCenter = 7,
    BottomRight = 8,
    Custom = 9,
};

Vec2 PivotForAlignment(SpriteAlignment alignment) {
    switch (alignment) {
    case SpriteAlignment::Center:
        return Vec2{0.5f, 0.5f};
    case SpriteAlignment::TopLeft:
        return Vec2{0.0f, 1.0f};
    case SpriteAlignment::TopCenter:
        return Vec2{0.5f, 1.0f};
    case SpriteAlignment::TopRight:
        return Vec2{1.0f, 1.0f};
    case SpriteAlignment::LeftCenter:
        return Vec2{0.0f, 0.5f};
    case SpriteAlignment::RightCenter:
        return Vec2{1.0f, 0.5f};
    case SpriteAlignment::BottomLeft:
        return Vec2{0.0f, 0.0f};
    case SpriteAlignment::BottomCenter:
        return Vec2{0.5f, 0.0f};
    case SpriteAlignment::BottomRight:
        return Vec2{1.0f, 0.0f};
    case SpriteAlignment::Custom:
        break;
    }
    return Vec2{0.5f, 0.5f};
}

std::string LowerAscii(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return result;
}

core::Result<SpriteAlignment> ReadAlignment(const assets::JsonValue* value,
                                            std::string_view context) {
    if (value == nullptr) {
        return SpriteAlignment::Custom;
    }
    if (value->IsNumber()) {
        const double number = value->number_value;
        if (!std::isfinite(number) || number < 0.0 || number > 9.0 ||
            std::floor(number) != number) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + " must be an alignment name or integer 0-9");
        }
        return static_cast<SpriteAlignment>(static_cast<int>(number));
    }
    if (!value->IsString()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be an alignment name or integer 0-9");
    }

    std::string name = LowerAscii(value->string_value);
    name.erase(std::remove_if(name.begin(), name.end(),
                              [](char character) {
                                  return character == '-' || character == '_' ||
                                         std::isspace(static_cast<unsigned char>(character)) != 0;
                              }),
               name.end());
    if (name == "center") {
        return SpriteAlignment::Center;
    }
    if (name == "topleft") {
        return SpriteAlignment::TopLeft;
    }
    if (name == "topcenter") {
        return SpriteAlignment::TopCenter;
    }
    if (name == "topright") {
        return SpriteAlignment::TopRight;
    }
    if (name == "leftcenter") {
        return SpriteAlignment::LeftCenter;
    }
    if (name == "rightcenter") {
        return SpriteAlignment::RightCenter;
    }
    if (name == "bottomleft") {
        return SpriteAlignment::BottomLeft;
    }
    if (name == "bottomcenter") {
        return SpriteAlignment::BottomCenter;
    }
    if (name == "bottomright") {
        return SpriteAlignment::BottomRight;
    }
    if (name == "custom") {
        return SpriteAlignment::Custom;
    }
    return MakeError(ErrorCode::InvalidArgument, std::string(context) +
                                                     " has an unknown alignment '" +
                                                     value->string_value + "'");
}

bool IsValidSpriteId(std::string_view id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](unsigned char value) {
        return std::isalnum(value) != 0 || value == '.' || value == '_' || value == '-';
    });
}

core::Result<std::string> ReadSpriteName(const assets::JsonValue* value, std::string_view id,
                                         std::string_view context) {
    if (value == nullptr) {
        return std::string(id);
    }
    if (!value->IsString() || value->string_value.empty()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be a non-empty string");
    }
    const bool has_control = std::any_of(
        value->string_value.begin(), value->string_value.end(),
        [](unsigned char character) { return character < 0x20U || character == 0x7fU; });
    if (has_control) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must not contain control characters");
    }
    return value->string_value;
}

core::Result<std::string> ResolveProjectRelative(std::string_view project_root,
                                                 std::string_view source_path,
                                                 std::string_view texture_path) {
    std::string joined;
    if (core::path::IsAbsolute(texture_path)) {
        joined = core::path::Normalize(texture_path);
    } else {
        auto resolved = core::path::Join(DirectoryOf(source_path), texture_path);
        if (!resolved) {
            return std::move(resolved).TakeError();
        }
        joined = std::move(resolved).Value();
    }

    std::error_code error;
    const std::filesystem::path absolute = std::filesystem::absolute(Utf8Path(joined), error);
    if (error) {
        return MakeError(ErrorCode::Io, "failed to resolve sprite texture path: " + error.message())
            .WithPath(std::string(texture_path));
    }
    if (!std::filesystem::is_regular_file(absolute, error)) {
        return MakeError(ErrorCode::NotFound, "sprite texture source does not exist")
            .WithPath(std::string(texture_path));
    }
    const std::filesystem::path root = std::filesystem::absolute(Utf8Path(project_root), error);
    if (error) {
        return MakeError(ErrorCode::Io, "failed to resolve project root: " + error.message())
            .WithPath(std::string(project_root));
    }
    const std::filesystem::path relative = std::filesystem::relative(absolute, root, error);
    if (error) {
        return MakeError(ErrorCode::Io,
                         "failed to make sprite texture path relative: " + error.message())
            .WithPath(std::string(texture_path));
    }
    const std::string result = relative.generic_string();
    if (result.empty() || result.rfind("../", 0) == 0 || result == "..") {
        return MakeError(ErrorCode::InvalidArgument,
                         "sprite texture source escapes the project root")
            .WithPath(std::string(texture_path));
    }
    return core::path::Normalize(result);
}

core::Result<std::vector<assets::SpriteSecondaryTexture>>
ReadSecondaryTextures(const assets::JsonValue* value, const ImportRequest& request,
                      std::string_view context) {
    std::vector<assets::SpriteSecondaryTexture> textures;
    if (value == nullptr) {
        return textures;
    }
    if (!value->IsArray()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + ".secondaryTextures must be an array");
    }
    if (value->array_value.size() > assets::kMaxSpriteSecondaryTextures) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " supports at most " +
                             std::to_string(assets::kMaxSpriteSecondaryTextures) +
                             " secondary textures");
    }
    std::unordered_set<std::string> names;
    textures.reserve(value->array_value.size());
    for (std::size_t index = 0; index < value->array_value.size(); ++index) {
        const assets::JsonValue& item = value->array_value[index];
        const std::string itemContext =
            std::string(context) + ".secondaryTextures[" + std::to_string(index) + "]";
        if (!item.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument, itemContext + " must be an object");
        }
        const assets::JsonValue* name = item.Find("name");
        if (name == nullptr || !name->IsString() || name->string_value.empty() ||
            name->string_value.size() > 128U) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".name must be a non-empty string of at most 128 "
                                           "characters");
        }
        if (std::any_of(name->string_value.begin(), name->string_value.end(),
                        [](unsigned char character) {
                            return character < 0x20U || character == 0x7fU;
                        })) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".name must not contain control characters");
        }
        if (name->string_value == "_MainTex" || name->string_value == "_AlphaTex") {
            return MakeError(ErrorCode::InvalidArgument, itemContext + ".name is reserved");
        }
        if (!names.insert(name->string_value).second) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".name duplicates '" + name->string_value + "'");
        }
        const assets::JsonValue* texture = item.Find("texture");
        if (texture == nullptr || !texture->IsString() || texture->string_value.empty()) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".texture must be a non-empty path");
        }
        auto relative = ResolveProjectRelative(request.project_root, request.source_path,
                                               texture->string_value);
        if (!relative) {
            return std::move(relative).TakeError().WithPath(request.source_path);
        }
        const TextureCanonicalAsset* canonical =
            FindCanonicalTextureByPath(request.texture_index, relative.Value());
        if (canonical == nullptr) {
            return MakeError(
                       ErrorCode::NotFound,
                       itemContext +
                           ".texture must be imported from a texture source in the package")
                .WithPath(std::string(texture->string_value));
        }
        textures.push_back(assets::SpriteSecondaryTexture{name->string_value,
                                                          canonical->asset_guid});
    }
    return textures;
}

class SpriteImporter final : public IAssetImporter {
  public:
    std::string_view Name() const noexcept override { return "sprite"; }
    std::uint32_t Version() const noexcept override { return 3; }

    bool Supports(std::string_view extension) const noexcept override {
        return extension == ".sprite" || extension == ".spr";
    }

    core::Result<ImportResult> Import(const ImportRequest& request) const override {
        auto text = ReadText(request.source_path);
        if (!text) {
            return std::move(text).TakeError();
        }
        auto parsed = assets::ParseJson(text.Value());
        if (!parsed) {
            return std::move(parsed).TakeError().WithPath(request.source_path);
        }
        const assets::JsonValue& root = parsed.Value();
        if (!root.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument, "sprite source must be a JSON object")
                .WithPath(request.source_path);
        }

        const assets::JsonValue* texture_value = root.Find("texture");
        if (texture_value == nullptr || !texture_value->IsString() ||
            texture_value->string_value.empty()) {
            return MakeError(ErrorCode::InvalidArgument,
                             "sprite source requires a non-empty 'texture' path")
                .WithPath(request.source_path);
        }
        if (request.texture_index == nullptr) {
            return MakeError(ErrorCode::Internal, "sprite importer has no texture index")
                .WithPath(request.source_path);
        }
        auto texture_relative = ResolveProjectRelative(request.project_root, request.source_path,
                                                       texture_value->string_value);
        if (!texture_relative) {
            return std::move(texture_relative).TakeError();
        }
        const TextureCanonicalAsset* canonical =
            FindCanonicalTextureByPath(request.texture_index, texture_relative.Value());
        if (canonical == nullptr) {
            return MakeError(ErrorCode::NotFound,
                             "sprite texture must be imported from a texture source in the package")
                .WithPath(std::string(texture_value->string_value));
        }

        assets::SpriteAsset sprite;
        sprite.name = std::string(core::path::Stem(core::path::FileName(request.source_path)));
        if (const assets::JsonValue* name = root.Find("name"); name != nullptr) {
            if (!name->IsString() || name->string_value.empty()) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "sprite 'name' must be a non-empty string")
                    .WithPath(request.source_path);
            }
            sprite.name = name->string_value;
        }
        sprite.texture = canonical->asset_guid;

        auto rect = ReadVec4(root.Find("rect"), "sprite 'rect'", Vec4{0.0f, 0.0f, 0.0f, 0.0f});
        if (!rect) {
            return std::move(rect).TakeError().WithPath(request.source_path);
        }
        sprite.rect = rect.Value();
        if (sprite.rect.z < 0.0f || sprite.rect.w < 0.0f) {
            return MakeError(ErrorCode::InvalidArgument,
                             "sprite 'rect' width and height must be non-negative")
                .WithPath(request.source_path);
        }

        auto pivot = ReadVec2(root.Find("pivot"), "sprite 'pivot'", Vec2{0.5f, 0.5f});
        if (!pivot) {
            return std::move(pivot).TakeError().WithPath(request.source_path);
        }
        sprite.pivot = pivot.Value();

        auto pixels_per_unit =
            ReadNumber(root.Find("pixelsPerUnit"), "sprite 'pixelsPerUnit'", 100.0f);
        if (!pixels_per_unit) {
            return std::move(pixels_per_unit).TakeError().WithPath(request.source_path);
        }
        if (pixels_per_unit.Value() <= 0.0f) {
            return MakeError(ErrorCode::InvalidArgument,
                             "sprite 'pixelsPerUnit' must be greater than zero")
                .WithPath(request.source_path);
        }
        sprite.pixels_per_unit = pixels_per_unit.Value();

        auto border = ReadVec4(root.Find("border"), "sprite 'border'", Vec4{});
        if (!border) {
            return std::move(border).TakeError().WithPath(request.source_path);
        }
        sprite.border = border.Value();
        auto outline = ReadShapePoints(root.Find("outline"), "sprite 'outline'");
        if (!outline) {
            return std::move(outline).TakeError().WithPath(request.source_path);
        }
        sprite.outline = std::move(outline).Value();
        auto physicsShape = ReadShapePoints(root.Find("physicsShape"), "sprite 'physicsShape'");
        if (!physicsShape) {
            return std::move(physicsShape).TakeError().WithPath(request.source_path);
        }
        sprite.physics_shape = std::move(physicsShape).Value();
        auto secondary =
            ReadSecondaryTextures(root.Find("secondaryTextures"), request, "sprite");
        if (!secondary) {
            return std::move(secondary).TakeError().WithPath(request.source_path);
        }
        sprite.secondary_textures = std::move(secondary).Value();

        std::vector<core::AssetGuid> dependencies{canonical->asset_guid};
        for (const assets::SpriteSecondaryTexture& texture : sprite.secondary_textures) {
            if (std::find(dependencies.begin(), dependencies.end(), texture.texture) ==
                dependencies.end()) {
                dependencies.push_back(texture.texture);
            }
        }

        ImportResult result;
        CookedAsset cooked;
        cooked.guid = request.source_guid;
        cooked.local_id = "sprite";
        cooked.role = "sprite";
        cooked.object = std::make_shared<assets::SpriteAsset>(std::move(sprite));
        cooked.dependencies = dependencies;
        result.assets.push_back(std::move(cooked));
        result.dependencies = std::move(dependencies);
        return result;
    }
};

class SpriteSheetImporter final : public IAssetImporter {
  public:
    std::string_view Name() const noexcept override { return "spritesheet"; }
    std::uint32_t Version() const noexcept override { return 3; }

    bool Supports(std::string_view extension) const noexcept override {
        return extension == ".spritesheet";
    }

    core::Result<ImportResult> Import(const ImportRequest& request) const override {
        auto text = ReadText(request.source_path);
        if (!text) {
            return std::move(text).TakeError();
        }
        auto parsed = assets::ParseJson(text.Value());
        if (!parsed) {
            return std::move(parsed).TakeError().WithPath(request.source_path);
        }
        const assets::JsonValue& root = parsed.Value();
        if (!root.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument, "spritesheet source must be a JSON object")
                .WithPath(request.source_path);
        }

        const assets::JsonValue* texture_value = root.Find("texture");
        if (texture_value == nullptr || !texture_value->IsString() ||
            texture_value->string_value.empty()) {
            return MakeError(ErrorCode::InvalidArgument,
                             "spritesheet source requires a non-empty 'texture' path")
                .WithPath(request.source_path);
        }
        if (request.texture_index == nullptr) {
            return MakeError(ErrorCode::Internal, "spritesheet importer has no texture index")
                .WithPath(request.source_path);
        }
        auto texture_relative = ResolveProjectRelative(request.project_root, request.source_path,
                                                       texture_value->string_value);
        if (!texture_relative) {
            return std::move(texture_relative).TakeError();
        }
        const TextureCanonicalAsset* canonical =
            FindCanonicalTextureByPath(request.texture_index, texture_relative.Value());
        if (canonical == nullptr) {
            return MakeError(
                       ErrorCode::NotFound,
                       "spritesheet texture must be imported from a texture source in the package")
                .WithPath(std::string(texture_value->string_value));
        }

        auto pixels_per_unit =
            ReadNumber(root.Find("pixelsPerUnit"), "spritesheet 'pixelsPerUnit'", 100.0f);
        if (!pixels_per_unit) {
            return std::move(pixels_per_unit).TakeError().WithPath(request.source_path);
        }
        if (pixels_per_unit.Value() <= 0.0f) {
            return MakeError(ErrorCode::InvalidArgument,
                             "spritesheet 'pixelsPerUnit' must be greater than zero")
                .WithPath(request.source_path);
        }
        auto secondary =
            ReadSecondaryTextures(root.Find("secondaryTextures"), request, "spritesheet");
        if (!secondary) {
            return std::move(secondary).TakeError().WithPath(request.source_path);
        }
        const std::vector<assets::SpriteSecondaryTexture> secondaryTextures =
            std::move(secondary).Value();

        const assets::JsonValue* sprites = root.Find("sprites");
        if (sprites == nullptr || !sprites->IsArray() || sprites->array_value.empty()) {
            return MakeError(ErrorCode::InvalidArgument,
                             "spritesheet source requires a non-empty 'sprites' array")
                .WithPath(request.source_path);
        }

        auto texture_path = core::path::Join(request.project_root, canonical->relative_path);
        if (!texture_path) {
            return std::move(texture_path).TakeError();
        }
        auto texture_bytes = ReadBytes(texture_path.Value());
        if (!texture_bytes) {
            return std::move(texture_bytes).TakeError();
        }
        auto texture_size = ReadTextureDimensions(std::span<const std::byte>(texture_bytes.Value()),
                                                  canonical->relative_path);
        if (!texture_size) {
            return std::move(texture_size).TakeError();
        }
        const float texture_width = static_cast<float>(texture_size.Value().first);
        const float texture_height = static_cast<float>(texture_size.Value().second);

        struct SheetEntry {
            std::string id;
            std::string name;
            Vec4 rect;
            Vec2 pivot;
            Vec4 border;
            std::vector<Vec2> outline;
            std::vector<Vec2> physicsShape;
        };
        std::vector<SheetEntry> entries;
        entries.reserve(sprites->array_value.size());
        std::unordered_set<std::string> ids;
        std::unordered_set<std::string> names;
        for (std::size_t index = 0; index < sprites->array_value.size(); ++index) {
            const assets::JsonValue& value = sprites->array_value[index];
            const std::string context = "sprites[" + std::to_string(index) + "]";
            if (!value.IsObject()) {
                return MakeError(ErrorCode::InvalidArgument, context + " must be an object")
                    .WithPath(request.source_path);
            }

            const assets::JsonValue* id_value = value.Find("id");
            if (id_value == nullptr || !id_value->IsString() ||
                !IsValidSpriteId(id_value->string_value)) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".id must be a non-empty identifier of at most 128 "
                                           "letters, digits, '.', '_' or '-'")
                    .WithPath(request.source_path);
            }
            auto name =
                ReadSpriteName(value.Find("name"), id_value->string_value, context + ".name");
            if (!name) {
                return std::move(name).TakeError().WithPath(request.source_path);
            }
            if (!ids.insert(id_value->string_value).second) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".id duplicates '" + id_value->string_value + "'")
                    .WithPath(request.source_path);
            }
            if (!names.insert(name.Value()).second) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".name duplicates '" + name.Value() + "'")
                    .WithPath(request.source_path);
            }

            auto rect = ReadVec4(value.Find("rect"), context + ".rect", Vec4{});
            if (!rect) {
                return std::move(rect).TakeError().WithPath(request.source_path);
            }
            const Vec4 pixel_rect = rect.Value();
            if (pixel_rect.z <= 0.0f || pixel_rect.w <= 0.0f) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".rect width and height must be greater than zero")
                    .WithPath(request.source_path);
            }
            if (pixel_rect.x < 0.0f || pixel_rect.y < 0.0f ||
                pixel_rect.x + pixel_rect.z > texture_width + 0.001f ||
                pixel_rect.y + pixel_rect.w > texture_height + 0.001f) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".rect is outside the texture bounds")
                    .WithPath(request.source_path);
            }

            auto alignment = ReadAlignment(value.Find("alignment"), context + ".alignment");
            if (!alignment) {
                return std::move(alignment).TakeError().WithPath(request.source_path);
            }
            auto pivot = ReadVec2(value.Find("pivot"), context + ".pivot", Vec2{0.5f, 0.5f});
            if (!pivot) {
                return std::move(pivot).TakeError().WithPath(request.source_path);
            }
            Vec2 resolved_pivot = pivot.Value();
            if (resolved_pivot.x < 0.0f || resolved_pivot.x > 1.0f || resolved_pivot.y < 0.0f ||
                resolved_pivot.y > 1.0f) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".pivot must be between 0 and 1")
                    .WithPath(request.source_path);
            }
            if (alignment.Value() != SpriteAlignment::Custom) {
                resolved_pivot = PivotForAlignment(alignment.Value());
            }

            auto border = ReadVec4(value.Find("border"), context + ".border", Vec4{});
            if (!border) {
                return std::move(border).TakeError().WithPath(request.source_path);
            }
            const Vec4 pixel_border = border.Value();
            if (pixel_border.x < 0.0f || pixel_border.y < 0.0f || pixel_border.z < 0.0f ||
                pixel_border.w < 0.0f || pixel_border.x + pixel_border.z > pixel_rect.z + 0.001f ||
                pixel_border.y + pixel_border.w > pixel_rect.w + 0.001f) {
                return MakeError(ErrorCode::InvalidArgument,
                                 context + ".border must be non-negative and fit inside the rect")
                    .WithPath(request.source_path);
            }

            auto outline = ReadShapePoints(value.Find("outline"), context + ".outline");
            if (!outline) {
                return std::move(outline).TakeError().WithPath(request.source_path);
            }
            auto physicsShape =
                ReadShapePoints(value.Find("physicsShape"), context + ".physicsShape");
            if (!physicsShape) {
                return std::move(physicsShape).TakeError().WithPath(request.source_path);
            }

            entries.push_back(SheetEntry{id_value->string_value, name.Value(), pixel_rect,
                                         resolved_pivot, pixel_border, std::move(outline).Value(),
                                         std::move(physicsShape).Value()});
        }

        std::vector<core::AssetGuid> dependencies{canonical->asset_guid};
        for (const assets::SpriteSecondaryTexture& texture : secondaryTextures) {
            if (std::find(dependencies.begin(), dependencies.end(), texture.texture) ==
                dependencies.end()) {
                dependencies.push_back(texture.texture);
            }
        }

        ImportResult result;
        result.assets.reserve(entries.size());
        for (const SheetEntry& entry : entries) {
            assets::SpriteAsset sprite;
            sprite.name = entry.name;
            sprite.texture = canonical->asset_guid;
            sprite.rect = entry.rect;
            sprite.pivot = entry.pivot;
            sprite.pixels_per_unit = pixels_per_unit.Value();
            sprite.border = entry.border;
            sprite.outline = entry.outline;
            sprite.physics_shape = entry.physicsShape;
            sprite.secondary_textures = secondaryTextures;

            CookedAsset cooked;
            cooked.local_id = entry.id;
            cooked.role = "spritesheet";
            cooked.object = std::make_shared<assets::SpriteAsset>(std::move(sprite));
            cooked.dependencies = dependencies;
            result.assets.push_back(std::move(cooked));
        }
        result.dependencies = std::move(dependencies);
        return result;
    }
};

} // namespace

std::shared_ptr<const IAssetImporter> MakeSpriteImporter() {
    return std::make_shared<SpriteImporter>();
}

std::shared_ptr<const IAssetImporter> MakeSpriteSheetImporter() {
    return std::make_shared<SpriteSheetImporter>();
}

} // namespace parcel::import
