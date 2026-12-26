#include "ui_kit.h"
#include "accessibility.h"
#include "font_catalog.h"
#include "font_metrics.h"
#include "imgui_freetype.h"
#include "imgui_internal.h"
#include "platform.h"
#include "tooltip.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <cstdint>
#include <cstring>
#include <unistd.h>

namespace ui {

namespace {

// FreeType 默认把每个字体自己的 ascender 当作基线位置，所以换字体时同一段文字会上下跳。
// 这里只包一层 FontBakedInit：仍由 FreeType 创建和栅格化字体，但在加载任何字形前，
// 把正文源的纵向度量改成统一的 0.8em / 0.2em。合并进同一 ImFont 的 CJK 兜底和符号
// 源沿用主字体的 baked->Ascent，自然一起落在同一基线上。
bool normalizedFontBakedInit(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void* loader_data)
{
    const ImFontLoader* base = ImGuiFreeType::GetFontLoader();
    if (!base->FontBakedInit || !base->FontBakedInit(atlas, src, baked, loader_data))
        return false;
    if (!src->MergeMode) {
        const float density = std::max(1.0f, src->RasterizerDensity * baked->RasterizerDensity);
        baked->Ascent = font_metrics::ascent(baked->Size, density);
        baked->Descent = font_metrics::descent(baked->Size, density);
    }
    return true;
}

const ImFontLoader* normalizedTextFontLoader()
{
    static const ImFontLoader loader = [] {
        ImFontLoader copy = *ImGuiFreeType::GetFontLoader();
        copy.Name = "FreeType (normalized vertical metrics)";
        copy.FontBakedInit = &normalizedFontBakedInit;
        return copy;
    }();
    return &loader;
}

struct Codepoint {
    uint32_t value = 0;
    size_t offset = 0;
    size_t length = 0;
};

size_t decodeOne(std::string_view text, size_t offset, uint32_t& cp)
{
    const auto b0 = static_cast<unsigned char>(text[offset]);
    if (b0 < 0x80) {
        cp = b0;
        return 1;
    }
    auto continuation = [&](size_t index) {
        return index < text.size() && (static_cast<unsigned char>(text[index]) & 0xC0) == 0x80;
    };
    if ((b0 & 0xE0) == 0xC0 && continuation(offset + 1)) {
        cp = ((b0 & 0x1F) << 6) | (static_cast<unsigned char>(text[offset + 1]) & 0x3F);
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && continuation(offset + 1) && continuation(offset + 2)) {
        cp = ((b0 & 0x0F) << 12) | ((static_cast<unsigned char>(text[offset + 1]) & 0x3F) << 6)
            | (static_cast<unsigned char>(text[offset + 2]) & 0x3F);
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && continuation(offset + 1) && continuation(offset + 2)
        && continuation(offset + 3)) {
        cp = ((b0 & 0x07) << 18) | ((static_cast<unsigned char>(text[offset + 1]) & 0x3F) << 12)
            | ((static_cast<unsigned char>(text[offset + 2]) & 0x3F) << 6)
            | (static_cast<unsigned char>(text[offset + 3]) & 0x3F);
        return 4;
    }
    cp = b0;
    return 1;
}

std::string trimRightSpaces(std::string value)
{
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\n'))
        value.pop_back();
    return value;
}

bool isWhitespace(uint32_t cp)
{
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x3000;
}

bool isWordCodepoint(uint32_t cp)
{
    return cp < 0x2E80 && !isWhitespace(cp);
}

bool isClosingPunctuation(uint32_t cp)
{
    switch (cp) {
    case 0xFF0C: // ，
    case 0x3002: // 。
    case 0xFF01: // ！
    case 0xFF1F: // ？
    case 0x3001: // 、
    case 0xFF1B: // ；
    case 0xFF1A: // ：
    case 0xFF09: // ）
    case 0x300D: // 」
    case 0x300F: // 』
    case 0x3011: // 】
    case 0x2026: // …
    case ',':
    case '.':
    case '!':
    case '?':
    case ';':
    case ':':
    case ')':
    case ']':
    case '}':
        return true;
    default:
        return false;
    }
}

struct Token {
    std::string text;
    bool whitespace = false;
    bool closing_punctuation = false;
};

std::vector<Token> tokenize(const std::string& text)
{
    std::vector<Token> tokens;
    std::string word;
    auto flushWord = [&] {
        if (word.empty())
            return;
        Token token;
        token.text = std::move(word);
        token.closing_punctuation = token.text.size() == 1
            && isClosingPunctuation(static_cast<unsigned char>(token.text.front()));
        tokens.push_back(std::move(token));
        word.clear();
    };

    size_t offset = 0;
    while (offset < text.size()) {
        uint32_t cp = 0;
        const size_t length = decodeOne(text, offset, cp);
        if (isWordCodepoint(cp)) {
            word.append(text, offset, length);
        } else {
            flushWord();
            Token token;
            token.text = text.substr(offset, length);
            token.whitespace = isWhitespace(cp);
            token.closing_punctuation = isClosingPunctuation(cp);
            tokens.push_back(std::move(token));
        }
        offset += length;
    }
    flushWord();
    return tokens;
}

} // namespace

std::shared_ptr<const FontFile> FontFile::open(const std::string& path)
{
    if (path.empty())
        return nullptr;
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0)
        return nullptr;
    struct stat info {};
    if (::fstat(fd, &info) != 0 || info.st_size <= 0) {
        ::close(fd);
        return nullptr;
    }
    void* mapping = ::mmap(nullptr, static_cast<size_t>(info.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (mapping == MAP_FAILED)
        return nullptr;
    std::shared_ptr<FontFile> file(new FontFile());
    file->data_ = static_cast<const unsigned char*>(mapping);
    file->size_ = static_cast<size_t>(info.st_size);
    file->mapping_ = mapping;
    file->mapping_size_ = file->size_;
    return file;
}

FontFile::~FontFile()
{
    if (mapping_ && mapping_ != MAP_FAILED)
        ::munmap(mapping_, mapping_size_);
}

Fonts loadFonts(const FontPreferences& preferences)
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->ClearFonts();

    const std::string pingfang_path = platform::pingFangFontPath();
    const char* hiragino_path = "/System/Library/Fonts/Hiragino Sans GB.ttc";
    const bool has_pingfang = !pingfang_path.empty() && ::access(pingfang_path.c_str(), R_OK) == 0;
    const bool has_hiragino = ::access(hiragino_path, R_OK) == 0;

    std::unordered_map<std::string, std::shared_ptr<const FontFile>> opened_files;
    auto openFontFile = [&](const std::string& path) -> std::shared_ptr<const FontFile> {
        if (path.empty())
            return nullptr;
        const auto it = opened_files.find(path);
        if (it != opened_files.end())
            return it->second;
        std::shared_ptr<const FontFile> file = FontFile::open(path);
        if (file)
            opened_files.emplace(path, file);
        return file;
    };

    auto makeConfig = [](int face, bool synthetic_bold, bool normalize_metrics = true) {
        ImFontConfig config;
        config.FontNo = static_cast<ImU32>(std::max(face, 0));
        config.FontDataOwnedByAtlas = false;
        if (synthetic_bold)
            config.FontLoaderFlags |= ImGuiFreeTypeLoaderFlags_Bold;
        if (normalize_metrics)
            config.FontLoader = normalizedTextFontLoader();
        return config;
    };

    auto addFace = [&](const std::string& path, int face, bool synthetic_bold) -> ImFont* {
        const std::shared_ptr<const FontFile> file = openFontFile(path);
        if (!file)
            return nullptr;
        ImFontConfig config = makeConfig(face, synthetic_bold);
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(file->data()),
                                              static_cast<int>(file->size()), 16.0f, &config);
    };

