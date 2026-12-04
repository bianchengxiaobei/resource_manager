#include "parcel/assets/material_asset.hpp"
#include "parcel/core/error.hpp"
#include "parcel/core/path.hpp"
#include "parcel/core/platform_file.hpp"
#include "parcel/import/importer.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/import/texture_dedup.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace parcel::import {
namespace {

using core::ErrorCode;
using core::MakeError;

constexpr std::size_t kMaxMaterialParentDepth = 32;

core::Result<std::string> ReadText(const std::string& path) {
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

std::filesystem::path Utf8Path(std::string_view text) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string PathText(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

core::Result<std::string> ResolveProjectReference(std::string_view projectRoot,
                                                  std::string_view sourcePath,
                                                  std::string_view value,
                                                  std::string_view context) {
    if (value.empty()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be a non-empty path");
    }
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::weakly_canonical(Utf8Path(projectRoot), error);
    if (error) {
        return MakeError(ErrorCode::Io, "failed to resolve project root")
            .WithPath(std::string(projectRoot));
    }
    const std::filesystem::path reference = Utf8Path(value);
    std::filesystem::path candidate;
    if (reference.is_absolute()) {
        candidate = reference;
    } else {
        candidate = Utf8Path(sourcePath).parent_path() / reference;
        if (!std::filesystem::exists(candidate, error) || error) {
            error.clear();
            candidate = root / reference;
        }
    }
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, error);
    if (error) {
        return MakeError(ErrorCode::Io, std::string(context) + " cannot be resolved")
            .WithPath(std::string(value));
    }
    const std::filesystem::path relative = std::filesystem::relative(canonical, root, error);
    if (error || relative.empty() || relative == ".." ||
        relative.generic_string().starts_with("../")) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " escapes the project root")
            .WithPath(std::string(value));
    }
    return relative.generic_string();
}

const assets::JsonValue* FindValue(const assets::JsonValue& object, std::string_view key) {
    return object.IsObject() ? object.Find(key) : nullptr;
}

core::Result<std::string> ReadString(const assets::JsonValue* value, std::string_view context,
                                     std::string fallback = {}) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsString()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be a string");
    }
    return value->string_value;
}

core::Result<bool> ReadBool(const assets::JsonValue* value, std::string_view context,
                            bool fallback) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsBool()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be a boolean");
    }
    return value->bool_value;
}

core::Result<double> ReadNumber(const assets::JsonValue* value, std::string_view context,
                                double fallback) {
    if (value == nullptr) {
        return fallback;
    }
    if (!value->IsNumber() || !std::isfinite(value->number_value)) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be a finite number");
    }
    return value->number_value;
}

core::Result<int> ReadInt(const assets::JsonValue* value, std::string_view context, int fallback) {
    auto number = ReadNumber(value, context, static_cast<double>(fallback));
    if (!number) {
        return std::move(number).TakeError();
    }
    const double raw = number.Value();
    if (raw < static_cast<double>(std::numeric_limits<int>::min()) ||
        raw > static_cast<double>(std::numeric_limits<int>::max()) || std::floor(raw) != raw) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an integer");
    }
    return static_cast<int>(raw);
}

core::Result<std::vector<double>> ReadNumberArray(const assets::JsonValue* value,
                                                  std::string_view context, std::size_t count) {
    if (value == nullptr) {
        return std::vector<double>(count, 0.0);
    }
    if (!value->IsArray() || value->array_value.size() != count) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must contain " +
                                                         std::to_string(count) + " numbers");
    }
    std::vector<double> result;
    result.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const assets::JsonValue& item = value->array_value[index];
        if (!item.IsNumber() || !std::isfinite(item.number_value)) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + " contains a non-finite number");
        }
        result.push_back(item.number_value);
    }
    return result;
}

