#include "ui_kit.h"
#include "font_catalog.h"
#include "imgui_freetype.h"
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

constexpr float kPi = 3.14159265358979323846f;

struct Codepoint {
    uint32_t value = 0;
    size_t offset = 0;
    size_t length = 0;
};

size_t decodeOne(const std::string& text, size_t offset, uint32_t& cp)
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

void addPolyline(ImDrawList* draw_list, const std::vector<ImVec2>& points, ImU32 color,
                 float thickness, bool closed = false)
{
    if (points.size() < 2)
        return;
    draw_list->AddPolyline(points.data(), static_cast<int>(points.size()), color,
                           closed ? ImDrawFlags_Closed : 0, thickness);
}


std::vector<ImVec2> bezier(ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, int segments)
{
    std::vector<ImVec2> out;
    out.reserve(static_cast<size_t>(segments + 1));
    for (int i = 0; i <= segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segments);
        const float u = 1.0f - t;
        out.push_back(ImVec2(
            u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
            u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y));
    }
    return out;
}

void appendPoints(std::vector<ImVec2>& dst, const std::vector<ImVec2>& src, bool skip_first = true)
{
    for (size_t i = skip_first ? 1 : 0; i < src.size(); ++i)
        dst.push_back(src[i]);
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

    auto makeConfig = [](int face, bool synthetic_bold) {
        ImFontConfig config;
        config.FontNo = static_cast<ImU32>(std::max(face, 0));
        config.FontDataOwnedByAtlas = false;
        if (synthetic_bold)
            config.FontLoaderFlags |= ImGuiFreeTypeLoaderFlags_Bold;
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
            ImFontConfig config = makeConfig(0, false);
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

    // 自定义字体缺失字形时的中文兜底。
    const std::string cjk_fallback_path = has_pingfang ? pingfang_path
        : (has_hiragino ? std::string(hiragino_path) : std::string());
    const int cjk_fallback_regular_face = has_pingfang ? 3 : 0;
    const int cjk_fallback_bold_face = has_pingfang ? 11 : 2;

    Fonts fonts;
    fonts.icons = icon_font;
    bool custom_ok = false;
    bool custom_failed = false;

    if (preferences.hasCustom()) {
        const FontFileInfo info = inspectFontFile(preferences.path, 128);
        const ResolvedFont resolved = info.error.empty()
            ? resolveFontFamily(info, preferences.family) : ResolvedFont{};
        if (resolved.valid) {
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
            }
        }
        if (!custom_ok)
            custom_failed = true;
    }

    if (!custom_ok) {
        fonts.regular = default_regular;
        fonts.bold = default_bold;
        fonts.regular_label = labelFor(default_regular_path, default_regular_face, "系统默认 · Regular");
        fonts.bold_label = labelFor(default_bold_path, default_bold_face, "系统默认 · Semibold");
    }
    if (custom_failed)
        fonts.notice = "自定义字体不可用，已使用默认字体";
    fonts.font_files.reserve(opened_files.size());
    for (const auto& [path, file] : opened_files)
        fonts.font_files.push_back(file);
    io.FontDefault = fonts.regular;
    return fonts;
}

namespace detail {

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
    const ImVec2 box = measure(font, size, value);
    // 实测字框居中后再上移半个像素，抵消字形的下伸部，让视觉重心落在中线上。
    text(draw_list, font, size, ImVec2(x, center_y - box.y * 0.5f - 0.5f), color, value);
}

