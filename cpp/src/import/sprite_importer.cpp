#include "parcel/assets/json.hpp"
#include "parcel/assets/sprite_asset.hpp"
#include "parcel/core/error.hpp"
#include "parcel/core/path.hpp"
#include "parcel/core/platform_file.hpp"
#include "parcel/import/importer.hpp"
#include "parcel/import/meta.hpp"
#include "parcel/import/texture_dedup.hpp"
#include "texture_decode.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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

bool IsValidSpriteId(std::string_view id);

core::Result<std::vector<assets::SpriteBone>> ReadBones(const assets::JsonValue* value,
                                                        std::string_view context) {
    std::vector<assets::SpriteBone> bones;
    if (value == nullptr) {
        return bones;
    }
    if (!value->IsArray()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an array");
    }
    if (value->array_value.size() > assets::kMaxSpriteBones) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " has too many bones");
    }
    std::unordered_map<std::string, std::size_t> ids;
    bones.reserve(value->array_value.size());
    for (std::size_t index = 0; index < value->array_value.size(); ++index) {
        const assets::JsonValue& item = value->array_value[index];
        const std::string itemContext = std::string(context) + "[" + std::to_string(index) + "]";
        if (!item.IsObject()) {
            return MakeError(ErrorCode::InvalidArgument, itemContext + " must be an object");
        }
        const assets::JsonValue* idValue = item.Find("id");
        if (idValue == nullptr || !idValue->IsString() || !IsValidSpriteId(idValue->string_value)) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".id must be a valid identifier");
        }
        if (!ids.emplace(idValue->string_value, index).second) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".id duplicates '" + idValue->string_value + "'");
        }
        assets::SpriteBone bone;
        bone.id = idValue->string_value;
        const assets::JsonValue* nameValue = item.Find("name");
        if (nameValue == nullptr) {
            bone.name = bone.id;
        } else if (!nameValue->IsString() || nameValue->string_value.empty() ||
                   nameValue->string_value.size() > 128U) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".name must be a non-empty string of at most 128 "
                                           "characters");
        } else {
            bone.name = nameValue->string_value;
        }
        const assets::JsonValue* parentValue = item.Find("parent");
        if (parentValue != nullptr) {
            if (!parentValue->IsString() || !IsValidSpriteId(parentValue->string_value)) {
                return MakeError(ErrorCode::InvalidArgument,
                                 itemContext + ".parent must be a valid bone id");
            }
            bone.parent = parentValue->string_value;
        }
        auto position = ReadVec2(item.Find("position"), itemContext + ".position", Vec2{});
        if (!position) {
            return std::move(position).TakeError();
        }
        bone.position = position.Value();
        auto rotation = ReadNumber(item.Find("rotation"), itemContext + ".rotation", 0.0f);
        if (!rotation) {
            return std::move(rotation).TakeError();
        }
        bone.rotation = rotation.Value();
        auto length = ReadNumber(item.Find("length"), itemContext + ".length", 1.0f);
        if (!length) {
            return std::move(length).TakeError();
        }
        if (length.Value() <= 0.0f) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".length must be greater than zero");
        }
        bone.length = length.Value();
        if (bone.parent == bone.id) {
            return MakeError(ErrorCode::InvalidArgument, itemContext + " cannot parent itself");
        }
        bones.push_back(std::move(bone));
    }
    for (std::size_t index = 0; index < bones.size(); ++index) {
        if (!bones[index].parent.empty() && !ids.contains(bones[index].parent)) {
            return MakeError(ErrorCode::InvalidArgument, std::string(context) + "[" +
                                                             std::to_string(index) +
                                                             "] references a missing parent");
        }
        std::string_view parent = bones[index].parent;
        std::size_t steps = 0;
        while (!parent.empty()) {
            if (parent == bones[index].id) {
                return MakeError(ErrorCode::InvalidArgument, std::string(context) + "[" +
                                                                 std::to_string(index) +
                                                                 "] forms a parent cycle");
            }
            const auto found = ids.find(std::string(parent));
            if (found == ids.end()) {
                break;
            }
            parent = bones[found->second].parent;
            if (++steps > bones.size()) {
                return MakeError(ErrorCode::InvalidArgument, std::string(context) + "[" +
                                                                 std::to_string(index) +
                                                                 "] forms a parent cycle");
            }
        }
    }
    return bones;
}