void MergeJson(assets::JsonValue& target, const assets::JsonValue& source) {
    if (!target.IsObject() || !source.IsObject()) {
        target = source;
        return;
    }
    for (const auto& [key, value] : source.object_value) {
        const auto found = std::find_if(target.object_value.begin(), target.object_value.end(),
                                        [&](const auto& entry) { return entry.first == key; });
        if (found == target.object_value.end()) {
            target.object_value.emplace_back(key, value);
        } else if (key == "textures" || key == "variants") {
            MergeJson(found->second, value);
        } else if (found->second.IsObject() && value.IsObject()) {
            MergeJson(found->second, value);
        } else {
            found->second = value;
        }
    }
}

core::Result<void> NormalizeTexturePathsInObject(assets::JsonValue& object,
                                                 std::string_view projectRoot,
                                                 std::string_view sourcePath,
                                                 std::string_view context) {
    if (!object.IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an object");
    }
    for (auto& [slot, value] : object.object_value) {
        if (!value.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + "." + slot + " must be an object");
        }
        assets::JsonValue* path = nullptr;
        for (auto& [key, entry] : value.object_value) {
            if (key == "path") {
                path = &entry;
                break;
            }
        }
        if (path == nullptr) {
            continue;
        }
        if (!path->IsString()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + "." + slot + ".path must be a string");
        }
        auto relative = ResolveProjectReference(projectRoot, sourcePath, path->string_value,
                                                std::string(context) + "." + slot + ".path");
        if (!relative) {
            return std::move(relative).TakeError();
        }
        path->string_value = std::move(relative).Value();
    }
    return {};
}

core::Result<void> NormalizeTexturePaths(assets::JsonValue& root, std::string_view projectRoot,
                                         std::string_view sourcePath) {
    if (assets::JsonValue* textures = nullptr; root.IsObject()) {
        for (auto& [key, value] : root.object_value) {
            if (key == "textures") {
                textures = &value;
            }
        }
        if (textures != nullptr) {
            auto normalized =
                NormalizeTexturePathsInObject(*textures, projectRoot, sourcePath, "textures");
            if (!normalized) {
                return normalized;
            }
        }
    }
    assets::JsonValue* variants = nullptr;
    if (root.IsObject()) {
        for (auto& [key, value] : root.object_value) {
            if (key == "variants") {
                variants = &value;
            }
        }
    }
    if (variants == nullptr) {
        return {};
    }
    if (!variants->IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, "variants must be an object");
    }
    for (auto& [name, variant] : variants->object_value) {
        if (!variant.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument, "variants." + name + " must be an object");
        }
        for (auto& [key, value] : variant.object_value) {
            if (key != "textures") {
                continue;
            }
            auto normalized = NormalizeTexturePathsInObject(value, projectRoot, sourcePath,
                                                            "variants." + name + ".textures");
            if (!normalized) {
                return normalized;
            }
        }
    }
    return {};
}