void textCenter(ImDrawList* draw_list, ImFont* font, float size, ImVec2 center,
                ImU32 color, std::string_view value)
{
    const ImVec2 box = measure(font, size, value);
    text(draw_list, font, size, ImVec2(center.x - box.x * 0.5f, center.y - box.y * 0.5f - 0.5f), color, value);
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
    detail::textCenter(draw_list, fontForWeight(fonts, style.weight), style.size, center, color, value);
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
    case Icon::ChevronLeft: return 0xE06Eu;  // chevron-left
    case Icon::ChevronRight: return 0xE06Fu; // chevron-right
    case Icon::Play: return 0xE13Cu;         // play
    case Icon::Close: return 0xE1B2u;        // x
    case Icon::External: return 0xE5A4u;     // square-arrow-out-up-right
    case Icon::Danmaku: return 0xE575u;      // message-square-text
    case Icon::Qr: return 0xE1DFu;           // qr-code
    case Icon::Check: return 0xE06Cu;        // check
    case Icon::Alert: return 0xE077u;        // circle-alert
    case Icon::User: return 0xE19Fu;         // user
    case Icon::Type: return 0xE3D9u;         // case-sensitive
    case Icon::Settings: return 0xE154u;     // settings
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

void drawVectorIcon(ImDrawList* draw_list, Icon kind, ImVec2 center, float size, ImU32 color,
          float stroke, float rotation)
{
    if (!draw_list)
        return;
    const float half = size * 0.5f;
    auto P = [&](float x, float y) { return ImVec2(center.x + x * size, center.y + y * size); };

    switch (kind) {
    case Icon::None:
        break;
    case Icon::Spark: {
        const std::vector<ImVec2> points = {
            P(0.0f, -0.5f), P(0.14f, -0.14f), P(0.5f, 0.0f), P(0.14f, 0.14f),
            P(0.0f, 0.5f), P(-0.14f, 0.14f), P(-0.5f, 0.0f), P(-0.14f, -0.14f),
        };
        draw_list->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), color);
        break;
    }
    case Icon::Flame: {
        // 轮廓火苗：两段贝塞尔曲线收成水滴形。
        std::vector<ImVec2> points;
        appendPoints(points, bezier(P(0.02f, -0.50f), P(0.14f, -0.28f), P(0.42f, -0.08f), P(0.36f, 0.22f), 10), false);
        appendPoints(points, bezier(P(0.36f, 0.22f), P(0.32f, 0.39f), P(0.16f, 0.49f), P(0.0f, 0.49f), 8));
        appendPoints(points, bezier(P(0.0f, 0.49f), P(-0.16f, 0.49f), P(-0.36f, 0.38f), P(-0.38f, 0.16f), 8));
        appendPoints(points, bezier(P(-0.38f, 0.16f), P(-0.40f, -0.06f), P(-0.25f, -0.23f), P(-0.17f, -0.10f), 8));
        appendPoints(points, bezier(P(-0.17f, -0.10f), P(-0.13f, -0.28f), P(-0.04f, -0.36f), P(0.02f, -0.50f), 8));
        addPolyline(draw_list, points, color, stroke, true);
        break;
    }
    case Icon::Refresh: {
        const float radius = 0.36f * size;
        const float start = -0.35f * kPi + rotation;
        const float end = 1.35f * kPi + rotation;
        std::vector<ImVec2> arc;
        constexpr int kSegments = 30;
        for (int i = 0; i <= kSegments; ++i) {
            const float angle = start + (end - start) * (static_cast<float>(i) / kSegments);
            arc.emplace_back(center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius);
        }
        addPolyline(draw_list, arc, color, stroke);
        // 箭头在弧线末端，沿顺时针切线方向。
        const ImVec2 tangent(-std::sin(end), std::cos(end));
        const ImVec2 normal(-tangent.y, tangent.x);
        const ImVec2 tip = arc.back() + tangent * (0.18f * size);
        const ImVec2 base = arc.back() - tangent * (0.02f * size);
        const std::vector<ImVec2> arrow = {
            tip, base + normal * (0.15f * size), base - normal * (0.15f * size),
        };
        draw_list->AddConvexPolyFilled(arrow.data(), static_cast<int>(arrow.size()), color);
        break;
    }
    case Icon::ChevronLeft:
    case Icon::ChevronRight: {
        const float dir = kind == Icon::ChevronLeft ? -1.0f : 1.0f;
        const std::vector<ImVec2> points = {
            P(-0.16f * dir, -0.34f), P(0.18f * dir, 0.0f), P(-0.16f * dir, 0.34f),
        };
        addPolyline(draw_list, points, color, stroke);
        break;
    }
    case Icon::Play: {
        const std::vector<ImVec2> points = {
            P(-0.24f, -0.32f), P(0.34f, 0.0f), P(-0.24f, 0.32f),
        };
        draw_list->AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), color);
        break;
    }
    case Icon::Close: {
        addPolyline(draw_list, {P(-0.30f, -0.30f), P(0.30f, 0.30f)}, color, stroke);
        addPolyline(draw_list, {P(0.30f, -0.30f), P(-0.30f, 0.30f)}, color, stroke);
        break;
    }
    case Icon::External: {
        addPolyline(draw_list, {P(-0.28f, 0.28f), P(0.26f, -0.26f)}, color, stroke);
        addPolyline(draw_list, {P(-0.08f, -0.26f), P(0.26f, -0.26f), P(0.26f, 0.08f)}, color, stroke);
        break;
    }
    case Icon::Danmaku: {
        const ImVec2 a = P(-0.44f, -0.30f);
        const ImVec2 b = P(0.44f, 0.30f);
        draw_list->AddRect(a, b, color, size * 0.18f, 0, std::max(1.2f, stroke * 0.85f));
        draw_list->AddLine(P(-0.22f, -0.04f), P(0.22f, -0.04f), color, std::max(1.2f, stroke * 0.85f));
        draw_list->AddLine(P(-0.22f, 0.10f), P(0.08f, 0.10f), color, std::max(1.2f, stroke * 0.85f));
        break;
    }
    case Icon::Qr: {
        // 11×11 模块网格：三个角各占 5×5 的定位图案，右下 5×5 放数据点。
        // 圆角方环 + 实心内点替代细碎描边，缩到按钮尺寸仍能一眼认出二维码。
        const float module = size * 0.08f;
        const float origin_x = center.x - module * 5.5f;
        const float origin_y = center.y - module * 5.5f;
        const float finder_size = module * 5.0f;
        const float finder_thickness = module * 1.15f;
        const float finder_radius = module * 0.55f;
        const float dot_size = module * 1.05f;
        const float dot_radius = module * 0.22f;

        constexpr int kFinderCols[] = {0, 6, 0};
        constexpr int kFinderRows[] = {0, 0, 6};
        for (size_t i = 0; i < 3; ++i) {
            const ImVec2 a(origin_x + static_cast<float>(kFinderCols[i]) * module,
                           origin_y + static_cast<float>(kFinderRows[i]) * module);
            const ImVec2 b(a.x + finder_size, a.y + finder_size);
            draw_list->AddRect(a, b, color, finder_radius, 0, finder_thickness);
            const ImVec2 c(a.x + finder_size * 0.5f, a.y + finder_size * 0.5f);
            draw_list->AddRectFilled(ImVec2(c.x - dot_size * 0.5f, c.y - dot_size * 0.5f),
                                     ImVec2(c.x + dot_size * 0.5f, c.y + dot_size * 0.5f),
                                     color, dot_radius);
        }

        // 右下数据区：成对色块与零散单点错开，避免变成规则棋盘。
        constexpr const char* kDataRows[] = {
            "##.#.",
            "#....",
            "..##.",
            "#.#..",
            ".#.##",
        };
        const float pixel_size = module * 1.04f;
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (kDataRows[row][col] != '#')
                    continue;
                const float cx = origin_x + (6.0f + static_cast<float>(col) + 0.5f) * module;
                const float cy = origin_y + (6.0f + static_cast<float>(row) + 0.5f) * module;
                draw_list->AddRectFilled(ImVec2(cx - pixel_size * 0.5f, cy - pixel_size * 0.5f),
                                         ImVec2(cx + pixel_size * 0.5f, cy + pixel_size * 0.5f),
                                         color, dot_radius);
            }
        }
        break;
    }
    case Icon::Check: {
        addPolyline(draw_list, {P(-0.32f, 0.02f), P(-0.08f, 0.26f), P(0.34f, -0.24f)}, color, stroke);
        break;
    }
    case Icon::Alert: {
        const float radius = 0.40f * size;
        draw_list->AddCircle(center, radius, color, 28, std::max(1.3f, stroke * 0.85f));
        draw_list->AddLine(P(0.0f, -0.20f), P(0.0f, 0.06f), color, stroke);
        draw_list->AddCircleFilled(P(0.0f, 0.23f), std::max(1.1f, size * 0.055f), color);
        break;
    }
    case Icon::User: {
        draw_list->AddCircle(P(0.0f, -0.18f), size * 0.19f, color, 24, std::max(1.3f, stroke * 0.85f));
        std::vector<ImVec2> shoulders;
        appendPoints(shoulders, bezier(P(-0.38f, 0.42f), P(-0.36f, 0.10f), P(-0.18f, 0.08f), P(0.0f, 0.08f), 8), false);
        appendPoints(shoulders, bezier(P(0.0f, 0.08f), P(0.18f, 0.08f), P(0.36f, 0.10f), P(0.38f, 0.42f), 8));
        addPolyline(draw_list, shoulders, color, std::max(1.3f, stroke * 0.85f));
        break;
    }
    case Icon::Type: {
        addPolyline(draw_list, {P(-0.36f, 0.40f), P(0.0f, -0.42f), P(0.36f, 0.40f)}, color, stroke);
        addPolyline(draw_list, {P(-0.22f, 0.12f), P(0.22f, 0.12f)}, color, stroke);
        break;
    }
    case Icon::Settings: {
        draw_list->AddCircle(center, size * 0.19f, color, 20, std::max(1.3f, stroke * 0.85f));
        for (int i = 0; i < 8; ++i) {
            const float angle = static_cast<float>(i) * kPi * 0.25f;
            const ImVec2 dir(std::cos(angle), std::sin(angle));
            draw_list->AddLine(center + dir * (size * 0.27f), center + dir * (size * 0.40f),
                               color, std::max(1.5f, stroke));
        }
        break;
    }
    }
    (void)half;
}

} // namespace

