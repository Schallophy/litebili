#include "font_catalog.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <utility>

namespace {

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool containsAny(const std::string& text, std::initializer_list<const char*> needles)
{
    for (const char* needle : needles) {
        if (text.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

int faceScore(const FontFaceInfo& face, bool for_bold)
{
    const std::string family = lowerAscii(face.family);
    const std::string style = lowerAscii(face.style);
    if (containsAny(style, {"italic", "oblique"}))
        return -1000;

    int score = 0;
    if (containsAny(style, {"semibold", "demi bold", "demibold"}))
        score += for_bold ? 9 : 1;
    if (style.find("bold") != std::string::npos)
        score += for_bold ? 8 : 1;
    if (containsAny(style, {"heavy", "black"}))
        score += for_bold ? 7 : 0;
    if (style.find("medium") != std::string::npos)
        score += 3;
    if (containsAny(style, {"regular", "normal", "book", "roman"}))
        score += for_bold ? 2 : 9;
    if (style.find("w6") != std::string::npos)
        score += for_bold ? 8 : 0;
    if (style.find("w3") != std::string::npos)
        score += for_bold ? 0 : 8;
    if (containsAny(style, {"light", "thin", "ultralight"}))
        score += for_bold ? -1 : 1;

    if (containsAny(family, {" sc", "sc ", "hans", "cn", "简体", "简"}) || family.rfind("sc", 0) == 0)
        score += 3;
    if (containsAny(family, {" hk", " tc", " mo", "traditional", "繁"}) || family.rfind("hk", 0) == 0
        || family.rfind("tc", 0) == 0 || family.rfind("mo", 0) == 0)
        score -= 4;
    return score;
}

} // namespace

int preferredFontFaceIndex(const FontFileInfo& info, bool for_bold)
{
    if (info.faces.empty())
        return -1;
    int best_index = info.faces.front().index;
    int best_score = -10000;
    for (const FontFaceInfo& face : info.faces) {
        const int score = faceScore(face, for_bold);
        if (score > best_score) {
            best_score = score;
            best_index = face.index;
        }
    }
    return best_index;
}

std::vector<FontFamilyInfo> listFontFamilies(const FontFileInfo& info)
{
    std::vector<FontFamilyInfo> families;
    for (const FontFaceInfo& face : info.faces) {
        auto it = std::find_if(families.begin(), families.end(), [&](const FontFamilyInfo& family) {
            return family.name == face.family;
        });
        if (it == families.end()) {
            FontFamilyInfo family;
            family.name = face.family;
            family.faces.push_back(face);
            families.push_back(std::move(family));
        } else {
            it->faces.push_back(face);
        }
    }
    return families;
}

namespace {

const FontFaceInfo* bestFaceInFamily(const FontFamilyInfo& family, bool for_bold)
{
    const FontFaceInfo* best = nullptr;
    int best_score = -10000;
    for (const FontFaceInfo& face : family.faces) {
        const int score = faceScore(face, for_bold);
        if (score > best_score) {
            best_score = score;
            best = &face;
        }
    }
    return best;
}

} // namespace

ResolvedFont resolveFontFamily(const FontFileInfo& info, const std::string& preferred_family)
{
    ResolvedFont result;
    const std::vector<FontFamilyInfo> families = listFontFamilies(info);
    if (families.empty())
        return result;

    const FontFamilyInfo* chosen = nullptr;
    if (!preferred_family.empty()) {
        const auto it = std::find_if(families.begin(), families.end(), [&](const FontFamilyInfo& family) {
            return family.name == preferred_family;
        });
        if (it != families.end())
            chosen = &*it;
    }
    if (!chosen) {
        const int preferred_face = preferredFontFaceIndex(info, false);
        for (const FontFamilyInfo& family : families) {
            const bool contains = std::any_of(family.faces.begin(), family.faces.end(), [&](const FontFaceInfo& face) {
                return face.index == preferred_face;
            });
            if (contains) {
                chosen = &family;
                break;
            }
        }
    }
    if (!chosen)
        chosen = &families.front();

    const FontFaceInfo* regular = bestFaceInFamily(*chosen, false);
    const FontFaceInfo* bold = bestFaceInFamily(*chosen, true);
    if (!regular)
        return result;

    result.valid = true;
    result.family = chosen->name;
    result.regular_face = regular->index;
    result.regular_style = regular->style;

    if (bold && bold->index != regular->index) {
        result.bold_face = bold->index;
        result.bold_style = bold->style;
        return result;
    }

    // 家族只有一个字重（或只有斜体变体）时，使用 FreeType 合成粗体。
    const std::string regular_style = lowerAscii(regular->style);
    const bool already_bold = containsAny(regular_style, {"bold", "heavy", "black", "semibold", "demi", "w6"});
    result.bold_face = -1;
    result.synthetic_bold = !already_bold;
    result.bold_style = already_bold ? regular->style : "合成粗体";
    return result;
}

FontFileInfo inspectFontFile(const std::string& path, size_t max_faces)
{
    FontFileInfo info;
    info.path = path;

    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0) {
        info.error = "FreeType 初始化失败";
        return info;
    }

    auto finish = [&] {
        if (library) {
            FT_Done_FreeType(library);
            library = nullptr;
        }
    };

    FT_Face probe = nullptr;
    if (path.empty() || FT_New_Face(library, path.c_str(), 0, &probe) != 0) {
        info.error = "无法读取字体文件";
        finish();
        return info;
    }
    const long face_count = probe->num_faces;
    FT_Done_Face(probe);
    if (face_count <= 0) {
        info.error = "字体文件里没有可用字重";
        finish();
        return info;
    }

    const long limit = static_cast<long>(std::min<size_t>(max_faces, static_cast<size_t>(face_count)));
    for (long index = 0; index < limit; ++index) {
        FT_Face face = nullptr;
        if (FT_New_Face(library, path.c_str(), index, &face) != 0)
            continue;
        if (FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
            FontFaceInfo entry;
            entry.index = static_cast<int>(index);
            entry.family = face->family_name ? face->family_name : "未命名字体";
            entry.style = face->style_name ? face->style_name : "";
            info.faces.push_back(std::move(entry));
        }
        FT_Done_Face(face);
    }
    if (info.faces.empty())
        info.error = "字体不包含可用的 Unicode 字形";

    finish();
    return info;
}

bool fontFaceSupportsChineseUI(const std::string& path, int face_index)
{
    if (path.empty() || face_index < 0)
        return false;
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0)
        return false;
    FT_Face face = nullptr;
    bool supported = false;
    if (FT_New_Face(library, path.c_str(), static_cast<FT_Long>(face_index), &face) == 0) {
        if (FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
            // 常用简体字覆盖检查：能同时提供这些字形，才让它负责整套中文界面的行高与字面。
            static constexpr FT_ULong kRequired[] = {
                0x4E2D, // 中
                0x6587, // 文
                0x5B57, // 字
                0x4F53, // 体
                0x8BBE, // 设
                0x7F6E, // 置
                0x9996, // 首
                0x9875, // 页
                0x70ED, // 热
                0x95E8, // 门
                0x8D26, // 账
                0x53F7, // 号
                0x767B, // 登
                0x5F55, // 录
            };
            supported = true;
            for (FT_ULong codepoint : kRequired) {
                if (FT_Get_Char_Index(face, codepoint) == 0) {
                    supported = false;
                    break;
                }
            }
        }
        FT_Done_Face(face);
    }
    FT_Done_FreeType(library);
    return supported;
}

std::string fontFaceDisplayLabel(const FontFileInfo& info, int face_index, const std::string& fallback)
{
    const auto it = std::find_if(info.faces.begin(), info.faces.end(), [&](const FontFaceInfo& face) {
        return face.index == face_index;
    });
    if (it == info.faces.end())
        return fallback;
    if (it->style.empty())
        return it->family;
    return it->family + " " + it->style;
}
