#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include "app.h"
#include "accessibility.h"
#include "control.h"
#include "headless.h"
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "imgui_impl_osx.h"
#include "platform.h"
#include "texture_cache.h"
#include "ui_kit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

@class LiteBiliView;

// 自绘的 ImGui 控件不会自动出现在 macOS Accessibility 树里。
// 每个原生元素只保存稳定 ID；AXPress / AXSetValue 排队后由下一帧真实控件消费。
@interface LiteBiliAXElement : NSAccessibilityElement
@property (nonatomic, copy) NSString* actionId;
@property (nonatomic, assign) BOOL editable;
- (void)setPublishedValue:(NSString*)value;
@end

@implementation LiteBiliAXElement

- (BOOL)isAccessibilityElement
{
    return YES;
}

- (void)setAccessibilityValue:(id)value
{
    // AXSetValue 是外部写入：只排队，下一帧由真实输入框消费。
    if (self.editable && [value isKindOfClass:[NSString class]] && self.actionId.length > 0) {
        ui::a11y::requestValue(self.actionId.UTF8String, [(NSString*)value UTF8String]);
        return;
    }
    [super setAccessibilityValue:value];
}

// 发布快照时写回展示值，不能走上面的外部写入入口。
- (void)setPublishedValue:(NSString*)value
{
    [super setAccessibilityValue:value];
}

@end

// 只有按钮和链接继承这一层，因此静态文本 / 分组不会对外宣称支持 AXPress。
@interface LiteBiliAXPressableElement : LiteBiliAXElement
@end

@implementation LiteBiliAXPressableElement

- (NSArray<NSString*>*)accessibilityActionNames
{
    return @[NSAccessibilityPressAction];
}

- (BOOL)accessibilityPerformPress
{
    if (self.actionId.length == 0)
        return NO;
    ui::a11y::requestPress(self.actionId.UTF8String);
    return YES;
}

- (void)accessibilityPerformAction:(NSString*)action
{
    if ([action isEqualToString:NSAccessibilityPressAction])
        [self accessibilityPerformPress];
}

@end

namespace {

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

#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
bool gLaunchDebugMode = false;
#endif

struct NativeContext {
    NSWindow* window = nil;
    LiteBiliView* view = nil;
    CAMetalLayer* layer = nil;
    id<MTLCommandQueue> queue = nil;
    MTLRenderPassDescriptor* render_pass = nil;
    std::unique_ptr<TextureCache> textures;
    std::unique_ptr<App> app;
    bool rendering = false;
    bool ready = false;
    bool imgui_context = false;
    bool metal_backend = false;
    bool osx_backend = false;
    bool started = false;
};

void renderNativeFrame(NativeContext* context);

} // namespace

@interface LiteBiliView : NSView <CALayerDelegate>
@property (nonatomic, assign) NativeContext* nativeContext;
@property (nonatomic, strong) NSMutableDictionary<NSString*, LiteBiliAXElement*>* axCache;
@property (nonatomic, strong) NSArray<LiteBiliAXElement*>* axChildren;
@end

@implementation LiteBiliView

- (CALayer*)makeBackingLayer
{
    return [CAMetalLayer layer];
}

- (BOOL)isOpaque
{
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent*)event
{
    // 非活动窗口的第一次点击既激活窗口，也直接交给 ImGui 命中控件，不需要先点一次“取焦点”。
    (void)event;
    return YES;
}

- (BOOL)isAccessibilityElement
{
    return YES;
}

- (NSString*)accessibilityRole
{
    return NSAccessibilityGroupRole;
}

- (NSString*)accessibilityLabel
{
    return @"LiteBili";
}

- (NSString*)accessibilityIdentifier
{
    return @"litebili.window";
}

- (NSArray<LiteBiliAXElement*>*)accessibilityChildren
{
    return self.axChildren ?: @[];
}

- (void)displayLayer:(CALayer*)layer
{
    (void)layer;
    if (self.nativeContext)
        renderNativeFrame(self.nativeContext);
}