core::Result<assets::JsonValue> LoadMaterialJson(const ImportRequest& request,
                                                 std::string_view relativePath,
                                                 std::vector<std::string>& stack,
                                                 std::vector<std::string>& parentDependencies) {
    if (stack.size() >= kMaxMaterialParentDepth) {
        return MakeError(ErrorCode::InvalidArgument, "material parent depth exceeds limit")
            .WithPath(std::string(relativePath));
    }
    for (const std::string& entry : stack) {
        if (entry == relativePath) {
            return MakeError(ErrorCode::InvalidArgument, "material parent cycle detected")
                .WithPath(std::string(relativePath));
        }
    }
    stack.emplace_back(relativePath);

    const std::filesystem::path source = Utf8Path(request.project_root) / Utf8Path(relativePath);
    const std::string sourceText = PathText(source);
    auto text = ReadText(sourceText);
    if (!text) {
        stack.pop_back();
        return std::move(text).TakeError().WithPath(sourceText);
    }
    auto parsed = assets::ParseJson(text.Value());
    if (!parsed) {
        stack.pop_back();
        return std::move(parsed).TakeError().WithPath(sourceText);
    }
    assets::JsonValue root = std::move(parsed).Value();
    if (!root.IsObject()) {
        stack.pop_back();
        return MakeError(ErrorCode::InvalidArgument, "material source must be a JSON object")
            .WithPath(sourceText);
    }
    if (const assets::JsonValue* schema = FindValue(root, "schema"); schema != nullptr) {
        if (!schema->IsNumber() || schema->number_value != 1.0) {
            stack.pop_back();
            return MakeError(ErrorCode::InvalidArgument, "material.schema must be 1")
                .WithPath(sourceText);
        }
    }
    auto normalized = NormalizeTexturePaths(root, request.project_root, sourceText);
    if (!normalized) {
        stack.pop_back();
        return std::move(normalized).TakeError().WithPath(sourceText);
    }

    assets::JsonValue merged;
    const assets::JsonValue* parentValue = FindValue(root, "parent");
    if (parentValue != nullptr) {
        auto parent = ReadString(parentValue, "parent");
        if (!parent) {
            stack.pop_back();
            return std::move(parent).TakeError().WithPath(sourceText);
        }
        if (!parent.Value().empty()) {
            auto parentRelative =
                ResolveProjectReference(request.project_root, sourceText, parent.Value(), "parent");
            if (!parentRelative) {
                stack.pop_back();
                return std::move(parentRelative).TakeError().WithPath(sourceText);
            }
            parentDependencies.push_back(parentRelative.Value());
            auto parentJson =
                LoadMaterialJson(request, parentRelative.Value(), stack, parentDependencies);
            if (!parentJson) {
                stack.pop_back();
                return std::move(parentJson).TakeError();
            }
            merged = std::move(parentJson).Value();
        }
    }
    MergeJson(merged, root);
    stack.pop_back();
    return merged;
}

bool ParseFeature(std::string_view name, std::uint32_t& features) {
    if (name == "clearCoat") {
        features |= assets::MaterialFeatureClearCoat;
    } else if (name == "transmission") {
        features |= assets::MaterialFeatureTransmission;
    } else if (name == "ior") {
        features |= assets::MaterialFeatureIor;
    } else if (name == "iridescence") {
        features |= assets::MaterialFeatureIridescence;
    } else if (name == "anisotropy") {
        features |= assets::MaterialFeatureAnisotropy;
    } else if (name == "emissiveStrength") {
        features |= assets::MaterialFeatureEmissiveStrength;
    } else if (name == "subsurface") {
        features |= assets::MaterialFeatureSubsurface;
    } else {
        return false;
    }
    return true;
}

core::Result<assets::TextureSampler> ReadSampler(const assets::JsonValue& object,
                                                 std::string_view context) {
    assets::TextureSampler sampler;
    auto readWrap = [&](const assets::JsonValue* value,
                        std::string_view name) -> core::Result<assets::TextureWrap> {
        auto text = ReadString(value, std::string(context) + "." + std::string(name));
        if (!text) {
            return std::move(text).TakeError();
        }
        if (text.Value().empty() || text.Value() == "clamp") {
            return assets::TextureWrap::Clamp;
        }
        if (text.Value() == "repeat") {
            return assets::TextureWrap::Repeat;
        }
        if (text.Value() == "mirror") {
            return assets::TextureWrap::Mirror;
        }
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + "." + std::string(name) + " is invalid");
    };
    auto readFilter = [&](const assets::JsonValue* value,
                          std::string_view name) -> core::Result<assets::TextureFilter> {
        auto text = ReadString(value, std::string(context) + "." + std::string(name));
        if (!text) {
            return std::move(text).TakeError();
        }
        if (text.Value().empty() || text.Value() == "linear") {
            return assets::TextureFilter::Linear;
        }
        if (text.Value() == "nearest") {
            return assets::TextureFilter::Nearest;
        }
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + "." + std::string(name) + " is invalid");
    };
    auto wrapS = readWrap(FindValue(object, "wrapS"), "wrapS");
    if (!wrapS) {
        return std::move(wrapS).TakeError();
    }
    auto wrapT = readWrap(FindValue(object, "wrapT"), "wrapT");
    if (!wrapT) {
        return std::move(wrapT).TakeError();
    }
    auto minFilter = readFilter(FindValue(object, "minFilter"), "minFilter");
    if (!minFilter) {
        return std::move(minFilter).TakeError();
    }
    auto magFilter = readFilter(FindValue(object, "magFilter"), "magFilter");
    if (!magFilter) {
        return std::move(magFilter).TakeError();
    }
    auto readMipFilter = [&](const assets::JsonValue* value,
                             std::string_view name) -> core::Result<assets::TextureMipFilter> {
        auto text = ReadString(value, std::string(context) + "." + std::string(name));
        if (!text) {
            return std::move(text).TakeError();
        }
        if (text.Value().empty() || text.Value() == "linear") {
            return assets::TextureMipFilter::Linear;
        }
        if (text.Value() == "nearest") {
            return assets::TextureMipFilter::Nearest;
        }
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + "." + std::string(name) + " is invalid");
    };
    auto mipFilter = readMipFilter(FindValue(object, "mipFilter"), "mipFilter");
    if (!mipFilter) {
        return std::move(mipFilter).TakeError();
    }
    sampler.wrap_s = wrapS.Value();
    sampler.wrap_t = wrapT.Value();
    sampler.min_filter = minFilter.Value();
    sampler.mag_filter = magFilter.Value();
    sampler.mip_filter = mipFilter.Value();
    return sampler;
}