    // 合并到当前正在构建的字体：只补缺失字形，不覆盖主字体已有的字符。
    auto mergeFace = [&](const std::string& path, int face) {
        const std::shared_ptr<const FontFile> fallback = openFontFile(path);
        if (!fallback)
            return;
        ImFontConfig merge = makeConfig(face, false);
        merge.MergeMode = true;
        io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fallback->data()),
                                       static_cast<int>(fallback->size()), 16.0f, &merge);
    };

    // 快捷键键帽里的 ⌘ / ⌥ 等符号不在中文字体里，由 Apple Symbols 补齐。
    const char* symbols_path = "/System/Library/Fonts/Apple Symbols.ttf";
    const bool has_symbols = ::access(symbols_path, R_OK) == 0;
    auto mergeSymbols = [&](const std::string& base_path) {
        if (has_symbols && base_path != symbols_path)
            mergeFace(symbols_path, 0);
    };

    auto addCustomFace = [&](const std::string& path, int face, const std::string& fallback_path,
                             int fallback_face, bool synthetic_bold) -> ImFont* {
        ImFont* font = addFace(path, face, synthetic_bold);
        if (!font)
            return nullptr;
        // 自定义字体缺少的中文字形由系统字体补齐；同一张 face 不重复合并。
        if (!(fallback_path == path && fallback_face == face))
            mergeFace(fallback_path, fallback_face);
        mergeSymbols(path);
        return font;
    };

    std::string default_regular_path;
    std::string default_bold_path;
    int default_regular_face = 0;
    int default_bold_face = 0;

    auto loadDefault = [&](int pingfang_face, int hiragino_face, std::string& used_path,
                           int& used_face) -> ImFont* {
        if (has_pingfang) {
            if (ImFont* font = addFace(pingfang_path, pingfang_face, false)) {
                used_path = pingfang_path;
                used_face = pingfang_face;
                mergeSymbols(pingfang_path);
                return font;
            }
        }
        if (has_hiragino) {
            if (ImFont* font = addFace(hiragino_path, hiragino_face, false)) {
                used_path = hiragino_path;
                used_face = hiragino_face;
                mergeSymbols(hiragino_path);
                return font;
            }
        }
        return nullptr;
    };

    ImFont* default_regular = loadDefault(3, 0, default_regular_path, default_regular_face);
    ImFont* default_bold = loadDefault(11, 2, default_bold_path, default_bold_face);
    if (!default_regular) {
        default_regular = io.Fonts->AddFontDefaultVector();
        mergeSymbols("");
    }
    if (!default_bold)
        default_bold = default_regular;

    // 界面图标独立于正文：随包的 Lucide 字体作为额外 ImFont 加载，自定义正文字体不会影响图标。
    ImFont* icon_font = nullptr;
    {
        const std::string icon_path = platform::resourcePath("lucide.woff2");
        const std::shared_ptr<const FontFile> icon_file = openFontFile(icon_path);
        if (icon_file) {
            // 图标按自身字形框居中，不参与正文的基线归一化。
            ImFontConfig config = makeConfig(0, false, false);
            icon_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(icon_file->data()),
                                                       static_cast<int>(icon_file->size()), 16.0f, &config);
        }
    }

    auto filenameOf = [](const std::string& path) {
        const size_t slash = path.find_last_of('/');
        const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
        return name.empty() ? path : name;
    };
    auto labelFor = [&](const std::string& path, int face, const std::string& fallback) {
        if (path.empty())
            return fallback;
        const FontFileInfo info = inspectFontFile(path, 128);
        return fontFaceDisplayLabel(info, face, info.error.empty() ? fallback : filenameOf(path));
    };
    auto familyFor = [&](const std::string& path, int face, const std::string& fallback) {
        if (path.empty())
            return fallback;
        const FontFileInfo info = inspectFontFile(path, 128);
        for (const FontFaceInfo& item : info.faces) {
            if (item.index == face && !item.family.empty())
                return item.family;
        }
        return fallback;
    };

    // 自定义字体缺失字形时的中文兜底。
    const std::string cjk_fallback_path = has_pingfang ? pingfang_path
        : (has_hiragino ? std::string(hiragino_path) : std::string());
    const int cjk_fallback_regular_face = has_pingfang ? 3 : 0;
    const int cjk_fallback_bold_face = has_pingfang ? 11 : 2;

    Fonts fonts;
    fonts.icons = icon_font;
    bool custom_ok = false;
    bool custom_failed = false;
    bool custom_unsupported = false;

    if (preferences.hasCustom()) {
        const FontFileInfo info = inspectFontFile(preferences.path, 128);
        const ResolvedFont resolved = info.error.empty()
            ? resolveFontFamily(info, preferences.family) : ResolvedFont{};
        if (resolved.valid) {
            // 只有拉丁字形的字体不接管整套中文界面：否则英文 / 数字是主字体、中文是回退字体，
            // 两套字形在字面高度、笔画粗细和合成粗体上无法稳定匹配。
            if (!fontFaceSupportsChineseUI(preferences.path, resolved.regular_face)) {
                custom_unsupported = true;
            } else {
                ImFont* regular = addCustomFace(preferences.path, resolved.regular_face, cjk_fallback_path,
                                                cjk_fallback_regular_face, false);
                ImFont* bold = nullptr;
                if (resolved.bold_face >= 0) {
                    bold = addCustomFace(preferences.path, resolved.bold_face, cjk_fallback_path,
                                         cjk_fallback_bold_face, false);
                } else {
                    bold = addCustomFace(preferences.path, resolved.regular_face, cjk_fallback_path,
                                         cjk_fallback_bold_face, resolved.synthetic_bold);
                }
                if (regular && bold) {
                    custom_ok = true;
                    fonts.regular = regular;
                    fonts.bold = bold;
                    fonts.regular_label = resolved.family
                        + (resolved.regular_style.empty() ? "" : " " + resolved.regular_style);
                    fonts.bold_label = resolved.family
                        + (resolved.bold_style.empty() ? "" : " " + resolved.bold_style);
                    fonts.family_label = resolved.family;
                }
            }
        }
        if (!custom_ok && !custom_unsupported)
            custom_failed = true;
    }

    if (!custom_ok) {
        fonts.regular = default_regular;
        fonts.bold = default_bold;
        fonts.regular_label = labelFor(default_regular_path, default_regular_face, "系统默认 · Regular");
        fonts.bold_label = labelFor(default_bold_path, default_bold_face, "系统默认 · Semibold");
        fonts.family_label = familyFor(default_regular_path, default_regular_face, "系统默认");
    }
    if (custom_unsupported) {
        fonts.notice = "所选字体不含中文字形，已使用默认字体";
        fonts.custom_unsupported = true;
    } else if (custom_failed) {
        fonts.notice = "自定义字体不可用，已使用默认字体";
    }
    fonts.font_files.reserve(opened_files.size());
    for (const auto& [path, file] : opened_files)
        fonts.font_files.push_back(file);
    io.FontDefault = fonts.regular;
    return fonts;
}

