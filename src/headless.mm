#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>

#include "headless.h"

#include "accessibility.h"
#include "app.h"
#include "appearance_prefs.h"
#include "font_prefs.h"
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "platform.h"
#include "texture_cache.h"
#include "ui_kit.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct HeadlessOptions {
    int width = 1360;
    int height = 740;
    int scale = 1;
    std::string data_dir;
    std::string theme; // 空 = 读取 data-dir 里的 appearance.json；system / light / dark 可覆盖
    bool placeholders = false;
    int initial_wait_ms = 0;
    std::vector<std::string> actions;
    std::string screenshot;
    std::string ax_path;
    bool help = false;
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
    bool debug_mode = false;
#endif
};

void printHeadlessUsage()
{
    std::printf(
        "LiteBili 无头渲染与交互回放\n"
        "\n"
        "用法：litebili --headless [选项] [--actions \"命令; 命令\"]\n"
        "\n"
        "选项：\n"
        "  --size WxH            逻辑视口尺寸（默认 1360x740）\n"
        "  --scale N             像素密度 1 或 2（默认 1；2 输出 Retina 物理像素）\n"
        "  --theme MODE          system / light / dark；默认读取 isolation 目录的偏好\n"
        "  --data-dir PATH       使用指定数据目录；默认创建临时目录，结束后删除\n"
        "  --placeholders        视频封面使用纯色占位，不下载封面\n"
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
        "  --debug               叠加视频卡片可点击区域（仅非 Release 构建可用）\n"
#endif
        "  --wait MS             开始执行命令前等待的真实毫秒数（泵帧）\n"
        "  --actions TEXT        以 ; 或换行分隔的内联动作\n"
        "  --script PATH         逐行读取动作脚本；PATH 为 - 时读 stdin\n"
        "  --screenshot PATH     所有动作结束后保存 PNG\n"
        "  --ax PATH             所有动作结束后写 Accessibility JSON；- 输出到 stdout\n"
        "\n"
        "动作（坐标为逻辑视口点，左上原点）：\n"
        "  wait MS | sleep MS    按 60Hz 泵帧并真实等待\n"
        "  click X Y             鼠标移动到 X,Y，按下、松开并等待控件处理\n"
        "  click ID              按 Accessibility ID 找到控件中心，再注入同样的真实鼠标点击\n"
        "  click-id ID           click ID 的显式别名\n"
        "  move X Y              鼠标移动 / 悬停\n"
        "  wheel X Y DY          在 X,Y 处滚动，DY>0 向上，DY<0 向下\n"
        "  press ID              通过 Accessibility 语义 ID 执行 AXPress\n"
        "  set ID VALUE          通过 AXSetValue 写入输入框（如 font_family_input）\n"
        "  type TEXT             向当前 ImGui 输入框送入 UTF-8 字符\n"
        "  key NAME              enter / escape / tab / backspace / delete / up / down / left / right\n"
        "  screenshot PATH       保存当前离屏画面为 PNG\n"
        "  ax PATH               保存当前 Accessibility 语义快照为 JSON\n"
        "  print TEXT            输出到 stdout\n");
}

std::string trim(std::string_view input)
{
    size_t begin = 0;
    size_t end = input.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(input[begin])))
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])))
        --end;
    return std::string(input.substr(begin, end - begin));
}

std::vector<std::string> tokenize(const std::string& line)
{
    std::vector<std::string> tokens;
    std::string current;
    bool in_token = false;
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == quote) {
                quote = 0;
            } else if (c == '\\' && quote == '"' && i + 1 < line.size()) {
                current.push_back(line[++i]);
            } else {
                current.push_back(c);
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            in_token = true;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (in_token) {
                tokens.push_back(current);
                current.clear();
                in_token = false;
            }
            continue;
        }
        current.push_back(c);
        in_token = true;
    }
    if (in_token)
        tokens.push_back(current);
    return tokens;
}