core::Result<void> ReadTexture(const ImportRequest& request, const assets::JsonValue& value,
                               assets::TextureRef& texture, std::string_view context,
                               std::vector<core::AssetGuid>& dependencies,
                               std::vector<std::string>& warnings) {
    if (!value.IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an object");
    }
    auto path = ReadString(FindValue(value, "path"), std::string(context) + ".path");
    if (!path) {
        return std::move(path).TakeError();
    }
    if (path.Value().empty()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + ".path must not be empty");
    }
    const TextureCanonicalAsset* canonical =
        FindCanonicalTextureByPath(request.texture_index, path.Value());
    if (canonical == nullptr) {
        return MakeError(
                   ErrorCode::NotFound,
                   std::string(context) +
                       " must be imported from a texture source in the package: " + path.Value())
            .WithPath(path.Value());
    }
    auto uvSet = ReadInt(FindValue(value, "uvSet"), std::string(context) + ".uvSet", 0);
    if (!uvSet) {
        return std::move(uvSet).TakeError();
    }
    if (uvSet.Value() < 0 || uvSet.Value() > 15) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + ".uvSet must be between 0 and 15");
    }
    auto sampler = ReadSampler(value, context);
    if (!sampler) {
        return std::move(sampler).TakeError();
    }
    auto variant = ReadString(FindValue(value, "variant"), std::string(context) + ".variant");
    if (!variant) {
        return std::move(variant).TakeError();
    }
    if (!variant.Value().empty() && variant.Value() != "default") {
        warnings.push_back(std::string(context) +
                           ".variant requires material variant import support; using default");
    }
    texture.texture = canonical->asset_guid;
    texture.uv_set = uvSet.Value();
    texture.sampler = sampler.Value();
    if (std::find(dependencies.begin(), dependencies.end(), texture.texture) ==
        dependencies.end()) {
        dependencies.push_back(texture.texture);
    }
    return {};
}