core::Result<assets::SpriteSkin> ReadSkin(const assets::JsonValue* value,
                                          const std::vector<assets::SpriteBone>& bones,
                                          std::string_view context) {
    assets::SpriteSkin skin;
    if (value == nullptr) {
        return skin;
    }
    if (!value->IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an object");
    }
    const assets::JsonValue* columns = value->Find("columns");
    const assets::JsonValue* rows = value->Find("rows");
    if (columns == nullptr || rows == nullptr || !columns->IsNumber() || !rows->IsNumber() ||
        std::floor(columns->number_value) != columns->number_value ||
        std::floor(rows->number_value) != rows->number_value || columns->number_value < 1.0 ||
        columns->number_value > static_cast<double>(assets::kMaxSpriteSkinColumns) ||
        rows->number_value < 1.0 ||
        rows->number_value > static_cast<double>(assets::kMaxSpriteSkinRows)) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " requires integer columns/rows in [1, 16]");
    }
    skin.columns = static_cast<std::uint32_t>(columns->number_value);
    skin.rows = static_cast<std::uint32_t>(rows->number_value);
    const std::uint64_t pointCount =
        static_cast<std::uint64_t>(skin.columns + 1U) * (skin.rows + 1U);
    const assets::JsonValue* weights = value->Find("weights");
    if (weights == nullptr || !weights->IsArray() || weights->array_value.size() != pointCount) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + ".weights must contain exactly " +
                             std::to_string(pointCount) + " control points");
    }
    if (bones.empty()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " requires at least one bone");
    }
    std::unordered_map<std::string, std::uint16_t> boneIndices;
    for (std::size_t index = 0; index < bones.size(); ++index) {
        boneIndices.emplace(bones[index].id, static_cast<std::uint16_t>(index));
    }
    skin.vertices.reserve(weights->array_value.size());
    for (std::size_t point = 0; point < weights->array_value.size(); ++point) {
        const assets::JsonValue& pointValue = weights->array_value[point];
        const std::string pointContext =
            std::string(context) + ".weights[" + std::to_string(point) + "]";
        if (!pointValue.IsArray() || pointValue.array_value.empty() ||
            pointValue.array_value.size() > assets::kMaxSpriteSkinInfluences) {
            return MakeError(ErrorCode::InvalidArgument,
                             pointContext + " must contain 1-4 influences");
        }
        assets::SpriteSkinVertex vertex;
        float total = 0.0f;
        for (const assets::JsonValue& influenceValue : pointValue.array_value) {
            if (!influenceValue.IsObject()) {
                return MakeError(ErrorCode::InvalidArgument,
                                 pointContext + " influence must be an object");
            }
            const assets::JsonValue* boneValue = influenceValue.Find("bone");
            const assets::JsonValue* weightValue = influenceValue.Find("weight");
            if (boneValue == nullptr || !boneValue->IsString() || weightValue == nullptr ||
                !weightValue->IsNumber() || !std::isfinite(weightValue->number_value) ||
                weightValue->number_value <= 0.0) {
                return MakeError(ErrorCode::InvalidArgument,
                                 pointContext + " requires a bone id and positive weight");
            }
            const auto bone = boneIndices.find(boneValue->string_value);
            if (bone == boneIndices.end()) {
                return MakeError(ErrorCode::InvalidArgument, pointContext +
                                                                 " references unknown bone '" +
                                                                 boneValue->string_value + "'");
            }
            if (vertex.count >= assets::kMaxSpriteSkinInfluences) {
                return MakeError(ErrorCode::InvalidArgument,
                                 pointContext + " has too many influences");
            }
            vertex.influences[vertex.count++] = assets::SpriteSkinWeight{
                bone->second, static_cast<float>(weightValue->number_value)};
            total += static_cast<float>(weightValue->number_value);
        }
        if (std::abs(total - 1.0f) > 1.0e-4f) {
            return MakeError(ErrorCode::InvalidArgument, pointContext + " weights must sum to 1");
        }
        skin.vertices.push_back(vertex);
    }
    return skin;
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