void configureImGuiStyle()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(10.0f, 8.0f);
    style.WindowRounding = 10.0f;
    style.WindowBorderSize = 0.0f;
    style.PopupRounding = 9.0f;
    style.PopupBorderSize = 0.0f;
    style.ScrollbarSize = 8.0f;
    style.ScrollbarRounding = 4.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.105f, 0.15f, 0.98f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.105f, 0.15f, 0.98f);
    style.Colors[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.98f, 1.0f);
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.55f, 0.6f, 0.68f, 0.5f);
}

void drawElevation(ImDrawList* draw_list, ImVec2 p0, ImVec2 p1, float rounding, Elevation level, float opacity)
{
    if (!draw_list || opacity <= 0.0f)
        return;
    const auto layer = [&](int index, int count, float spread, float offset_y, float alpha, float radius_extra) {
        const float t = static_cast<float>(index) / static_cast<float>(count);
        const float expand = spread * t;
        draw_list->AddRectFilled(ImVec2(p0.x - expand, p0.y - expand + offset_y),
                                 ImVec2(p1.x + expand, p1.y + expand + offset_y),
                                 IM_COL32(0, 0, 0, static_cast<int>(std::clamp(alpha * opacity, 0.0f, 255.0f))),
                                 rounding + radius_extra * t);
    };
    switch (level) {
    case Elevation::Tooltip:
        for (int i = 5; i >= 1; --i)
            layer(i, 5, 8.0f, 2.5f, 8.0f, 8.0f);
        break;
    case Elevation::Popup: {
        const float alpha = currentTheme() == Theme::Dark ? 9.0f : 6.0f;
        for (int i = 6; i >= 1; --i) {
            const float t = static_cast<float>(i) / 6.0f;
            layer(i, 6, 7.5f, 3.0f + 2.7f * t, alpha, 7.5f);
        }
        break;
    }
    case Elevation::Modal:
        for (int i = 6; i >= 1; --i) {
            // 模态框阴影更贴近窗口，内层略深；由外向内绘制并叠加。
            const float alpha = 10.0f + static_cast<float>(6 - i) * 4.0f;
            layer(i, 6, 13.2f, 8.0f, alpha, 13.2f);
        }
        break;
    case Elevation::Toast:
        for (int i = 3; i >= 1; --i)
            layer(i, 3, 6.0f, 5.0f, 8.0f, 6.0f);
        break;
    }
}