- (void)mouseDown:(NSEvent*)event
{
    // 透明标题栏被全尺寸内容视图覆盖；顶部 28pt 仍按系统“双击标题栏”偏好处理。
    constexpr CGFloat kTitlebarHeight = 28.0;
    const NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (event.clickCount == 2 && point.y >= NSHeight(self.bounds) - kTitlebarHeight) {
        NSString* action = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleActionOnDoubleClick"];
        if ([action isEqualToString:@"Minimize"]) {
            [self.window performMiniaturize:nil];
        } else if (![action isEqualToString:@"None"]) {
            [self.window performZoom:nil];
        }
        return;
    }
    // 鼠标输入由 ImGui_ImplOSX 的本地事件监听处理；不调用 super，避免原生视图抢走键盘焦点。
}

- (void)setFrameSize:(NSSize)newSize
{
    [super setFrameSize:newSize];
    NativeContext* context = self.nativeContext;
    if (!context || !context->layer || !self.window)
        return;
    context->layer.contentsScale = self.window.backingScaleFactor;
    context->layer.drawableSize = [self convertSizeToBacking:newSize];
}

- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    NativeContext* context = self.nativeContext;
    if (!context || !context->layer || !self.window)
        return;
    context->layer.contentsScale = self.window.backingScaleFactor;
    context->layer.drawableSize = [self convertSizeToBacking:self.bounds.size];
}

@end