std::string joinFrom(const std::vector<std::string>& tokens, size_t first)
{
    std::string out;
    for (size_t i = first; i < tokens.size(); ++i) {
        if (i > first)
            out.push_back(' ');
        out += tokens[i];
    }
    return out;
}

void appendInlineActions(std::vector<std::string>& out, const std::string& text)
{
    std::string current;
    bool quote = false;
    char quote_char = 0;
    for (char c : text) {
        if (quote) {
            current.push_back(c);
            if (c == quote_char)
                quote = false;
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = true;
            quote_char = c;
            current.push_back(c);
            continue;
        }
        if (c == ';' || c == '\n') {
            const std::string command = trim(current);
            if (!command.empty())
                out.push_back(command);
            current.clear();
            continue;
        }
        current.push_back(c);
    }
    const std::string command = trim(current);
    if (!command.empty())
        out.push_back(command);
}

bool parseInt(const std::string& text, int& out)
{
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (!end || *end != '\0')
        return false;
    out = static_cast<int>(value);
    return true;
}

bool parseFloat(const std::string& text, double& out)
{
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (!end || *end != '\0')
        return false;
    out = value;
    return true;
}

bool parseArguments(int argc, char** argv, HeadlessOptions& options, std::string& error)
{
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                error = std::string("缺少参数：") + name;
                return nullptr;
            }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--headless") {
            continue;
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
        } else if (arg == "--debug") {
            options.debug_mode = true;
#endif
        } else if (arg == "--size") {
            const char* value = next("--size");
            if (!value)
                return false;
            const std::string spec = value;
            const size_t x = spec.find_first_of("xX");
            int w = 0;
            int h = 0;
            if (x == std::string::npos || !parseInt(spec.substr(0, x), w) || !parseInt(spec.substr(x + 1), h)) {
                error = "--size 需要 WxH，例如 1360x740";
                return false;
            }
            options.width = w;
            options.height = h;
        } else if (arg == "--scale") {
            const char* value = next("--scale");
            if (!value || !parseInt(value, options.scale))
                return false;
        } else if (arg == "--theme") {
            const char* value = next("--theme");
            if (!value)
                return false;
            options.theme = value;
        } else if (arg == "--data-dir") {
            const char* value = next("--data-dir");
            if (!value)
                return false;
            options.data_dir = value;
        } else if (arg == "--placeholders") {
            options.placeholders = true;
        } else if (arg == "--wait") {
            const char* value = next("--wait");
            if (!value || !parseInt(value, options.initial_wait_ms))
                return false;
        } else if (arg == "--actions") {
            const char* value = next("--actions");
            if (!value)
                return false;
            appendInlineActions(options.actions, value);
        } else if (arg == "--script") {
            const char* value = next("--script");
            if (!value)
                return false;
            std::string source;
            if (std::string(value) == "-") {
                std::ostringstream buffer;
                buffer << std::cin.rdbuf();
                source = buffer.str();
            } else {
                std::ifstream file(value);
                if (!file) {
                    error = std::string("无法读取脚本：") + value;
                    return false;
                }
                std::ostringstream buffer;
                buffer << file.rdbuf();
                source = buffer.str();
            }
            std::vector<std::string> lines;
            std::istringstream stream(source);
            std::string line;
            while (std::getline(stream, line))
                lines.push_back(line);
            for (const std::string& raw : lines) {
                const std::string command = trim(raw);
                if (command.empty() || command[0] == '#')
                    continue;
                options.actions.push_back(command);
            }
        } else if (arg == "--screenshot") {
            const char* value = next("--screenshot");
            if (!value)
                return false;
            options.screenshot = value;
        } else if (arg == "--ax") {
            const char* value = next("--ax");
            if (!value)
                return false;
            options.ax_path = value;
        } else {
            error = "未知的无头参数：" + arg;
            return false;
        }
    }
    if (options.width < 320 || options.height < 240 || options.width > 8192 || options.height > 8192) {
        error = "视口尺寸需在 320x240 到 8192x8192 之间";
        return false;
    }
    if (options.scale < 1 || options.scale > 3) {
        error = "--scale 仅支持 1、2 或 3";
        return false;
    }
    if (!options.theme.empty() && options.theme != "system" && options.theme != "light" && options.theme != "dark") {
        error = "--theme 只能是 system / light / dark";
        return false;
    }
    if (!options.screenshot.empty())
        options.actions.push_back("screenshot " + options.screenshot);
    if (!options.ax_path.empty())
        options.actions.push_back("ax " + options.ax_path);
    return true;
}