namespace detail {

struct InkBounds {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;
    bool valid = false;
};

// 取这段文字真正会画出的字形位图外框（而不是 ImGui 的 advance 布局框）。
// 同一字符串在不同字体下的外框高度不同，但中心可用来做稳定的视觉对齐。
InkBounds inkBounds(ImFont* font, float size, std::string_view value)
{
    InkBounds bounds;
    if (!font || value.empty())
        return bounds;
    const float pixel_size = std::round(size);
    ImFontBaked* baked = font->GetFontBaked(pixel_size);
    if (!baked || baked->Size <= 0.0f)
        return bounds;
    const float scale = pixel_size / baked->Size;
    float pen_x = 0.0f;
    float pen_y = 0.0f;
    size_t offset = 0;
    while (offset < value.size()) {
        uint32_t cp = 0;
        const size_t length = decodeOne(value, offset, cp);
        offset += length;
        if (cp == '\n') {
            pen_x = 0.0f;
            pen_y += pixel_size;
            continue;
        }
        if (cp == '\r' || cp < 0x20)
            continue;
        const ImFontGlyph* glyph = baked->FindGlyph(static_cast<ImWchar>(cp));
        if (!glyph)
            continue;
        if (glyph->Visible) {
            const float x0 = pen_x + glyph->X0 * scale;
            const float x1 = pen_x + glyph->X1 * scale;
            const float y0 = pen_y + glyph->Y0 * scale;
            const float y1 = pen_y + glyph->Y1 * scale;
            if (!bounds.valid) {
                bounds = {x0, y0, x1, y1, true};
            } else {
                bounds.min_x = std::min(bounds.min_x, x0);
                bounds.min_y = std::min(bounds.min_y, y0);
                bounds.max_x = std::max(bounds.max_x, x1);
                bounds.max_y = std::max(bounds.max_y, y1);
            }
        }
        pen_x += glyph->AdvanceX * scale;
    }
    return bounds;
}

void text(ImDrawList* draw_list, ImFont* font, float size, ImVec2 pos, ImU32 color,
          std::string_view value)
{
    if (!draw_list || !font || value.empty())
        return;
    ImGui::PushFont(font, size);
    draw_list->AddText(font, ImGui::GetFontSize(), pos, color, value.data(), value.data() + value.size());
    ImGui::PopFont();
}

ImVec2 measure(ImFont* font, float size, std::string_view value)
{
    if (!font || value.empty())
        return ImVec2(0.0f, size);
    ImGui::PushFont(font, size);
    const ImVec2 result = ImGui::CalcTextSize(value.data(), value.data() + value.size());
    ImGui::PopFont();
    return result;
}

float measureWidth(ImFont* font, float size, std::string_view value)
{
    return measure(font, size, value).x;
}

void textMid(ImDrawList* draw_list, ImFont* font, float size, float x, float center_y,
             ImU32 color, std::string_view value)
{
    const InkBounds ink = inkBounds(font, size, value);
    if (ink.valid) {
        // 按实际墨迹的垂直中心对齐，换字体时只改变墨迹高度，不改变它停留的位置。
        // 目标线比几何中心高半像素，沿用原有 textMid 的视觉校准。
        const float origin_y = std::round(center_y - 0.5f - (ink.min_y + ink.max_y) * 0.5f);
        text(draw_list, font, size, ImVec2(x, origin_y), color, value);
        return;
    }
    const ImVec2 box = measure(font, size, value);
    text(draw_list, font, size, ImVec2(x, center_y - box.y * 0.5f - 0.5f), color, value);
}

void textCenter(ImDrawList* draw_list, ImFont* font, float size, ImVec2 center,
                ImU32 color, std::string_view value)
{
    // 图标仍按字体自身的布局框居中；正文字体走 textInkCenter。
    const ImVec2 box = measure(font, size, value);
    text(draw_list, font, size, ImVec2(center.x - box.x * 0.5f, center.y - box.y * 0.5f - 0.5f), color, value);
}

void textInkCenter(ImDrawList* draw_list, ImFont* font, float size, ImVec2 center,
                   ImU32 color, std::string_view value)
{
    const InkBounds ink = inkBounds(font, size, value);
    if (ink.valid) {
        const float origin_x = std::round(center.x - (ink.min_x + ink.max_x) * 0.5f);
        const float origin_y = std::round(center.y - 0.5f - (ink.min_y + ink.max_y) * 0.5f);
        text(draw_list, font, size, ImVec2(origin_x, origin_y), color, value);
        return;
    }
    textCenter(draw_list, font, size, center, color, value);
}

void utf8PopBack(std::string& value)
{
    if (value.empty())
        return;
    size_t index = value.size() - 1;
    while (index > 0 && (static_cast<unsigned char>(value[index]) & 0xC0) == 0x80)
        --index;
    value.erase(index);
}

std::string ellipsize(ImFont* font, float size, const std::string& value, float max_width)
{
    if (measureWidth(font, size, value) <= max_width)
        return value;
    std::string truncated = trimRightSpaces(value);
    while (!truncated.empty() && measureWidth(font, size, truncated + "…") > max_width)
        utf8PopBack(truncated);
    truncated = trimRightSpaces(truncated);
    return truncated + "…";
}

std::vector<std::string> wrapText(ImFont* font, float size, const std::string& value,
                                  float max_width, int max_lines, bool* truncated)
{
    if (truncated)
        *truncated = false;
    std::vector<std::string> lines;
    if (max_lines <= 0 || value.empty())
        return lines;

    std::vector<Token> tokens = tokenize(value);
    size_t index = 0;
    while (index < tokens.size() && static_cast<int>(lines.size()) < max_lines) {
        std::string line;
        while (index < tokens.size()) {
            Token& token = tokens[index];
            if (token.whitespace && line.empty()) {
                ++index;
                continue;
            }
            const std::string candidate = line + token.text;
            if (line.empty() || measureWidth(font, size, candidate) <= max_width) {
                if (line.empty() && measureWidth(font, size, token.text) > max_width) {
                    // 超长英文单词 / URL：按字符硬切。
                    std::string piece;
                    size_t consumed = 0;
                    while (consumed < token.text.size()) {
                        uint32_t cp = 0;
                        const size_t length = decodeOne(token.text, consumed, cp);
                        const std::string next = piece + token.text.substr(consumed, length);
                        if (!piece.empty() && measureWidth(font, size, next) > max_width)
                            break;
                        piece = next;
                        consumed += length;
                    }
                    line = piece;
                    if (consumed >= token.text.size()) {
                        ++index;
                        continue;
                    }
                    token.text.erase(0, consumed);
                    break;
                }
                line = candidate;
                ++index;
                continue;
            }
            // 行尾标点悬挂，避免标点单独跑到下一行开头。
            if (token.closing_punctuation
                && measureWidth(font, size, candidate) <= max_width + size * 0.95f) {
                line = candidate;
                ++index;
                continue;
            }
            break;
        }
        if (line.empty())
            break;
        line = trimRightSpaces(line);

        const bool more = index < tokens.size();
        if (more && static_cast<int>(lines.size()) + 1 == max_lines) {
            if (truncated)
                *truncated = true;
            std::string with_ellipsis = line + "…";
            while (!line.empty() && measureWidth(font, size, with_ellipsis) > max_width) {
                utf8PopBack(line);
                line = trimRightSpaces(line);
                with_ellipsis = line + "…";
            }
            lines.push_back(with_ellipsis);
            return lines;
        }
        lines.push_back(line);
        if (!more)
            break;
    }
    return lines;
}

} // namespace detail