namespace {

NSColor* nativeColor(ImU32 color)
{
    return [NSColor colorWithSRGBRed:((color >> IM_COL32_R_SHIFT) & 0xFF) / 255.0
                               green:((color >> IM_COL32_G_SHIFT) & 0xFF) / 255.0
                                blue:((color >> IM_COL32_B_SHIFT) & 0xFF) / 255.0
                               alpha:((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0];
}

MTLClearColor clearColor(ImU32 color)
{
    return MTLClearColorMake(((color >> IM_COL32_R_SHIFT) & 0xFF) / 255.0,
                             ((color >> IM_COL32_G_SHIFT) & 0xFF) / 255.0,
                             ((color >> IM_COL32_B_SHIFT) & 0xFF) / 255.0, 1.0);
}

NSString* accessibilityRole(ui::a11y::Role role)
{
    switch (role) {
    case ui::a11y::Role::Group: return NSAccessibilityGroupRole;
    case ui::a11y::Role::Button: return NSAccessibilityButtonRole;
    case ui::a11y::Role::TextField: return NSAccessibilityTextFieldRole;
    case ui::a11y::Role::StaticText: return NSAccessibilityStaticTextRole;
    case ui::a11y::Role::Link: return NSAccessibilityLinkRole;
    }
    return NSAccessibilityGroupRole;
}

void publishAccessibility(NativeContext* context)
{
    LiteBiliView* view = context ? context->view : nil;
    NSWindow* window = context ? context->window : nil;
    if (!view || !window)
        return;
    if (!view.axCache)
        view.axCache = [NSMutableDictionary dictionary];

    const std::vector<ui::a11y::Node>& nodes = ui::a11y::nodes();
    NSMutableDictionary<NSString*, LiteBiliAXElement*>* next =
        [NSMutableDictionary dictionaryWithCapacity:nodes.size()];
    NSMutableArray<LiteBiliAXElement*>* root = [NSMutableArray arrayWithCapacity:nodes.size()];
    NSMutableDictionary<NSString*, NSMutableArray<LiteBiliAXElement*>*>* childLists =
        [NSMutableDictionary dictionaryWithCapacity:nodes.size()];
    const CGFloat height = view.bounds.size.height;

    for (const ui::a11y::Node& node : nodes) {
        NSString* key = [NSString stringWithUTF8String:node.id.c_str()];
        if (!key || next[key] != nil)
            continue;
        const bool pressable = (node.role == ui::a11y::Role::Button || node.role == ui::a11y::Role::Link) && node.enabled;
        LiteBiliAXElement* element = view.axCache[key];
        if (!element || pressable != [element isKindOfClass:[LiteBiliAXPressableElement class]]) {
            element = pressable ? [[LiteBiliAXPressableElement alloc] init] : [[LiteBiliAXElement alloc] init];
        }
        next[key] = element;
        childLists[key] = [NSMutableArray array];

        element.actionId = key;
        element.accessibilityRole = accessibilityRole(node.role);
        element.accessibilityIdentifier = key;
        element.editable = node.role == ui::a11y::Role::TextField && node.editable && node.enabled;

        NSString* label = node.label.empty() ? nil : [NSString stringWithUTF8String:node.label.c_str()];
        NSString* value = node.value.empty() ? nil : [NSString stringWithUTF8String:node.value.c_str()];
        NSString* help = node.help.empty() ? nil : [NSString stringWithUTF8String:node.help.c_str()];
        element.accessibilityLabel = label;
        element.accessibilityTitle = (node.role == ui::a11y::Role::StaticText) ? nil : label;
        [element setPublishedValue:value];
        element.accessibilityHelp = help;
        element.accessibilityEnabled = @(node.enabled);
        element.accessibilitySelected = @(node.selected);

        // ImGui 使用左上原点的视口点坐标；AXFrame 使用主屏左下原点的屏幕点坐标。
        NSRect local = NSMakeRect(node.frame.x, height - node.frame.y - node.frame.h, node.frame.w, node.frame.h);
        NSRect in_window = [view convertRect:local toView:nil];
        element.accessibilityFrame = [window convertRectToScreen:in_window];
    }

    // 第二遍建立 parent / children：控件必须挂在语义分组下，分组再挂到根视图。
    for (const ui::a11y::Node& node : nodes) {
        NSString* key = [NSString stringWithUTF8String:node.id.c_str()];
        LiteBiliAXElement* element = key ? next[key] : nil;
        if (!element)
            continue;
        LiteBiliAXElement* parent = nil;
        if (!node.parent.empty()) {
            NSString* parent_key = [NSString stringWithUTF8String:node.parent.c_str()];
            parent = parent_key ? next[parent_key] : nil;
        }
        if (parent) {
            [childLists[parent.actionId] addObject:element];
            element.accessibilityParent = parent;
        } else {
            [root addObject:element];
            element.accessibilityParent = view;
        }
    }
    for (NSString* key in next) {
        next[key].accessibilityChildren = childLists[key];
    }
    view.axChildren = root;
    view.axCache = next;
}

bool canRender(const NativeContext& context)
{
    NSWindow* window = context.window;
    if (!context.ready || !context.app || !context.view || !context.layer || !context.render_pass)
        return false;
    if (!window || !window.visible || window.miniaturized || [NSApp isHidden])
        return false;
    return (window.occlusionState & NSWindowOcclusionStateVisible) != 0;
}

// 每帧从 WindowServer 读取真实指针位置。应用失焦时 ImGui 收不到本窗口的 mouseMoved，
// 这里在指针确实位于本窗口最上层时持续喂给 ImGui，离开或被其他窗口遮挡则移出视口。
void syncNativePointer(NSWindow* window, NSView* view)
{
    if (!window || !view)
        return;
    ImGuiIO& io = ImGui::GetIO();
    const NSPoint screen_point = [NSEvent mouseLocation];
    const NSInteger top_window = [NSWindow windowNumberAtPoint:screen_point belowWindowWithWindowNumber:0];
    if (top_window != window.windowNumber) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        return;
    }
    NSPoint point = [window convertPointFromScreen:screen_point];
    point = [view convertPoint:point fromView:nil];
    const float x = static_cast<float>(point.x);
    const float y = view.isFlipped ? static_cast<float>(point.y)
                                   : static_cast<float>(view.bounds.size.height - point.y);
    io.AddMousePosEvent(x, y);
}

void renderNativeFrame(NativeContext* context)
{
    if (!context || context->rendering || !canRender(*context))
        return;

    NSWindow* window = context->window;
    NSView* view = context->view;
    const NSRect backing = [view convertRectToBacking:view.bounds];
    const int fb_width = static_cast<int>(std::lround(backing.size.width));
    const int fb_height = static_cast<int>(std::lround(backing.size.height));
    if (fb_width <= 0 || fb_height <= 0)
        return;

    context->rendering = true;
    CAMetalLayer* layer = context->layer;
    const BOOL live_resize = window.inLiveResize;
    layer.contentsScale = window.backingScaleFactor;
    layer.drawableSize = CGSizeMake(fb_width, fb_height);
    layer.presentsWithTransaction = live_resize;
    id<CAMetalDrawable> drawable = [layer nextDrawable];
    id<MTLCommandBuffer> command_buffer = drawable ? [context->queue commandBuffer] : nil;
    if (!drawable || !command_buffer) {
        context->rendering = false;
        return;
    }

    context->render_pass.colorAttachments[0].texture = drawable.texture;
    context->render_pass.colorAttachments[0].clearColor = clearColor(ui::color::RailBg);
    context->window.backgroundColor = nativeColor(ui::color::RailBg);
    id<MTLRenderCommandEncoder> encoder = [command_buffer renderCommandEncoderWithDescriptor:context->render_pass];
    [encoder pushDebugGroup:@"LiteBili"];
    ImGui_ImplMetal_NewFrame(context->render_pass);
    ImGui_ImplOSX_NewFrame(view);
    syncNativePointer(window, view);
    ImGui::NewFrame();
    context->app->update();
    publishAccessibility(context);
    ImGui::Render();
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), command_buffer, encoder);
    [encoder popDebugGroup];
    [encoder endEncoding];
    if (live_resize) {
        // Core Animation 事务内同步：先提交并等待调度，再直接 present drawable。
        [command_buffer commit];
        [command_buffer waitUntilScheduled];
        [drawable present];
    } else {
        [command_buffer presentDrawable:drawable];
        [command_buffer commit];
    }