const char* roleName(ui::a11y::Role role)
{
    switch (role) {
    case ui::a11y::Role::Group: return "AXGroup";
    case ui::a11y::Role::Button: return "AXButton";
    case ui::a11y::Role::TextField: return "AXTextField";
    case ui::a11y::Role::StaticText: return "AXStaticText";
    case ui::a11y::Role::Link: return "AXLink";
    }
    return "AXGroup";
}

std::string jsonEscape(std::string_view value)
{
    std::string out;
    out.reserve(value.size() + 8);
    for (unsigned char c : value) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

bool writeAccessibilityJson(const std::string& path, int width, int height)
{
    const std::vector<ui::a11y::Node>& nodes = ui::a11y::nodes();
    std::ostringstream out;
    out << "{\n  \"width\": " << width << ", \"height\": " << height << ",\n  \"nodes\": [\n";
    for (size_t i = 0; i < nodes.size(); ++i) {
        const ui::a11y::Node& node = nodes[i];
        out << "    {\"id\": \"" << jsonEscape(node.id) << "\", \"parent\": \"" << jsonEscape(node.parent)
            << "\", \"role\": \"" << roleName(node.role) << "\", \"label\": \"" << jsonEscape(node.label)
            << "\", \"value\": \"" << jsonEscape(node.value) << "\", \"enabled\": " << (node.enabled ? "true" : "false")
            << ", \"selected\": " << (node.selected ? "true" : "false")
            << ", \"focused\": " << (node.focused ? "true" : "false")
            << ", \"frame\": [" << std::fixed << std::setprecision(1) << node.frame.x << ", " << node.frame.y << ", "
            << node.frame.w << ", " << node.frame.h << "]}";
        if (i + 1 < nodes.size())
            out << ',';
        out << '\n';
    }
    out << "  ]\n}\n";
    if (path == "-") {
        std::cout << out.str();
        std::cout.flush();
        return true;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        std::fprintf(stderr, "litebili headless: 无法写入 Accessibility 快照 %s\n", path.c_str());
        return false;
    }
    const std::string text = out.str();
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(file);
}

bool writePng(id<MTLTexture> texture, int width, int height, const std::string& path)
{
    @autoreleasepool {
        const NSUInteger bytes_per_row = static_cast<NSUInteger>(width) * 4;
        std::vector<uint8_t> bgra(static_cast<size_t>(bytes_per_row) * static_cast<size_t>(height));
        [texture getBytes:bgra.data()
              bytesPerRow:bytes_per_row
               fromRegion:MTLRegionMake2D(0, 0, static_cast<NSUInteger>(width), static_cast<NSUInteger>(height))
              mipmapLevel:0];
        std::vector<uint8_t> rgba(bgra.size());
        for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
            rgba[i] = bgra[i + 2];
            rgba[i + 1] = bgra[i + 1];
            rgba[i + 2] = bgra[i];
            rgba[i + 3] = bgra[i + 3];
        }
        CGColorSpaceRef color_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, rgba.data(), rgba.size(), nullptr);
        const CGBitmapInfo bitmap_info =
            static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big;
        CGImageRef image = CGImageCreate(static_cast<size_t>(width), static_cast<size_t>(height), 8, 32,
                                         static_cast<size_t>(bytes_per_row), color_space, bitmap_info, provider,
                                         nullptr, false, kCGRenderingIntentDefault);
        CGDataProviderRelease(provider);
        CGColorSpaceRelease(color_space);
        if (!image) {
            std::fprintf(stderr, "litebili headless: 无法创建截图位图\n");
            return false;
        }
        NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
        NSURL* url = ns_path ? [NSURL fileURLWithPath:ns_path] : nil;
        CGImageDestinationRef destination = url
            ? CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr)
            : nullptr;
        bool ok = false;
        if (destination) {
            CGImageDestinationAddImage(destination, image, nullptr);
            ok = CGImageDestinationFinalize(destination);
            CFRelease(destination);
        }
        CGImageRelease(image);
        if (!ok)
            std::fprintf(stderr, "litebili headless: 无法写入截图 %s\n", path.c_str());
        return ok;
    }
}