namespace {

ImFont* fontForWeight(const Fonts& fonts, FontWeight weight)
{
    return weight == FontWeight::Strong ? fonts.bold : fonts.regular;
}

} // namespace

void text(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style, ImVec2 pos,
          ImU32 color, std::string_view value)
{
    detail::text(draw_list, fontForWeight(fonts, style.weight), style.size, pos, color, value);
}

ImVec2 measure(const Fonts& fonts, const TypeStyle& style, std::string_view value)
{
    return detail::measure(fontForWeight(fonts, style.weight), style.size, value);
}

float measureWidth(const Fonts& fonts, const TypeStyle& style, std::string_view value)
{
    return detail::measureWidth(fontForWeight(fonts, style.weight), style.size, value);
}

void textMid(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style, float x,
             float center_y, ImU32 color, std::string_view value)
{
    detail::textMid(draw_list, fontForWeight(fonts, style.weight), style.size, x, center_y, color, value);
}

void textCenter(ImDrawList* draw_list, const Fonts& fonts, const TypeStyle& style,
                ImVec2 center, ImU32 color, std::string_view value)
{
    detail::textInkCenter(draw_list, fontForWeight(fonts, style.weight), style.size, center, color, value);
}

std::string ellipsize(const Fonts& fonts, const TypeStyle& style, const std::string& value,
                      float max_width)
{
    return detail::ellipsize(fontForWeight(fonts, style.weight), style.size, value, max_width);
}