core::Result<void> ApplyMaterialFields(const ImportRequest& request,
                                       const assets::JsonValue& object,
                                       assets::MaterialAsset& material, std::string_view context,
                                       std::vector<core::AssetGuid>& dependencies,
                                       std::vector<std::string>& warnings) {
    if (!object.IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an object");
    }
    auto name =
        ReadString(FindValue(object, "name"), std::string(context) + ".name", material.name);
    if (!name) {
        return std::move(name).TakeError();
    }
    material.name = std::move(name).Value();

    if (const assets::JsonValue* type = FindValue(object, "type"); type != nullptr) {
        auto text = ReadString(type, std::string(context) + ".type");
        if (!text) {
            return std::move(text).TakeError();
        }
        if (text.Value() == "lit") {
            material.type = assets::MaterialType::Lit;
        } else if (text.Value() == "unlit") {
            material.type = assets::MaterialType::Unlit;
        } else {
            return MakeError(ErrorCode::InvalidArgument, std::string(context) + ".type is invalid");
        }
    }
    if (const assets::JsonValue* alpha = FindValue(object, "alphaMode"); alpha != nullptr) {
        auto text = ReadString(alpha, std::string(context) + ".alphaMode");
        if (!text) {
            return std::move(text).TakeError();
        }
        if (text.Value() == "opaque") {
            material.alpha_mode = assets::AlphaMode::Opaque;
        } else if (text.Value() == "mask") {
            material.alpha_mode = assets::AlphaMode::Mask;
        } else if (text.Value() == "blend") {
            material.alpha_mode = assets::AlphaMode::Blend;
        } else {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".alphaMode is invalid");
        }
    }
    auto doubleSided = ReadBool(FindValue(object, "doubleSided"),
                                std::string(context) + ".doubleSided", material.double_sided);
    if (!doubleSided) {
        return std::move(doubleSided).TakeError();
    }
    material.double_sided = doubleSided.Value();
    auto renderQueue = ReadInt(FindValue(object, "renderQueue"),
                               std::string(context) + ".renderQueue", material.render_queue);
    if (!renderQueue) {
        return std::move(renderQueue).TakeError();
    }
    material.render_queue = renderQueue.Value();

    if (const assets::JsonValue* features = FindValue(object, "features"); features != nullptr) {
        if (!features->IsArray()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".features must be an array");
        }
        for (const assets::JsonValue& entry : features->array_value) {
            if (!entry.IsString() || !ParseFeature(entry.string_value, material.features)) {
                return MakeError(ErrorCode::InvalidArgument,
                                 std::string(context) + ".features contains an unknown name");
            }
        }
    }

    if (const assets::JsonValue* value = FindValue(object, "baseColor"); value != nullptr) {
        auto baseColor = ReadNumberArray(value, std::string(context) + ".baseColor", 4);
        if (!baseColor) {
            return std::move(baseColor).TakeError();
        }
        material.base_color_factor = parcel::Vec4{
            static_cast<float>(baseColor.Value()[0]), static_cast<float>(baseColor.Value()[1]),
            static_cast<float>(baseColor.Value()[2]), static_cast<float>(baseColor.Value()[3])};
    }
    auto readUnit = [&](const char* name, float& target, bool unit) -> core::Result<void> {
        auto value = ReadNumber(FindValue(object, name), std::string(context) + "." + name, target);
        if (!value) {
            return std::move(value).TakeError();
        }
        const double raw = value.Value();
        if (unit && (raw < 0.0 || raw > 1.0)) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + "." + name + " must be between 0 and 1");
        }
        target = static_cast<float>(raw);
        return {};
    };
    auto readFloat = [&](const char* name, float& target) -> core::Result<void> {
        auto value = ReadNumber(FindValue(object, name), std::string(context) + "." + name, target);
        if (!value) {
            return std::move(value).TakeError();
        }
        target = static_cast<float>(value.Value());
        return {};
    };
    if (auto result = readUnit("metallic", material.metallic, true); !result) {
        return result;
    }
    if (auto result = readUnit("roughness", material.roughness, true); !result) {
        return result;
    }
    if (const assets::JsonValue* value = FindValue(object, "emissive"); value != nullptr) {
        auto emissive = ReadNumberArray(value, std::string(context) + ".emissive", 3);
        if (!emissive) {
            return std::move(emissive).TakeError();
        }
        material.emissive_factor = parcel::Vec3{static_cast<float>(emissive.Value()[0]),
                                                static_cast<float>(emissive.Value()[1]),
                                                static_cast<float>(emissive.Value()[2])};
    }
    if (auto result = readFloat("emissiveStrength", material.emissive_strength); !result) {
        return result;
    }
    if (auto result = readFloat("normalScale", material.normal_scale); !result) {
        return result;
    }
    if (auto result = readUnit("occlusionStrength", material.occlusion_strength, true); !result) {
        return result;
    }
    if (auto result = readUnit("alphaCutoff", material.alpha_cutoff, true); !result) {
        return result;
    }
    if (auto result = readFloat("clearCoat", material.clear_coat); !result) {
        return result;
    }
    if (auto result = readUnit("clearCoatRoughness", material.clear_coat_roughness, true);
        !result) {
        return result;
    }
    if (auto result = readFloat("clearCoatNormalScale", material.clear_coat_normal_scale);
        !result) {
        return result;
    }
    if (auto result = readUnit("transmission", material.transmission, true); !result) {
        return result;
    }
    if (auto result = readFloat("thickness", material.thickness); !result) {
        return result;
    }
    if (auto result = readFloat("ior", material.ior); !result) {
        return result;
    }
    if (auto result = readUnit("iridescence", material.iridescence, true); !result) {
        return result;
    }
    if (auto result = readFloat("iridescenceIor", material.iridescence_ior); !result) {
        return result;
    }
    if (auto result = readFloat("iridescenceThickness", material.iridescence_thickness); !result) {
        return result;
    }
    if (auto result = readFloat("anisotropy", material.anisotropy); !result) {
        return result;
    }
    if (auto result = readFloat("anisotropyRotation", material.anisotropy_rotation); !result) {
        return result;
    }
    if (auto result = readUnit("subsurfaceMask", material.subsurface_mask, true); !result) {
        return result;
    }
    if (FindValue(object, "clearCoat") != nullptr ||
        FindValue(object, "clearCoatRoughness") != nullptr ||
        FindValue(object, "clearCoatNormalScale") != nullptr) {
        material.features |= assets::MaterialFeatureClearCoat;
    }
    if (FindValue(object, "transmission") != nullptr) {
        material.features |= assets::MaterialFeatureTransmission;
    }
    if (FindValue(object, "ior") != nullptr) {
        material.features |= assets::MaterialFeatureIor;
    }
    if (FindValue(object, "iridescence") != nullptr) {
        material.features |= assets::MaterialFeatureIridescence;
    }
    if (FindValue(object, "anisotropy") != nullptr) {
        material.features |= assets::MaterialFeatureAnisotropy;
    }
    if (FindValue(object, "emissiveStrength") != nullptr) {
        material.features |= assets::MaterialFeatureEmissiveStrength;
    }
    if (FindValue(object, "subsurfaceMask") != nullptr) {
        material.features |= assets::MaterialFeatureSubsurface;
    }
    auto diffusionProfile =
        ReadString(FindValue(object, "diffusionProfile"),
                   std::string(context) + ".diffusionProfile", material.diffusion_profile);
    if (!diffusionProfile) {
        return std::move(diffusionProfile).TakeError();
    }
    material.diffusion_profile = std::move(diffusionProfile).Value();
    auto maskMapPacked =
        ReadBool(FindValue(object, "maskMapPacked"), std::string(context) + ".maskMapPacked",
                 material.mask_map_packed);
    if (!maskMapPacked) {
        return std::move(maskMapPacked).TakeError();
    }
    material.mask_map_packed = maskMapPacked.Value();

    if (const assets::JsonValue* textures = FindValue(object, "textures"); textures != nullptr) {
        if (!textures->IsObject()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".textures must be an object");
        }
        for (const auto& [slot, value] : textures->object_value) {
            assets::TextureRef* target = nullptr;
            if (slot == "baseColor") {
                target = &material.base_color_texture;
            } else if (slot == "metallicRoughness") {
                target = &material.metallic_roughness_texture;
            } else if (slot == "normal") {
                target = &material.normal_texture;
            } else if (slot == "occlusion") {
                target = &material.occlusion_texture;
            } else if (slot == "emissive") {
                target = &material.emissive_texture;
            } else {
                return MakeError(ErrorCode::InvalidArgument, std::string(context) + ".textures." +
                                                                 slot +
                                                                 " is not a material texture slot");
            }
            auto result =
                ReadTexture(request, value, *target, std::string(context) + ".textures." + slot,
                            dependencies, warnings);
            if (!result) {
                return result;
            }
        }
    }
    return {};
}