ImGuiKey keyFromName(const std::string& name)
{
    if (name == "enter" || name == "return") return ImGuiKey_Enter;
    if (name == "escape" || name == "esc") return ImGuiKey_Escape;
    if (name == "tab") return ImGuiKey_Tab;
    if (name == "backspace") return ImGuiKey_Backspace;
    if (name == "delete" || name == "del") return ImGuiKey_Delete;
    if (name == "up") return ImGuiKey_UpArrow;
    if (name == "down") return ImGuiKey_DownArrow;
    if (name == "left") return ImGuiKey_LeftArrow;
    if (name == "right") return ImGuiKey_RightArrow;
    if (name == "space") return ImGuiKey_Space;
    if (name == "home") return ImGuiKey_Home;
    if (name == "end") return ImGuiKey_End;
    if (name == "m") return ImGuiKey_M;
    return ImGuiKey_None;
}

std::string normalizeControlId(std::string_view raw)
{
    while (!raw.empty() && raw.front() == '#')
        raw.remove_prefix(1);
    return std::string(raw);
}

// 把 Accessibility 快照里的控件矩形换算成视口逻辑坐标中心，供真实鼠标事件命中。
bool controlCenter(const std::string& raw_id, float& x, float& y, std::string& error)
{
    const std::string id = normalizeControlId(raw_id);
    for (const ui::a11y::Node& node : ui::a11y::nodes()) {
        if (node.id != id)
            continue;
        if (!node.enabled) {
            error = "控件当前不可用：" + id;
            return false;
        }
        if (node.role == ui::a11y::Role::Group || node.role == ui::a11y::Role::StaticText) {
            error = "该语义节点不是可点击控件：" + id;
            return false;
        }
        if (node.frame.w <= 0.0f || node.frame.h <= 0.0f) {
            error = "控件没有可见区域：" + id;
            return false;
        }
        x = node.frame.x + node.frame.w * 0.5f;
        y = node.frame.y + node.frame.h * 0.5f;
        return true;
    }
    error = "当前界面找不到控件：" + id;
    return false;
}

} // namespace

