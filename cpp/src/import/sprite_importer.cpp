#include "parcel/assets/json.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/core/error.hpp"
#include "parcel/core/path.hpp"
#include "parcel/core/platform_file.hpp"
#include "parcel/import/importer.hpp"
#include "parcel/import/texture_dedup.hpp"

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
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
        return MakeError(ErrorCode::Io, "failed to resolve sprite texture path: " +
                                            error.message())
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
        return MakeError(ErrorCode::Io, "failed to make sprite texture path relative: " +
                                            error.message())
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

class SpriteImporter final : public IAssetImporter {
  public:
    std::string_view Name() const noexcept override { return "sprite"; }
    std::uint32_t Version() const noexcept override { return 1; }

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
            return MakeError(
                       ErrorCode::NotFound,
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

        ImportResult result;
        CookedAsset cooked;
        cooked.guid = request.source_guid;
        cooked.local_id = "sprite";
        cooked.role = "sprite";
        cooked.object = std::make_shared<assets::SpriteAsset>(std::move(sprite));
        cooked.dependencies.push_back(canonical->asset_guid);
        result.assets.push_back(std::move(cooked));
        result.dependencies.push_back(canonical->asset_guid);
        return result;
    }
};

} // namespace

std::shared_ptr<const IAssetImporter> MakeSpriteImporter() {
    return std::make_shared<SpriteImporter>();
}

} // namespace parcel::import