void icon(ImDrawList* draw_list, const Fonts& fonts, Icon kind, ImVec2 center, float size, ImU32 color,
          float stroke, float rotation)
{
    if (!draw_list || kind == Icon::None)
        return;
    const uint32_t codepoint = iconCodepoint(kind);
    if (!fonts.icons || codepoint == 0) {
        drawVectorIcon(draw_list, kind, center, size, color, stroke, rotation);
        return;
    }
    char utf8[4];
    drawGlyphIcon(draw_list, fonts.icons, size, center, color, encodeGlyph(codepoint, utf8), rotation);
}

void spinner(const Fonts& fonts, ImDrawList* draw_list, ImVec2 center, float radius, ImU32 color,
             float time, float stroke)
{
    icon(draw_list, fonts, Icon::Refresh, center, radius * 2.2f, color, stroke, time * 5.0f);
}

ui::ButtonState hitButton(const char* id, ImVec2 pos, ImVec2 size, bool enabled)
{
    ButtonState state;
    ImGui::SetCursorScreenPos(pos);
    const bool activated = ImGui::InvisibleButton(id, size);
    state.hovered = !ImGui::GetIO().AppFocusLost && ImGui::IsItemHovered();
    state.active = enabled && ImGui::IsItemActive();
    state.focused = ImGui::IsItemFocused();
    state.pressed = enabled && activated;
    if (enabled && state.hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return state;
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
    ImU32 fg = color::Ink;
    ImU32 icon_fg = fg;
    bool draw_border = false;
    float radius = spec.radius;

    switch (spec.style) {
    case ButtonStyle::GhostLight:
        if (spec.enabled && hit.hovered)
            bg = hit.active ? IM_COL32(224, 232, 241, 255) : IM_COL32(240, 244, 248, 255);
        fg = spec.enabled ? color::Ink : withAlpha(color::Subtle, 0.55f);
        icon_fg = fg;
        break;
    case ButtonStyle::Primary:
        if (spec.busy) {
            bg = withAlpha(color::Ink, 0.90f);
            fg = color::RailText;
        } else if (!spec.enabled) {
            bg = IM_COL32(72, 84, 102, 255);
            fg = withAlpha(color::RailText, 0.78f);
        } else if (hit.active) {
            bg = IM_COL32(9, 13, 21, 255);
            fg = color::RailText;
        } else if (hit.hovered) {
            bg = IM_COL32(31, 42, 60, 255);
            fg = color::RailText;
        } else {
            bg = color::Ink;
            fg = color::RailText;
        }
        icon_fg = fg;
        break;
    case ButtonStyle::Accent:
        bg = hit.active ? color::PinkDeep : (hit.hovered ? IM_COL32(255, 126, 164, 255) : color::Pink);
        fg = color::Ink;
        icon_fg = fg;
        break;
    case ButtonStyle::OutlineDark:
        if (hit.hovered) {
            bg = hit.active ? IM_COL32(45, 57, 78, 255) : color::RailCardHover;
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
            spinner(fonts, draw_list, icon_center, icon_size * 0.43f, icon_fg, static_cast<float>(time), 1.9f);
        else
            icon(draw_list, fonts, spec.leading_icon, icon_center, icon_size, icon_fg, 1.8f);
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
            spinner(fonts, draw_list, icon_center, icon_size * 0.43f, icon_fg, static_cast<float>(time), 1.9f);
        else
            icon(draw_list, fonts, spec.trailing_icon, icon_center, icon_size, icon_fg, 1.8f);
        cursor_x += icon_size;
    }

    if (!spec.tooltip.empty() && (hit.hovered || hit.focused)) {
        ::ui::tooltip::submit(ImGui::GetItemID(), result.min, result.max, hit.hovered, hit.focused,
                              spec.tooltip);
    }
    return result;
}

} // namespace ui