core::Result<std::vector<std::vector<Vec2>>> ReadShapePointLists(
    const assets::JsonValue* value, std::string_view context) {
    std::vector<std::vector<Vec2>> shapes;
    if (value == nullptr) {
        return shapes;
    }
    if (!value->IsArray()) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + " must be an array of point arrays");
    }
    if (value->array_value.size() > assets::kMaxSpritePhysicsShapes) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " has too many shapes");
    }
    shapes.reserve(value->array_value.size());
    for (std::size_t index = 0; index < value->array_value.size(); ++index) {
        const std::string shapeContext =
            std::string(context) + "[" + std::to_string(index) + "]";
        auto shape = ReadShapePoints(&value->array_value[index], shapeContext);
        if (!shape) {
            return std::move(shape).TakeError();
        }
        shapes.push_back(std::move(shape).Value());
    }
    return shapes;
}

std::string LowerAscii(std::string_view text);

enum class AtlasMode : std::uint8_t {
    None = 0,
    Single = 1,
    Multi = 2,
};

struct AtlasSettings {
    AtlasMode mode = AtlasMode::None;
    std::uint32_t max_size = 2048;
    std::uint32_t padding = 2;
};

struct SheetEntry {
    std::string id;
    std::string name;
    Vec4 rect;
    Vec2 pivot;
    Vec4 border;
    std::vector<Vec2> outline;
    std::vector<Vec2> physicsShape;
    std::vector<std::vector<Vec2>> physicsShapes;
    std::vector<assets::SpriteBone> bones;
    assets::SpriteSkin skin;
};

struct AtlasPlacement {
    std::size_t entry_index = 0;
    std::uint32_t page_index = 0;
    Vec4 rect{};
};

struct AtlasPagePlan {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<AtlasPlacement> placements;
};

core::Result<AtlasSettings> ReadAtlasSettings(const assets::JsonValue* value,
                                              std::string_view context) {
    AtlasSettings settings;
    if (value == nullptr) {
        return settings;
    }
    if (!value->IsObject()) {
        return MakeError(ErrorCode::InvalidArgument, std::string(context) + " must be an object");
    }
    if (const assets::JsonValue* mode = value->Find("mode"); mode != nullptr) {
        if (!mode->IsString()) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".mode must be 'none', 'single' or 'multi'");
        }
        std::string normalized = LowerAscii(mode->string_value);
        normalized.erase(std::remove_if(normalized.begin(), normalized.end(),
                                        [](char character) {
                                            return character == '-' || character == '_' ||
                                                   std::isspace(
                                                       static_cast<unsigned char>(character)) != 0;
                                        }),
                         normalized.end());
        if (normalized == "none" || normalized.empty()) {
            settings.mode = AtlasMode::None;
        } else if (normalized == "single") {
            settings.mode = AtlasMode::Single;
        } else if (normalized == "multi" || normalized == "multiple") {
            settings.mode = AtlasMode::Multi;
        } else {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".mode must be 'none', 'single' or 'multi'");
        }
    }
    if (const assets::JsonValue* max_size = value->Find("maxSize"); max_size != nullptr) {
        if (!max_size->IsNumber() || !std::isfinite(max_size->number_value) ||
            std::floor(max_size->number_value) != max_size->number_value ||
            max_size->number_value < 16.0 || max_size->number_value > 16384.0) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) +
                                 ".maxSize must be an integer between 16 and 16384");
        }
        settings.max_size = static_cast<std::uint32_t>(max_size->number_value);
    }
    if (const assets::JsonValue* padding = value->Find("padding"); padding != nullptr) {
        if (!padding->IsNumber() || !std::isfinite(padding->number_value) ||
            std::floor(padding->number_value) != padding->number_value ||
            padding->number_value < 0.0 || padding->number_value > 64.0) {
            return MakeError(ErrorCode::InvalidArgument,
                             std::string(context) + ".padding must be an integer between 0 and 64");
        }
        settings.padding = static_cast<std::uint32_t>(padding->number_value);
    }
    if (settings.padding * 2U >= settings.max_size) {
        return MakeError(ErrorCode::InvalidArgument,
                         std::string(context) + ".padding must be smaller than half maxSize");
    }
    return settings;
}