    FontPreferences reload_preferences;
    if (context->app->takeFontReload(reload_preferences)) {
        ui::Fonts reloaded = ui::loadFonts(reload_preferences);
        context->app->applyFonts(reloaded);
    }
    context->rendering = false;
}

void installMainMenu()
{
    NSMenu* main_menu = [[NSMenu alloc] init];
    NSMenuItem* app_item = [[NSMenuItem alloc] init];
    NSMenu* app_menu = [[NSMenu alloc] initWithTitle:@"LiteBili"];
    NSMenuItem* hide_item = [[NSMenuItem alloc] initWithTitle:@"隐藏 LiteBili"
                                                       action:@selector(hide:)
                                                keyEquivalent:@"h"];
    NSMenuItem* quit_item = [[NSMenuItem alloc] initWithTitle:@"退出 LiteBili"
                                                        action:@selector(terminate:)
                                                 keyEquivalent:@"q"];
    [app_menu addItem:hide_item];
    [app_menu addItem:[NSMenuItem separatorItem]];
    [app_menu addItem:quit_item];
    [app_item setSubmenu:app_menu];
    [main_menu addItem:app_item];

    NSMenuItem* file_item = [[NSMenuItem alloc] init];
    NSMenu* file_menu = [[NSMenu alloc] initWithTitle:@"文件"];
    NSMenuItem* close_item = [[NSMenuItem alloc] initWithTitle:@"关闭窗口"
                                                         action:@selector(performClose:)
                                                  keyEquivalent:@"w"];
    [file_menu addItem:close_item];
    [file_item setSubmenu:file_menu];
    [main_menu addItem:file_item];
    [NSApp setMainMenu:main_menu];
}