std::vector<std::string> wrapText(const Fonts& fonts, const TypeStyle& style,
                                  const std::string& value, float max_width, int max_lines,
                                  bool* truncated)
{
    return detail::wrapText(fontForWeight(fonts, style.weight), style.size, value, max_width,
                            max_lines, truncated);
}


namespace {

// Lucide 图标字体（lucide-static 1.96.0）的私有区码位。
uint32_t iconCodepoint(Icon kind)
{
    switch (kind) {
    case Icon::Spark: return 0xE412u;        // sparkles
    case Icon::Flame: return 0xE0D2u;        // flame
    case Icon::Refresh: return 0xE145u;      // refresh-cw
    case Icon::ChevronDown: return 0xE06Du;   // chevron-down
    case Icon::ChevronLeft: return 0xE06Eu;  // chevron-left
    case Icon::ChevronRight: return 0xE06Fu; // chevron-right
    case Icon::Play: return 0xE13Cu;         // play
    case Icon::Pause: return 0xE12Eu;        // pause
    case Icon::Volume2: return 0xE1ABu;      // volume-2
    case Icon::VolumeX: return 0xE1ACu;      // volume-x
    case Icon::RotateCcw: return 0xE148u;    // rotate-ccw
    case Icon::Close: return 0xE1B2u;        // x
    case Icon::External: return 0xE5A4u;     // square-arrow-out-up-right
    case Icon::Danmaku: return 0xE575u;      // message-square-text
    case Icon::Qr: return 0xE1DFu;           // qr-code
    case Icon::Check: return 0xE06Cu;        // check
    case Icon::Alert: return 0xE077u;        // circle-alert
    case Icon::User: return 0xE19Fu;         // user
    case Icon::Type: return 0xE3D9u;         // case-sensitive
    case Icon::Settings: return 0xE154u;     // settings
    case Icon::Appearance: return 0xE2B2u;   // sun-moon
    case Icon::None: break;
    }
    return 0;
}

// 私有区码位编码成 3 字节 UTF-8，供 ImDrawList::AddText 使用。
std::string_view encodeGlyph(uint32_t cp, char (&buffer)[4])
{
    buffer[0] = static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu));
    buffer[1] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
    buffer[2] = static_cast<char>(0x80u | (cp & 0x3Fu));
    buffer[3] = '\0';
    return std::string_view(buffer, 3);
}