core::Result<void> ApplyVariant(const ImportRequest& request, const assets::JsonValue& root,
                                assets::MaterialAsset& material,
                                std::vector<core::AssetGuid>& dependencies,
                                std::vector<std::string>& warnings) {
    const assets::JsonValue* variants = FindValue(root, "variants");
    const assets::JsonValue* selected = FindValue(*request.settings, "materialVariant");
    if (selected == nullptr) {
        selected = FindValue(*request.settings, "variant");
    }
    auto name = ReadString(selected, "materialVariant");
    if (!name) {
        return std::move(name).TakeError();
    }
    if (name.Value().empty() || name.Value() == "default") {
        return {};
    }
    if (variants == nullptr || !variants->IsObject()) {
        return MakeError(ErrorCode::InvalidArgument,
                         "selected material variant does not exist in the source")
            .WithPath(request.source_path);
    }
    const assets::JsonValue* variant = variants->Find(name.Value());
    if (variant == nullptr || !variant->IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, "material variant not found: " + name.Value())
            .WithPath(request.source_path);
    }
    return ApplyMaterialFields(request, *variant, material, "variants." + name.Value(),
                               dependencies, warnings);
}

class MaterialImporter final : public IAssetImporter {
  public:
    std::string_view Name() const noexcept override { return "material"; }
    std::uint32_t Version() const noexcept override { return 1; }