core::Result<std::vector<AtlasPagePlan>> PackAtlasPages(const std::vector<SheetEntry>& entries,
                                                        const AtlasSettings& settings) {
    std::vector<AtlasPagePlan> pages;
    if (settings.mode == AtlasMode::None) {
        return pages;
    }

    struct Item {
        std::size_t entry_index = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };
    std::vector<Item> items;
    items.reserve(entries.size());
    const std::uint32_t available = settings.max_size - settings.padding * 2U;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const Vec4& rect = entries[index].rect;
        const auto integral = [](float value) {
            return std::isfinite(value) && std::floor(value) == value;
        };
        if (!integral(rect.x) || !integral(rect.y) || !integral(rect.z) || !integral(rect.w)) {
            return MakeError(ErrorCode::InvalidArgument, "atlas sprite '" + entries[index].id +
                                                             "' rect must use integer pixels");
        }
        if (rect.z > static_cast<float>(available) || rect.w > static_cast<float>(available)) {
            return MakeError(ErrorCode::InvalidArgument, "atlas sprite '" + entries[index].id +
                                                             "' does not fit in the atlas page");
        }
        const auto width = static_cast<std::uint32_t>(rect.z);
        const auto height = static_cast<std::uint32_t>(rect.w);
        if (width == 0 || height == 0) {
            return MakeError(ErrorCode::InvalidArgument,
                             "atlas sprite '" + entries[index].id + "' has an empty rect");
        }
        items.push_back(Item{index, width, height});
    }
    std::sort(items.begin(), items.end(), [&](const Item& left, const Item& right) {
        if (left.height != right.height) {
            return left.height > right.height;
        }
        if (left.width != right.width) {
            return left.width > right.width;
        }
        return entries[left.entry_index].id < entries[right.entry_index].id;
    });

    AtlasPagePlan page;
    page.width = settings.max_size;
    std::uint32_t cursor_x = settings.padding;
    std::uint32_t cursor_y = settings.padding;
    std::uint32_t shelf_height = 0;
    bool has_entry = false;
    const auto finish_page = [&]() {
        if (!has_entry) {
            return;
        }
        page.height = std::min(settings.max_size, cursor_y + shelf_height + settings.padding);
        pages.push_back(std::move(page));
        page = {};
        page.width = settings.max_size;
        cursor_x = settings.padding;
        cursor_y = settings.padding;
        shelf_height = 0;
        has_entry = false;
    };

    for (const Item& item : items) {
        std::uint32_t next_x = cursor_x;
        std::uint32_t next_y = cursor_y;
        bool new_shelf = false;
        if (has_entry && cursor_x + item.width + settings.padding > settings.max_size) {
            next_x = settings.padding;
            next_y = cursor_y + shelf_height + settings.padding;
            new_shelf = true;
        }
        if (next_y + item.height + settings.padding > settings.max_size) {
            if (settings.mode == AtlasMode::Single) {
                return MakeError(ErrorCode::InvalidArgument,
                                 "atlas.mode is single but the sprites require multiple pages");
            }
            finish_page();
            next_x = settings.padding;
            next_y = settings.padding;
            new_shelf = true;
        }
        const std::uint32_t page_index = static_cast<std::uint32_t>(pages.size());
        page.placements.push_back(
            AtlasPlacement{item.entry_index, page_index,
                           Vec4{static_cast<float>(next_x), static_cast<float>(next_y),
                                static_cast<float>(item.width), static_cast<float>(item.height)}});
        has_entry = true;
        cursor_x = next_x + item.width + settings.padding;
        cursor_y = next_y;
        shelf_height = new_shelf ? item.height : std::max(shelf_height, item.height);
    }
    finish_page();
    return pages;
}