int runHeadless(int argc, char** argv)
{
    HeadlessOptions options;
    std::string argument_error;
    if (!parseArguments(argc, argv, options, argument_error)) {
        std::fprintf(stderr, "litebili headless: %s\n", argument_error.c_str());
        return 2;
    }
    if (options.help) {
        printHeadlessUsage();
        return 0;
    }

    @autoreleasepool {
        // 仅初始化 NSApplication 以复用系统字体 / 外观查询；不创建窗口、不进入事件循环、不在 Dock 出现。
        NSApplication* application = [NSApplication sharedApplication];
        [application setActivationPolicy:NSApplicationActivationPolicyProhibited];

        bool temporary_data_dir = false;
        std::string data_dir = options.data_dir;
        if (data_dir.empty()) {
            std::error_code ec;
            const std::filesystem::path base = std::filesystem::temp_directory_path(ec);
            if (ec) {
                std::fprintf(stderr, "litebili headless: 无法定位临时目录\n");
                return 1;
            }
            std::string pattern = (base / "litebili-headless-XXXXXX").string();
            std::vector<char> buffer(pattern.begin(), pattern.end());
            buffer.push_back('\0');
            if (!::mkdtemp(buffer.data())) {
                std::fprintf(stderr, "litebili headless: 无法创建隔离数据目录\n");
                return 1;
            }
            data_dir = buffer.data();
            temporary_data_dir = true;
        } else {
            std::error_code ec;
            std::filesystem::create_directories(data_dir, ec);
            if (ec) {
                std::fprintf(stderr, "litebili headless: 无法创建数据目录 %s\n", data_dir.c_str());
                return 1;
            }
        }

        AppearanceMode mode = loadAppearancePreferences(data_dir);
        if (!options.theme.empty()) {
            if (options.theme == "light")
                mode = AppearanceMode::Light;
            else if (options.theme == "dark")
                mode = AppearanceMode::Dark;
            else
                mode = AppearanceMode::System;
        }
        platform::applyApplicationAppearance(mode);
        const bool system_dark = platform::applicationUsesDarkAppearance();
        const bool dark = mode == AppearanceMode::Dark || (mode == AppearanceMode::System && system_dark);
        ui::setTheme(dark ? ui::Theme::Dark : ui::Theme::Light);

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::fprintf(stderr, "litebili headless: Metal 不可用\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [device newCommandQueue];
        if (!queue) {
            std::fprintf(stderr, "litebili headless: 无法创建 Metal 命令队列\n");
            return 1;
        }

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.BackendPlatformName = "litebili_headless";
        ui::configureImGuiStyle();
        if (!ImGui_ImplMetal_Init(device)) {
            std::fprintf(stderr, "litebili headless: Metal 渲染后端初始化失败\n");
            ImGui::DestroyContext();
            return 1;
        }

        const int width = options.width;
        const int height = options.height;
        const int scale = options.scale;
        const int fb_width = width * scale;
        const int fb_height = height * scale;

        MTLTextureDescriptor* texture_descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                               width:static_cast<NSUInteger>(fb_width)
                                                              height:static_cast<NSUInteger>(fb_height)
                                                           mipmapped:NO];
        texture_descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        texture_descriptor.storageMode = MTLStorageModeShared;
        id<MTLTexture> target = [device newTextureWithDescriptor:texture_descriptor];
        if (!target) {
            std::fprintf(stderr, "litebili headless: 无法创建离屏渲染目标\n");
            ImGui_ImplMetal_Shutdown();
            ImGui::DestroyContext();
            return 1;
        }
        MTLRenderPassDescriptor* render_pass = [MTLRenderPassDescriptor renderPassDescriptor];
        render_pass.colorAttachments[0].texture = target;
        render_pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        render_pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        render_pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);

        const FontPreferences font_preferences = loadFontPreferences(data_dir);
        ui::Fonts fonts = ui::loadFonts(font_preferences);
        if (!fonts.regular || !fonts.bold) {
            std::fprintf(stderr, "litebili headless: 字体加载失败\n");
            ImGui_ImplMetal_Shutdown();
            ImGui::DestroyContext();
            return 1;
        }

        std::unique_ptr<TextureCache> textures = std::make_unique<TextureCache>((__bridge void*)device);
        AppOptions app_options;
        app_options.show_placeholders = options.placeholders;
        app_options.appearance_mode = mode;
        app_options.data_dir = data_dir;
        app_options.enable_control_server = false;
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
        app_options.debug_mode = options.debug_mode;
#endif
        std::unique_ptr<App> app = std::make_unique<App>(*textures, fonts, font_preferences, app_options);

        using Clock = std::chrono::steady_clock;
        auto last_frame = Clock::now();
        uint64_t frame_count = 0;
        float mouse_x = -10000.0f;
        float mouse_y = -10000.0f;
        bool mouse_down = false;
        bool wheel_pending = false;
        float wheel_y = 0.0f;
        std::string pending_chars;
        bool render_failed = false;

        auto pumpFrame = [&]() {
            if (render_failed)
                return;
            const auto now = Clock::now();
            float delta = std::chrono::duration<float>(now - last_frame).count();
            last_frame = now;
            if (frame_count == 0)
                delta = 1.0f / 60.0f;
            delta = std::clamp(delta, 1.0f / 240.0f, 1.0f / 15.0f);
            io.DeltaTime = delta;
            io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
            io.DisplayFramebufferScale = ImVec2(static_cast<float>(scale), static_cast<float>(scale));
            io.AddMousePosEvent(mouse_x, mouse_y);
            io.AddMouseButtonEvent(0, mouse_down);
            if (wheel_pending) {
                io.AddMouseWheelEvent(0.0f, wheel_y);
                wheel_pending = false;
            }
            if (!pending_chars.empty()) {
                io.AddInputCharactersUTF8(pending_chars.c_str());
                pending_chars.clear();
            }
            render_pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
            ImGui_ImplMetal_NewFrame(render_pass);
            ImGui::NewFrame();
            app->update();
            ImGui::Render();

            id<MTLCommandBuffer> command_buffer = [queue commandBuffer];
            id<MTLRenderCommandEncoder> encoder = [command_buffer renderCommandEncoderWithDescriptor:render_pass];
            ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), command_buffer, encoder);
            [encoder endEncoding];
            [command_buffer commit];
            [command_buffer waitUntilCompleted];
            if (command_buffer.status != MTLCommandBufferStatusCompleted) {
                std::fprintf(stderr, "litebili headless: Metal 帧提交失败\n");
                render_failed = true;
                return;
            }

            FontPreferences reload;
            if (app->takeFontReload(reload)) {
                ui::Fonts reloaded = ui::loadFonts(reload);
                app->applyFonts(reloaded);
            }
            ++frame_count;
        };

        auto waitMs = [&](double milliseconds) {
            if (milliseconds <= 0.0) {
                pumpFrame();
                return;
            }
            const auto deadline = Clock::now() + std::chrono::microseconds(static_cast<long long>(milliseconds * 1000.0));
            do {
                pumpFrame();
                const auto now = Clock::now();
                if (now >= deadline)
                    break;
                const auto next = std::min(deadline, Clock::now() + std::chrono::milliseconds(16));
                std::this_thread::sleep_until(next);
            } while (true);
        };

        auto click = [&](float x, float y) {
            mouse_x = x;
            mouse_y = y;
            pumpFrame(); // 移动到位并 hover
            mouse_down = true;
            pumpFrame(); // 按下
            mouse_down = false;
            pumpFrame(); // 松开：ImGui 在 release 帧触发 pressed
            pumpFrame(); // 处理后的界面状态
        };

        auto pressKey = [&](ImGuiKey key) {
            if (key == ImGuiKey_None)
                return;
            io.AddKeyEvent(key, true);
            pumpFrame();
            io.AddKeyEvent(key, false);
            pumpFrame();
            pumpFrame();
        };

        bool script_ok = true;
        // 预热两帧：完成字体图集上传与首帧布局，再开始计时 / 执行动作。
        pumpFrame();
        pumpFrame();
        if (!render_failed && options.initial_wait_ms > 0)
            waitMs(static_cast<double>(options.initial_wait_ms));

        for (size_t command_index = 0; command_index < options.actions.size() && script_ok && !render_failed;
             ++command_index) {
            const std::string& line = options.actions[command_index];
            const std::vector<std::string> tokens = tokenize(line);
            if (tokens.empty())
                continue;
            const std::string& command = tokens[0];
            if (command == "wait" || command == "sleep") {
                if (tokens.size() < 2) {
                    script_ok = false;
                    break;
                }
                double amount = 0.0;
                if (parseFloat(tokens[1], amount)) {
                    if (!tokens[1].empty() && tokens[1].back() == 's')
                        waitMs(amount * 1000.0);
                    else
                        waitMs(amount);
                } else {
                    script_ok = false;
                }
            } else if ((command == "click" && tokens.size() == 2) || (command == "click-id" && tokens.size() >= 2)) {
                float x = 0.0f;
                float y = 0.0f;
                std::string target_error;
                if (controlCenter(tokens[1], x, y, target_error)) {
                    click(x, y);
                } else {
                    std::fprintf(stderr, "litebili headless: %s\n", target_error.c_str());
                    script_ok = false;
                }
            } else if (command == "click" && tokens.size() >= 3) {
                double x = 0.0;
                double y = 0.0;
                if (parseFloat(tokens[1], x) && parseFloat(tokens[2], y)) {
                    click(static_cast<float>(x), static_cast<float>(y));
                } else {
                    std::fprintf(stderr, "litebili headless: click 需要 X Y 或一个控件 ID：%s\n", line.c_str());
                    script_ok = false;
                }
            } else if (command == "move" && tokens.size() >= 3) {
                double x = 0.0;
                double y = 0.0;
                if (parseFloat(tokens[1], x) && parseFloat(tokens[2], y)) {
                    mouse_x = static_cast<float>(x);
                    mouse_y = static_cast<float>(y);
                    pumpFrame();
                    pumpFrame();
                } else {
                    script_ok = false;
                }
            } else if (command == "wheel" && tokens.size() >= 4) {
                double x = 0.0;
                double y = 0.0;
                double dy = 0.0;
                if (parseFloat(tokens[1], x) && parseFloat(tokens[2], y) && parseFloat(tokens[3], dy)) {
                    mouse_x = static_cast<float>(x);
                    mouse_y = static_cast<float>(y);
                    pumpFrame();
                    wheel_y = static_cast<float>(dy);
                    wheel_pending = true;
                    pumpFrame();
                    pumpFrame();
                } else {
                    script_ok = false;
                }
            } else if (command == "press" && tokens.size() >= 2) {
                ui::a11y::requestPress(tokens[1]);
                pumpFrame();
                pumpFrame();
            } else if (command == "set" && tokens.size() >= 3) {
                ui::a11y::requestValue(tokens[1], joinFrom(tokens, 2));
                pumpFrame();
                pumpFrame();
            } else if (command == "type" && tokens.size() >= 2) {
                pending_chars += joinFrom(tokens, 1);
                pumpFrame();
                pumpFrame();
            } else if (command == "key" && tokens.size() >= 2) {
                const ImGuiKey key = keyFromName(tokens[1]);
                if (key == ImGuiKey_None) {
                    std::fprintf(stderr, "litebili headless: 未知按键 %s\n", tokens[1].c_str());
                    script_ok = false;
                } else {
                    pressKey(key);
                }
            } else if (command == "screenshot" && tokens.size() >= 2) {
                if (!writePng(target, fb_width, fb_height, joinFrom(tokens, 1)))
                    script_ok = false;
            } else if (command == "ax" && tokens.size() >= 2) {
                if (!writeAccessibilityJson(joinFrom(tokens, 1), width, height))
                    script_ok = false;
            } else if (command == "print") {
                std::cout << joinFrom(tokens, 1) << '\n';
            } else {
                std::fprintf(stderr, "litebili headless: 无法解析动作：%s\n", line.c_str());
                script_ok = false;
            }
        }

        app.reset();
        textures.reset();
        ImGui_ImplMetal_Shutdown();
        ImGui::DestroyContext();

        if (temporary_data_dir) {
            std::error_code ec;
            std::filesystem::remove_all(data_dir, ec);
        }
        if (render_failed)
            return 1;
        return script_ok ? 0 : 2;
    }
}