    bool Supports(std::string_view extension) const noexcept override {
        return extension == ".hbnmaterial";
    }

    core::Result<ImportResult> Import(const ImportRequest& request) const override {
        if (request.project_relative_path.empty()) {
            return MakeError(ErrorCode::InvalidArgument,
                             "material source requires a project-relative path")
                .WithPath(request.source_path);
        }
        if (request.texture_index == nullptr) {
            return MakeError(ErrorCode::Internal, "material importer has no texture index")
                .WithPath(request.source_path);
        }
        std::vector<std::string> stack;
        std::vector<std::string> parentPaths;
        auto root = LoadMaterialJson(request, request.project_relative_path, stack, parentPaths);
        if (!root) {
            return std::move(root).TakeError();
        }

        assets::MaterialAsset material;
        material.name = std::string(core::path::Stem(core::path::FileName(request.source_path)));
        std::vector<core::AssetGuid> dependencies;
        for (const std::string& parentPath : parentPaths) {
            const core::AssetGuid parent =
                MakeSubAssetGuid(MakeSourceGuid(parentPath), "material", "material");
            if (std::find(dependencies.begin(), dependencies.end(), parent) == dependencies.end()) {
                dependencies.push_back(parent);
            }
        }
        std::vector<std::string> warnings;
        auto applied = ApplyMaterialFields(request, root.Value(), material, "material",
                                           dependencies, warnings);
        if (!applied) {
            return std::move(applied).TakeError().WithPath(request.source_path);
        }
        if (request.settings != nullptr) {
            auto variant = ApplyVariant(request, root.Value(), material, dependencies, warnings);
            if (!variant) {
                return std::move(variant).TakeError().WithPath(request.source_path);
            }
        }

        ImportResult result;
        CookedAsset cooked;
        cooked.guid = MakeSubAssetGuid(request.source_guid, "material", "material");
        cooked.local_id = "material";
        cooked.role = "material";
        cooked.dependencies = dependencies;
        cooked.object = std::make_shared<assets::MaterialAsset>(std::move(material));
        result.assets.push_back(std::move(cooked));
        result.dependencies = std::move(dependencies);
        result.warnings = std::move(warnings);
        return result;
    }
};

} // namespace

std::shared_ptr<const IAssetImporter> MakeMaterialImporter() {
    return std::make_shared<MaterialImporter>();
}

} // namespace parcel::import