bool BuildRgba8Mips(assets::TextureAsset& texture, std::uint32_t width, std::uint32_t height,
                    std::vector<std::byte> pixels, std::string* error) {
    if (width == 0 || height == 0 ||
        pixels.size() != static_cast<std::size_t>(width) * height * 4U) {
        if (error != nullptr) {
            *error = "atlas page pixel buffer is invalid";
        }
        return false;
    }
    assets::TextureMip base;
    base.width = width;
    base.height = height;
    base.row_pitch = width * 4U;
    base.data = std::move(pixels);
    texture.mips.push_back(std::move(base));
    while (width > 1 || height > 1) {
        const std::uint32_t next_width = std::max(1U, width / 2U);
        const std::uint32_t next_height = std::max(1U, height / 2U);
        const assets::TextureMip& previous = texture.mips.back();
        assets::TextureMip next;
        next.width = next_width;
        next.height = next_height;
        next.row_pitch = next_width * 4U;
        next.data.resize(static_cast<std::size_t>(next_width) * next_height * 4U);
        for (std::uint32_t y = 0; y < next_height; ++y) {
            for (std::uint32_t x = 0; x < next_width; ++x) {
                std::uint32_t sum[4] = {0, 0, 0, 0};
                for (std::uint32_t dy = 0; dy < 2; ++dy) {
                    for (std::uint32_t dx = 0; dx < 2; ++dx) {
                        const std::uint32_t source_x = std::min(width - 1U, x * 2U + dx);
                        const std::uint32_t source_y = std::min(height - 1U, y * 2U + dy);
                        const std::size_t offset =
                            static_cast<std::size_t>(source_y) * previous.row_pitch +
                            static_cast<std::size_t>(source_x) * 4U;
                        for (std::size_t channel = 0; channel < 4U; ++channel) {
                            sum[channel] +=
                                std::to_integer<std::uint8_t>(previous.data[offset + channel]);
                        }
                    }
                }
                const std::size_t offset =
                    static_cast<std::size_t>(y) * next.row_pitch + static_cast<std::size_t>(x) * 4U;
                for (std::size_t channel = 0; channel < 4U; ++channel) {
                    next.data[offset + channel] = static_cast<std::byte>((sum[channel] + 2U) / 4U);
                }
            }
        }
        texture.mips.push_back(std::move(next));
        width = next_width;
        height = next_height;
    }
    texture.mip_count = static_cast<std::uint32_t>(texture.mips.size());
    return true;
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
        if (std::any_of(
                name->string_value.begin(), name->string_value.end(),
                [](unsigned char character) { return character < 0x20U || character == 0x7fU; })) {
            return MakeError(ErrorCode::InvalidArgument,
                             itemContext + ".name must not contain control characters");
        }
        if (name->string_value == "_MainTex") {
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
            return MakeError(ErrorCode::NotFound,
                             itemContext +
                                 ".texture must be imported from a texture source in the package")
                .WithPath(std::string(texture->string_value));
        }
        textures.push_back(
            assets::SpriteSecondaryTexture{name->string_value, canonical->asset_guid});
    }
    return textures;
}

class SpriteImporter final : public IAssetImporter {
  public:
    std::string_view Name() const noexcept override { return "sprite"; }
    std::uint32_t Version() const noexcept override { return 4; }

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
        auto physicsShapes =
            ReadShapePointLists(root.Find("physicsShapes"), "sprite 'physicsShapes'");
        if (!physicsShapes) {
            return std::move(physicsShapes).TakeError().WithPath(request.source_path);
        }
        sprite.physics_shapes = std::move(physicsShapes).Value();
        if (sprite.physics_shape.empty() && !sprite.physics_shapes.empty()) {
            sprite.physics_shape = sprite.physics_shapes.front();
        }
        auto secondary = ReadSecondaryTextures(root.Find("secondaryTextures"), request, "sprite");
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
    std::uint32_t Version() const noexcept override { return 6; }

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
        auto atlas = ReadAtlasSettings(root.Find("atlas"), "spritesheet 'atlas'");
        if (!atlas) {
            return std::move(atlas).TakeError().WithPath(request.source_path);
        }
        const AtlasSettings atlasSettings = atlas.Value();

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
            auto physicsShapes =
                ReadShapePointLists(value.Find("physicsShapes"), context + ".physicsShapes");
            if (!physicsShapes) {
                return std::move(physicsShapes).TakeError().WithPath(request.source_path);
            }
            if (physicsShape.Value().empty() && !physicsShapes.Value().empty()) {
                physicsShape.Value() = physicsShapes.Value().front();
            }