void drawGlyphIcon(ImDrawList* draw_list, ImFont* font, float size, ImVec2 center, ImU32 color,
                   std::string_view glyph, float rotation)
{
    const int first_vertex = draw_list->VtxBuffer.Size;
    detail::textCenter(draw_list, font, size, center, color, glyph);
    if (rotation == 0.0f)
        return;
    // 字形已写入顶点缓冲；绕 center 旋转本次新增的顶点，用于 spinner。
    const float c = std::cos(rotation);
    const float s = std::sin(rotation);
    for (int i = first_vertex; i < draw_list->VtxBuffer.Size; ++i) {
        ImVec2& p = draw_list->VtxBuffer[i].pos;
        const float dx = p.x - center.x;
        const float dy = p.y - center.y;
        p.x = center.x + dx * c - dy * s;
        p.y = center.y + dx * s + dy * c;
    }
}

} // namespace

void icon(ImDrawList* draw_list, const Fonts& fonts, Icon kind, ImVec2 center, float size, ImU32 color,
          float rotation)
{
    if (!draw_list || kind == Icon::None || !fonts.icons)
        return;
    const uint32_t codepoint = iconCodepoint(kind);
    if (codepoint == 0)
        return;
    char utf8[4];
    drawGlyphIcon(draw_list, fonts.icons, size, center, color, encodeGlyph(codepoint, utf8), rotation);
}

void spinner(const Fonts& fonts, ImDrawList* draw_list, ImVec2 center, float radius, ImU32 color,
             float time)
{
    icon(draw_list, fonts, Icon::Refresh, center, radius * 2.2f, color, time * 5.0f);
}