bool startApplication(NativeContext& context, id<NSWindowDelegate> window_delegate)
{
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    installMainMenu();

    const AppearanceMode appearance_mode = loadAppearancePreferences(platform::appSupportDir());
    platform::applyApplicationAppearance(appearance_mode);
    const bool system_dark = platform::applicationUsesDarkAppearance();
    const bool use_dark = appearance_mode == AppearanceMode::Dark
        || (appearance_mode == AppearanceMode::System && system_dark);
    ui::setTheme(use_dark ? ui::Theme::Dark : ui::Theme::Light);

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
        std::fprintf(stderr, "LiteBili: Metal is not available on this Mac\n");
        return false;
    }
    id<MTLCommandQueue> command_queue = [device newCommandQueue];
    if (!command_queue) {
        std::fprintf(stderr, "LiteBili: failed to create a Metal command queue\n");
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    context.imgui_context = true;
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ui::configureImGuiStyle();

    if (!ImGui_ImplMetal_Init(device)) {
        std::fprintf(stderr, "LiteBili: failed to initialize the Metal renderer\n");
        return false;
    }
    context.metal_backend = true;

    const FontPreferences font_preferences = loadFontPreferences(platform::appSupportDir());
    ui::Fonts fonts = ui::loadFonts(font_preferences);
    if (!fonts.regular || !fonts.bold) {
        std::fprintf(stderr, "LiteBili: failed to load fonts\n");
        return false;
    }

    NSScreen* screen = [NSScreen mainScreen];
    const NSRect work = screen ? screen.visibleFrame : NSMakeRect(0.0, 0.0, 1440.0, 900.0);
    const int work_w = static_cast<int>(work.size.width);
    const int work_h = static_cast<int>(work.size.height);
    const int window_w = std::clamp(std::min(1360, work_w - 48), 960, 1400);
    const int window_h = std::clamp(std::min(850, work_h - 34), 640, 900);
    const NSRect frame = NSMakeRect(work.origin.x + std::max(0.0, (work.size.width - window_w) * 0.5),
                                    work.origin.y + std::max(0.0, (work.size.height - window_h) * 0.5),
                                    window_w, window_h);

    const NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
        | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0.0, 0.0, window_w, window_h)
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    if (!window) {
        std::fprintf(stderr, "LiteBili: failed to create the window\n");
        return false;
    }
    [window setFrame:frame display:NO];
    window.title = @"LiteBili";
    window.titleVisibility = NSWindowTitleHidden;
    window.titlebarAppearsTransparent = YES;
    window.backgroundColor = nativeColor(ui::color::RailBg);
    window.movableByWindowBackground = NO;
    window.acceptsMouseMovedEvents = YES;
    [window setMinSize:NSMakeSize(1060.0, 680.0)];
    [window setDelegate:window_delegate];
    [window setReleasedWhenClosed:NO];

    LiteBiliView* view = [[LiteBiliView alloc] initWithFrame:NSMakeRect(0.0, 0.0, window_w, window_h)];
    view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;
    view.wantsLayer = YES;
    CAMetalLayer* layer = (CAMetalLayer*)view.layer;
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.opaque = YES;
    layer.contentsScale = window.backingScaleFactor;
    layer.maximumDrawableCount = 2; // 双缓冲即可，减少一个全屏 drawable（约 16 MB）
    layer.allowsNextDrawableTimeout = NO;
    layer.delegate = view;
    layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    layer.needsDisplayOnBoundsChange = YES;
    layer.contentsGravity = kCAGravityTopLeft;
    [window setContentView:view];

    MTLRenderPassDescriptor* render_pass = [MTLRenderPassDescriptor renderPassDescriptor];
    render_pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    render_pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    render_pass.colorAttachments[0].clearColor = clearColor(ui::color::RailBg);

    context.window = window;
    context.view = view;
    context.layer = layer;
    context.queue = command_queue;
    context.render_pass = render_pass;
    view.nativeContext = &context;
    context.textures = std::make_unique<TextureCache>((__bridge void*)device);
    AppOptions app_options;
    app_options.appearance_mode = appearance_mode;
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
    const char* debug_env = std::getenv("LITEBILI_DEBUG");
    app_options.debug_mode = gLaunchDebugMode || (debug_env && std::string(debug_env) == "1");
#endif
    context.app = std::make_unique<App>(*context.textures, fonts, font_preferences, app_options);
    context.app->attachVideoHost((__bridge void*)view);

    if (!ImGui_ImplOSX_Init(view)) {
        std::fprintf(stderr, "LiteBili: failed to initialize the AppKit input backend\n");
        return false;
    }
    context.osx_backend = true;
    context.ready = true;
    context.started = true;

    [window makeKeyAndOrderFront:nil];
    if (std::getenv("LITEBILI_NO_ACTIVATE") == nullptr)
        [NSApp activateIgnoringOtherApps:YES];
    renderNativeFrame(&context);
    return true;
}