            auto bones = ReadBones(value.Find("bones"), context + ".bones");
            if (!bones) {
                return std::move(bones).TakeError().WithPath(request.source_path);
            }
            auto skin = ReadSkin(value.Find("skin"), bones.Value(), context + ".skin");
            if (!skin) {
                return std::move(skin).TakeError().WithPath(request.source_path);
            }

            SheetEntry entry{id_value->string_value,
                             name.Value(),
                             pixel_rect,
                             resolved_pivot,
                             pixel_border,
                             std::move(outline).Value(),
                             std::move(physicsShape).Value(),
                             std::move(physicsShapes).Value(),
                             std::move(bones).Value(),
                             std::move(skin).Value()};
            entries.push_back(std::move(entry));
        }

        auto pages = PackAtlasPages(entries, atlasSettings);
        if (!pages) {
            return std::move(pages).TakeError().WithPath(request.source_path);
        }
        std::vector<AtlasPagePlan> pagePlans = std::move(pages).Value();
        std::vector<core::AssetGuid> pageGuids(pagePlans.size());
        std::vector<std::shared_ptr<assets::TextureAsset>> pageTextures;
        if (!pagePlans.empty()) {
            const assets::JsonValue emptySettings;
            auto decoded = DecodeTextureAsset(std::span<const std::byte>(texture_bytes.Value()),
                                              emptySettings, canonical->relative_path);
            if (!decoded) {
                return std::move(decoded).TakeError().WithPath(request.source_path);
            }
            const std::shared_ptr<assets::TextureAsset> sourceTexture = std::move(decoded).Value();
            if (sourceTexture == nullptr || sourceTexture->mips.empty() ||
                sourceTexture->format != assets::TextureFormat::RGBA8) {
                return MakeError(ErrorCode::Unsupported,
                                 "atlas cook requires an RGBA8 LDR source texture")
                    .WithPath(request.source_path);
            }
            const assets::TextureMip& sourceMip = sourceTexture->mips.front();
            constexpr std::uint64_t kMaxAtlasPagePixels = 64ull * 1024ull * 1024ull;
            pageTextures.reserve(pagePlans.size());
            for (std::size_t pageIndex = 0; pageIndex < pagePlans.size(); ++pageIndex) {
                const AtlasPagePlan& plan = pagePlans[pageIndex];
                if (plan.width == 0 || plan.height == 0 ||
                    static_cast<std::uint64_t>(plan.width) * plan.height > kMaxAtlasPagePixels) {
                    return MakeError(ErrorCode::InvalidArgument,
                                     "atlas page dimensions exceed the cook limit")
                        .WithPath(request.source_path);
                }
                auto pageTexture = std::make_shared<assets::TextureAsset>();
                pageTexture->format = assets::TextureFormat::RGBA8;
                pageTexture->sRGB = sourceTexture->sRGB;
                std::vector<std::byte> pixels(
                    static_cast<std::size_t>(plan.width) * plan.height * 4U, std::byte{0});
                for (const AtlasPlacement& placement : plan.placements) {
                    const SheetEntry& entry = entries[placement.entry_index];
                    const auto sourceX = static_cast<std::uint32_t>(entry.rect.x);
                    const auto sourceY = static_cast<std::uint32_t>(entry.rect.y);
                    const auto width = static_cast<std::uint32_t>(entry.rect.z);
                    const auto height = static_cast<std::uint32_t>(entry.rect.w);
                    if (sourceX + width > sourceMip.width || sourceY + height > sourceMip.height) {
                        return MakeError(ErrorCode::InvalidArgument,
                                         "atlas sprite rect is outside the texture bounds")
                            .WithPath(request.source_path);
                    }
                    const auto destinationX = static_cast<std::uint32_t>(placement.rect.x);
                    const auto destinationY = static_cast<std::uint32_t>(placement.rect.y);
                    for (std::uint32_t row = 0; row < height; ++row) {
                        const std::byte* sourceRow =
                            sourceMip.data.data() +
                            static_cast<std::size_t>(sourceY + row) * sourceMip.row_pitch +
                            static_cast<std::size_t>(sourceX) * 4U;
                        std::byte* destinationRow =
                            pixels.data() +
                            static_cast<std::size_t>(destinationY + row) * plan.width * 4U +
                            static_cast<std::size_t>(destinationX) * 4U;
                        std::memcpy(destinationRow, sourceRow,
                                    static_cast<std::size_t>(width) * 4U);
                    }
                }
                std::string mipError;
                if (!BuildRgba8Mips(*pageTexture, plan.width, plan.height, std::move(pixels),
                                    &mipError)) {
                    return MakeError(ErrorCode::Internal, mipError).WithPath(request.source_path);
                }
                pageTextures.push_back(std::move(pageTexture));
                pageGuids[pageIndex] = MakeSubAssetGuid(request.source_guid, "atlas",
                                                        "atlas_page:" + std::to_string(pageIndex));
            }
        }

        ImportResult result;
        result.assets.reserve(entries.size() + pagePlans.size());
        std::vector<core::AssetGuid> atlasDependencies;
        for (const core::AssetGuid& pageGuid : pageGuids) {
            if (!pageGuid.IsZero()) {
                atlasDependencies.push_back(pageGuid);
            }
        }
        for (const assets::SpriteSecondaryTexture& texture : secondaryTextures) {
            if (std::find(atlasDependencies.begin(), atlasDependencies.end(), texture.texture) ==
                atlasDependencies.end()) {
                atlasDependencies.push_back(texture.texture);
            }
        }

        std::vector<const AtlasPlacement*> placementByEntry(entries.size(), nullptr);
        for (const AtlasPagePlan& plan : pagePlans) {
            for (const AtlasPlacement& placement : plan.placements) {
                if (placement.entry_index < placementByEntry.size()) {
                    placementByEntry[placement.entry_index] = &placement;
                }
            }
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            const SheetEntry& entry = entries[index];
            const AtlasPlacement* placement = placementByEntry[index];
            const bool cookedAtlas = placement != nullptr;

            assets::SpriteAsset sprite;
            sprite.name = entry.name;
            sprite.texture = cookedAtlas ? pageGuids[placement->page_index] : canonical->asset_guid;
            sprite.rect = cookedAtlas ? placement->rect : entry.rect;
            sprite.pivot = entry.pivot;
            sprite.pixels_per_unit = pixels_per_unit.Value();
            sprite.border = entry.border;
            sprite.outline = entry.outline;
            sprite.physics_shape = entry.physicsShape;
            sprite.physics_shapes = entry.physicsShapes;
            sprite.secondary_textures = secondaryTextures;
            sprite.bones = entry.bones;
            sprite.skin = entry.skin;
            if (cookedAtlas) {
                sprite.source_texture = canonical->asset_guid;
                sprite.source_rect = entry.rect;
                sprite.atlas_page = placement->page_index;
            }

            std::vector<core::AssetGuid> spriteDependencies;
            spriteDependencies.push_back(sprite.texture);
            for (const assets::SpriteSecondaryTexture& texture : secondaryTextures) {
                if (std::find(spriteDependencies.begin(), spriteDependencies.end(),
                              texture.texture) == spriteDependencies.end()) {
                    spriteDependencies.push_back(texture.texture);
                }
            }

            CookedAsset cooked;
            cooked.local_id = entry.id;
            cooked.role = "spritesheet";
            cooked.object = std::make_shared<assets::SpriteAsset>(std::move(sprite));
            cooked.dependencies = std::move(spriteDependencies);
            result.assets.push_back(std::move(cooked));
        }

        for (std::size_t pageIndex = 0; pageIndex < pagePlans.size(); ++pageIndex) {
            CookedAsset cooked;
            cooked.guid = pageGuids[pageIndex];
            cooked.local_id = "atlas:page:" + std::to_string(pageIndex);
            cooked.role = "atlas";
            cooked.object = std::move(pageTextures[pageIndex]);
            result.assets.push_back(std::move(cooked));
        }

        if (pagePlans.empty()) {
            result.dependencies.push_back(canonical->asset_guid);
        }
        for (const core::AssetGuid& dependency : atlasDependencies) {
            if (!dependency.IsZero() &&
                std::find(result.dependencies.begin(), result.dependencies.end(), dependency) ==
                    result.dependencies.end()) {
                result.dependencies.push_back(dependency);
            }
        }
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
