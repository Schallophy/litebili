#define GLFW_EXPOSE_NATIVE_COCOA

#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "app.h"
#include "control.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_metal.h"
#include "platform.h"
#include "texture_cache.h"
#include "ui_kit.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

void glfwErrorCallback(int error, const char* description)
{
    std::fprintf(stderr, "glfw error %d: %s\n", error, description ? description : "(null)");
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

void printControlUsage()
{
    std::fprintf(stderr,
                 "用法：litebili --ctl placeholders [on|off|toggle]\n"
                 "  对正在运行的实例切换视频卡片占位图\n");
}

int runControlCli(int argc, char** argv)
{
    if (argc < 3) {
        printControlUsage();
        return 2;
    }
    const std::string action = argv[2];
    if (action != "placeholders") {
        printControlUsage();
        return 2;
    }

    std::string command = "placeholders";
    if (argc == 4) {
        const std::string value = argv[3];
        if (value == "on" || value == "off")
            command += " " + value;
        else if (value == "toggle")
            command += " toggle";
        else {
            printControlUsage();
            return 2;
        }
    } else if (argc > 4) {
        printControlUsage();
        return 2;
    }

    std::string response;
    std::string error;
    if (!sendControlCommand(controlSocketPath(), command, response, error)) {
        std::fprintf(stderr, "litebili: %s\n", error.c_str());
        return 1;
    }

    if (command == "placeholders on")
        std::printf("占位图模式：开\n");
    else if (command == "placeholders off")
        std::printf("占位图模式：关\n");
    else
        std::printf("已切换占位图模式\n");
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc > 1) {
        if (std::string(argv[1]) == "--ctl")
            return runControlCli(argc, argv);
        std::fprintf(stderr, "litebili: 未知参数 %s\n", argv[1]);
        printControlUsage();
        return 2;
    }

    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit())
        return 1;

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    int work_x = 0, work_y = 0, work_w = 1440, work_h = 900;
    if (monitor)
        glfwGetMonitorWorkarea(monitor, &work_x, &work_y, &work_w, &work_h);

    const int window_w = std::clamp(std::min(1360, work_w - 48), 960, 1400);
    const int window_h = std::clamp(std::min(850, work_h - 34), 640, 900);

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
    GLFWwindow* window = glfwCreateWindow(window_w, window_h, "LiteBili", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    glfwSetWindowSizeLimits(window, 1060, 680, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSetWindowPos(window, work_x + std::max(0, (work_w - window_w) / 2),
                     work_y + std::max(0, (work_h - window_h) / 2));

    NSWindow* ns_window = glfwGetCocoaWindow(window);
    ns_window.title = @"LiteBili";
    ns_window.titleVisibility = NSWindowTitleHidden;
    ns_window.titlebarAppearsTransparent = YES;
    ns_window.styleMask |= NSWindowStyleMaskFullSizeContentView;
    ns_window.backgroundColor = [NSColor colorWithSRGBRed:17.0 / 255.0 green:23.0 / 255.0 blue:34.0 / 255.0 alpha:1.0];
    ns_window.movableByWindowBackground = NO;
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    if (std::getenv("LITEBILI_NO_ACTIVATE") == nullptr)
        [NSApp activateIgnoringOtherApps:YES];

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
        std::fprintf(stderr, "litebili: Metal is not available on this Mac\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    id<MTLCommandQueue> command_queue = [device newCommandQueue];
    if (!command_queue) {
        std::fprintf(stderr, "litebili: failed to create a Metal command queue\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.opaque = YES;
    layer.contentsScale = ns_window.backingScaleFactor;
    layer.maximumDrawableCount = 2; // 双缓冲即可，减少一个全屏 drawable（约 16 MB）
    ns_window.contentView.wantsLayer = YES;
    ns_window.contentView.layer = layer;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    configureImGuiStyle();

    ImGui_ImplGlfw_InitForOther(window, true);
    ImGui_ImplMetal_Init(device);

    const FontPreferences font_preferences = loadFontPreferences(platform::appSupportDir());
    ui::Fonts fonts = ui::loadFonts(font_preferences);
    if (!fonts.regular || !fonts.bold) {
        std::fprintf(stderr, "litebili: failed to load fonts\n");
        ImGui_ImplMetal_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    MTLRenderPassDescriptor* render_pass = [MTLRenderPassDescriptor renderPassDescriptor];
    render_pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    render_pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    render_pass.colorAttachments[0].clearColor = MTLClearColorMake(17.0 / 255.0, 23.0 / 255.0, 34.0 / 255.0, 1.0);

    @autoreleasepool {
        TextureCache textures((__bridge void*)device);
        App app(textures, fonts, font_preferences);

        while (!glfwWindowShouldClose(window)) {
            @autoreleasepool {
                glfwPollEvents();
                if (glfwWindowShouldClose(window))
                    break;

                // 窗口被遮挡、隐藏或最小化时不进入 Metal 绘制：nextDrawable 可能长时间等待，
                // 阻塞 Dock / 菜单栏的退出事件以及后台网络结果处理。等事件唤醒即可。
                const bool window_visible = (ns_window.occlusionState & NSWindowOcclusionStateVisible) != 0;
                if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || ns_window.miniaturized
                    || glfwGetWindowAttrib(window, GLFW_VISIBLE) == 0 || [NSApp isHidden] || !window_visible) {
                    glfwWaitEventsTimeout(0.05);
                    continue;
                }

                int fb_width = 0, fb_height = 0;
                glfwGetFramebufferSize(window, &fb_width, &fb_height);
                if (fb_width <= 0 || fb_height <= 0) {
                    glfwWaitEventsTimeout(0.02);
                    continue;
                }

                layer.drawableSize = CGSizeMake(fb_width, fb_height);
                layer.contentsScale = ns_window.backingScaleFactor;
                id<CAMetalDrawable> drawable = [layer nextDrawable];
                if (!drawable) {
                    glfwWaitEventsTimeout(0.01);
                    continue;
                }

                id<MTLCommandBuffer> command_buffer = [command_queue commandBuffer];
                render_pass.colorAttachments[0].texture = drawable.texture;
                id<MTLRenderCommandEncoder> encoder = [command_buffer renderCommandEncoderWithDescriptor:render_pass];
                [encoder pushDebugGroup:@"litebili"];

                ImGui_ImplMetal_NewFrame(render_pass);
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
                app.update();
                ImGui::Render();
                ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), command_buffer, encoder);

                [encoder popDebugGroup];
                [encoder endEncoding];
                [command_buffer presentDrawable:drawable];
                [command_buffer commit];

                FontPreferences reload_preferences;
                if (app.takeFontReload(reload_preferences)) {
                    ui::Fonts reloaded = ui::loadFonts(reload_preferences);
                    app.applyFonts(reloaded);
                }
            }
        }
    }

    ImGui_ImplMetal_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