ui::ButtonState hitButton(const char* id, ImVec2 pos, ImVec2 size, bool enabled)
{
    ButtonState state;
    ImGui::SetCursorScreenPos(pos);
    const bool activated = ImGui::InvisibleButton(id, size);
    // 应用失焦时仍允许悬停高亮与手型光标，便于直接看到可点击控件并单击激活窗口。
    state.hovered = ImGui::IsItemHovered();
    state.active = enabled && ImGui::IsItemActive();
    state.focused = ImGui::IsItemFocused();
    // 系统 UI tree 的 AXPress 与鼠标点击走同一条处理路径；禁用时不消费，避免延后误触。
    const bool accessibility_pressed = enabled && a11y::consumePress(id);
    state.pressed = enabled && (activated || accessibility_pressed);
    if (enabled && state.hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return state;
}

ButtonState hitButtonClipped(const char* id, ImVec2 pos, ImVec2 size, ImVec2 clip_min, ImVec2 clip_max,
                             bool enabled)
{
    const ImVec2 lo(std::max(pos.x, clip_min.x), std::max(pos.y, clip_min.y));
    const ImVec2 hi(std::min(pos.x + size.x, clip_max.x), std::min(pos.y + size.y, clip_max.y));
    if (hi.x <= lo.x || hi.y <= lo.y)
        return {};
    return hitButton(id, lo, hi - lo, enabled);
}

ButtonResult button(const Fonts& fonts, const char* id, ImVec2 pos, const ButtonSpec& spec, double time)
{
    ButtonResult result;
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    // 字号是控件规格的一部分：高度决定语义字号，页面不传像素值。
    const TypeStyle& label_style = spec.height <= 34.5f ? type::ButtonSmall
        : (spec.height <= 38.5f ? type::Button : type::ButtonLarge);
    ImFont* label_font = fontForWeight(fonts, label_style.weight);
    const float font_size = label_style.size;
    const float icon_size = spec.height <= 34.5f ? 15.0f : (spec.height <= 38.5f ? 16.0f : 17.0f);

    const bool has_label = !spec.label.empty();
    const bool has_leading = spec.leading_icon != Icon::None;
    const bool has_trailing = spec.trailing_icon != Icon::None;
    const float icon_gap = 7.0f;
    const float label_width = has_label ? detail::measureWidth(label_font, font_size, spec.label) : 0.0f;
    float content_width = label_width;
    if (has_leading)
        content_width += icon_size + (has_label ? icon_gap : 0.0f);
    if (has_trailing)
        content_width += icon_size + (has_label ? icon_gap : 0.0f);
    const float auto_width = std::max(spec.height, content_width + 28.0f);
    const float width = spec.width > 0.0f ? spec.width : auto_width;
    const float height = spec.height;
    result.min = pos;
    result.max = pos + ImVec2(width, height);

    const ButtonState hit = hitButton(id, pos, ImVec2(width, height), spec.enabled && !spec.busy);
    result.pressed = hit.pressed;
    result.hovered = hit.hovered;
    result.active = hit.active;
    result.focused = hit.focused;

    // 配色：每个变体自己拥有所有交互状态，调用点不需要判断颜色。
    ImU32 bg = IM_COL32(0, 0, 0, 0);
    ImU32 border = IM_COL32(0, 0, 0, 0);
    ImU32 fg = color::GhostLightFg;
    ImU32 icon_fg = fg;
    bool draw_border = false;
    float radius = spec.radius;

    switch (spec.style) {
    case ButtonStyle::GhostLight:
        if (spec.enabled && hit.hovered)
            bg = hit.active ? color::GhostLightPressed : color::GhostLightHover;
        fg = spec.enabled ? color::GhostLightFg : color::GhostLightDisabled;
        icon_fg = fg;
        break;
    case ButtonStyle::Primary:
    case ButtonStyle::Accent:
        // Primary 与 Accent 都使用唯一主题强调色；保留两个名字只表达语义，不再产生第二套配色。
        fg = color::OnAccent;
        if (!spec.enabled) {
            bg = color::PrimaryDisabledBg;
            fg = color::PrimaryDisabledFg;
        } else if (hit.active) {
            bg = color::AccentPressed;
        } else if (hit.hovered) {
            bg = color::AccentHover;
        } else {
            bg = color::Accent;
        }
        icon_fg = fg;
        break;
    case ButtonStyle::OutlineDark:
        if (hit.hovered) {
            bg = hit.active ? color::RailBorder : color::RailCardHover;
            fg = color::RailText;
        } else {
            fg = color::RailMuted;
            border = color::RailBorder;
            draw_border = true;
        }
        icon_fg = fg;
        break;
    case ButtonStyle::GhostDark:
        if (hit.hovered)
            bg = hit.active ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, 18);
        fg = hit.hovered ? color::RailText : color::ModalMuted;
        icon_fg = fg;
        radius = spec.radius > 0.0f ? spec.radius : height * 0.5f;
        break;
    }

    if (bg != IM_COL32(0, 0, 0, 0))
        draw_list->AddRectFilled(pos, result.max, bg, radius);
    if (draw_border)
        draw_list->AddRect(pos, result.max, border, radius, 0, 1.0f);

    const float center_y = pos.y + height * 0.5f;
    float cursor_x = pos.x + (width - content_width) * 0.5f;
    if (has_leading) {
        const ImVec2 icon_center(cursor_x + icon_size * 0.5f, center_y);
        if (spec.busy)
            spinner(fonts, draw_list, icon_center, icon_size * 0.43f, icon_fg, static_cast<float>(time));
        else
            icon(draw_list, fonts, spec.leading_icon, icon_center, icon_size, icon_fg);
        cursor_x += icon_size + (has_label || has_trailing ? icon_gap : 0.0f);
    }

    if (has_label) {
        detail::textMid(draw_list, label_font, font_size, cursor_x, center_y, fg, spec.label);
        cursor_x += label_width;
        if (has_trailing)
            cursor_x += icon_gap;
    }

    if (has_trailing) {
        const ImVec2 icon_center(cursor_x + icon_size * 0.5f, center_y);
        if (spec.busy)
            spinner(fonts, draw_list, icon_center, icon_size * 0.43f, icon_fg, static_cast<float>(time));
        else
            icon(draw_list, fonts, spec.trailing_icon, icon_center, icon_size, icon_fg);
        cursor_x += icon_size;
    }

    if (!spec.tooltip.empty() && (hit.hovered || hit.focused)) {
        ::ui::tooltip::submit(ImGui::GetItemID(), result.min, result.max, hit.hovered, hit.focused,
                              spec.tooltip);
    }
    std::string_view accessible_label = spec.label;
    if (accessible_label.empty())
        accessible_label = spec.tooltip.label;
    if (!accessible_label.empty()) {
        a11y::addButton(id, accessible_label,
                        a11y::Rect{pos.x, pos.y, width, height},
                        spec.enabled && !spec.busy, false, spec.tooltip.detail);
    }
    return result;
}

} // namespace ui