void shutdownApplication(NativeContext& context)
{
    context.ready = false;
    context.app.reset();
    context.textures.reset();
    if (context.osx_backend) {
        ImGui_ImplOSX_Shutdown();
        context.osx_backend = false;
    }
    if (context.metal_backend) {
        ImGui_ImplMetal_Shutdown();
        context.metal_backend = false;
    }
    if (context.imgui_context) {
        ImGui::DestroyContext();
        context.imgui_context = false;
    }
    if (context.view)
        context.view.nativeContext = nullptr;
    context.window = nil;
    context.view = nil;
    context.layer = nil;
    context.queue = nil;
    context.render_pass = nil;
}

} // namespace

@interface LiteBiliAppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (nonatomic, assign) NativeContext* nativeContext;
@property (nonatomic, strong) NSTimer* frameTimer;
@end

@implementation LiteBiliAppDelegate

- (void)startFrameTimer
{
    if (self.frameTimer)
        return;
    __weak LiteBiliAppDelegate* weakSelf = self;
    self.frameTimer = [NSTimer timerWithTimeInterval:1.0 / 60.0 repeats:YES block:^(NSTimer* timer) {
        (void)timer;
        LiteBiliAppDelegate* strongSelf = weakSelf;
        NativeContext* context = strongSelf.nativeContext;
        // 实时缩放期间由 AppKit 在 Core Animation 事务内调用 displayLayer:，
        // timer 不参与，避免异步帧打乱事务呈现。
        if (context && !context->window.inLiveResize)
            renderNativeFrame(context);
    }];
    NSRunLoop* main_loop = [NSRunLoop mainRunLoop];
    [main_loop addTimer:self.frameTimer forMode:NSRunLoopCommonModes];
    [main_loop addTimer:self.frameTimer forMode:NSEventTrackingRunLoopMode];
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    (void)notification;
    if (!self.nativeContext || !startApplication(*self.nativeContext, self)) {
        [NSApp terminate:nil];
        return;
    }
    [self startFrameTimer];
}

- (void)applicationWillTerminate:(NSNotification*)notification
{
    (void)notification;
    [self.frameTimer invalidate];
    self.frameTimer = nil;
    // AppKit 终止时可能在 [NSApp run] 返回前直接结束进程，这里主动释放并移除控制套接字。
    if (self.nativeContext)
        shutdownApplication(*self.nativeContext);
}

- (void)windowWillClose:(NSNotification*)notification
{
    (void)notification;
    [self.frameTimer invalidate];
    self.frameTimer = nil;
    if (self.nativeContext && self.nativeContext->app)
        self.nativeContext->app->pausePlaybackForWindowClose();
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender
{
    (void)sender;
    return NO;
}

- (BOOL)applicationShouldHandleReopen:(NSApplication*)sender hasVisibleWindows:(BOOL)has_visible_windows
{
    (void)sender;
    NativeContext* context = self.nativeContext;
    if (!has_visible_windows && context && context->window) {
        [context->window makeKeyAndOrderFront:nil];
        [self startFrameTimer];
        renderNativeFrame(context);
    }
    return YES;
}

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication*)app
{
    (void)app;
    return YES;
}

@end

int main(int argc, char** argv)
{
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
    if (argc == 2 && std::string(argv[1]) == "--debug") {
        gLaunchDebugMode = true;
        --argc;
    }
#endif
    if (argc > 1) {
        if (std::string(argv[1]) == "--ctl")
            return runControlCli(argc, argv);
        if (std::string(argv[1]) == "--headless")
            return runHeadless(argc, argv);
        std::fprintf(stderr, "litebili: 未知参数 %s\n", argv[1]);
        printControlUsage();
        return 2;
    }

    @autoreleasepool {
        NSApplication* application = [NSApplication sharedApplication];
        NativeContext context;
        LiteBiliAppDelegate* delegate = [[LiteBiliAppDelegate alloc] init];
        delegate.nativeContext = &context;
        application.delegate = delegate;
        [application run];
        [delegate.frameTimer invalidate];
        delegate.frameTimer = nil;
        delegate.nativeContext = nullptr;
        const bool started = context.started;
        shutdownApplication(context);
        return started ? 0 : 1;
    }
}
