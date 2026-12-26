# 架构

## 分层

```text
main.mm（原生 AppKit / Cocoa + Metal 窗口与渲染循环）
  └─ App / AppImpl
       ├─ 控制器：app.cpp / app_feed.cpp / app_auth.cpp / app_fonts.cpp / app_playback.cpp
       ├─ 绘制：app_ui_home.cpp / app_ui_chrome.cpp / app_ui_login.cpp / app_ui_fonts.cpp / app_ui_settings.cpp / app_ui_playback.cpp
       ├─ ui_kit：设计语言 token + 字体 / 文字 / 图标 / Button / Navigation / Segmented / TextField / Popup / Badge / Toast
       ├─ MediaPlayer → AVPlayer + AVPlayerLayer（覆盖在 Metal 舞台上的原生子视图）
       ├─ ImageLoader → httpGet → ImageIO 解码 → TextureCache（Metal）
       └─ litebili_core：BatchFeed / Bilibili 协议 / HTTP / 会话存储 / 字体枚举与偏好
```

- **litebili_core** 不依赖 ImGui 和窗口系统，可以单独运行测试。
- **AppImpl** 持有全部界面状态；每帧在 `ImGui::NewFrame()` 之后调用 `update()`，按“消费异步结果 → 更新登录轮询 → 处理快捷键 → 绘制”的顺序执行。
- **ui_kit** 是完整设计系统：颜色、字体与语义光学字号、间距、圆角、描边、投影和可复用控件都在这里。页面层只负责内容、数据、响应式布局与组件组合；具体 token、组件 API 和新项目复用方式见 [`design-system.md`](design-system.md)。

## 运行中控制

- `ControlServer` 在 `/tmp/litebili-<uid>.sock` 监听（权限 `0600`），由后台线程接收单行命令并回复 `ok`，再把合法命令放入互斥队列。
- UI 线程每帧 `handleControlCommands()` 取出命令，只接受 `placeholders` / `placeholders on` / `placeholders off` / `placeholders toggle`，切换 `options.show_placeholders` 并弹 Toast。
- CLI 客户端（同一二进制的 `--ctl` 模式）不初始化窗口，连接该套接字后退出；应用退出时停止监听线程并移除套接字文件。
- 若已有实例在监听，新实例不抢占套接字；套接字残留但无人监听时会在启动时清理。

## 无头渲染与交互回放

- `main()` 在进入 `[NSApplication run]` 之前识别 `--headless`，调用 `headless.mm`。进程只把 `NSApplication` 设为 `Prohibited` 以复用 CoreText / 外观查询，不创建 `NSWindow`、`LiteBiliView` 或 `ImGui_ImplOSX`，也没有 60Hz 前台 timer。
- **离屏渲染**：使用 `MTLCreateSystemDefaultDevice()` + `MTLCommandQueue`，创建 `width*scale × height*scale` 的 BGRA8 `MTLTexture` 作为 render pass color attachment。每帧只初始化 `ImGui_ImplMetal_NewFrame(renderPass)`；平台输入由运行器手动写入 `ImGuiIO`：`DisplaySize`、`DisplayFramebufferScale`、按真实帧间隔计算的 `DeltaTime`、`AddMousePosEvent` / `AddMouseButtonEvent` / `AddMouseWheelEvent` / `AddInputCharactersUTF8` / `AddKeyEvent`。Release 构建下的渲染、字体热重载、业务状态与正常窗口完全共用 `App::update()`，不维护第二套界面。
- **截图**：每帧提交命令缓冲并 `waitUntilCompleted`。`screenshot PATH` 从离屏纹理读取 BGRA，交换为 RGBA 后经 `CGImage` + ImageIO 写 PNG；`--scale 2` 会输出两倍物理像素。`ax PATH` 直接序列化 `ui::a11y::nodes()` 的 role / id / parent / label / value / selected / frame，便于脚本断言，不依赖 WindowServer 的 AX 树。
- **动作模型**：`click X Y` 先在 60Hz 泵帧中移动到目标并 hover，再保持坐标注入鼠标按下帧与松开帧，使 `InvisibleButton` 按正常 release 语义产生 `pressed`；`click ID` / `click-id ID` 从当前 `ui::a11y::nodes()` 查同 ID 的可用 Button / Link / TextField，把其逻辑 `frame` 中心换算为视口点后调用同一套真实鼠标点击，因此不需要硬编码坐标，也仍经过完整命中、悬停与按下状态；禁用控件、找不到 ID 或把静态文本 / 分组当按钮点击会报错并让进程返回非零。`move` / `wheel` / `key` / `type` 同样通过 ImGui 事件队列。`wait MS` 以真实时间睡眠并持续泵帧，网络抓取、封面解码、二维码轮询与 Toast 计时才能推进。
- **语义动作**：`press ID` / `set ID VALUE` 直接写入 `ui::a11y` 的待处理队列，下一帧由真实 `hitButton` / `ui::button` / 字体 `InputText` 消费；`font_family_option_*` 只在候选浮层实际打开时存在，因此脚本需先 `set font_family_input ...` 再 `press` 候选。`set` 仅支持当前登记的字体输入框，不等同于完整 IME；`type` 通过 `AddInputCharactersUTF8` 输入已提交的 UTF-8 文本。
- **状态隔离**：`AppOptions.data_dir` 为空时仍用正式 `~/Library/Application Support/litebili`；无头默认走 `mkdtemp` 临时目录并在进程内清理，主题、字体偏好与 `--screenshot` 都不会污染正式状态。无头实例 `enable_control_server=false`，不会抢正常实例的 Unix socket。`--data-dir` 可指向持久测试目录以保留改动。IMGUI 样式基线由 `ui::configureImGuiStyle()` 与窗口版共用，防止无头截图与真机排版漂移。

## 窗口与渲染后端

- 平台层直接使用原生 **AppKit / Cocoa**，渲染层使用 **Metal**；不依赖 GLFW / SDL 等额外窗口库。`imgui_impl_osx` 负责鼠标、键盘、光标与剪贴板输入，`imgui_impl_metal` 负责 ImGui 顶点与纹理绘制。
- `main.mm` 的 `LiteBiliAppDelegate` 创建 `NSWindow` 与自定义 `LiteBiliView`。视图的 backing layer 是 `CAMetalLayer`，`layer.delegate = view`；`NSApplication` 主 run loop 驱动事件，`NSTimer` 以 60Hz（Common Modes 与 Event Tracking Mode）驱动普通帧。
- **实时缩放**：`LiteBiliView` 的 `displayLayer:` 在 AppKit 的 Core Animation 事务中被调用。此时 `window.inLiveResize` 为真，`CAMetalLayer.presentsWithTransaction = YES`；命令缓冲先 `commit`、`waitUntilScheduled`，再直接 `[drawable present]`，让新尺寸的帧和窗口边界在同一事务呈现。timer 在 live resize 期间不提交帧，避免异步帧造成拉伸或裁切。
- 每帧从 `[view convertRectToBacking:view.bounds]` 取得实际像素尺寸更新 `drawableSize`；ImGui 的布局尺寸由 `view.bounds` 的点数决定，侧栏宽度和图标比例不随窗口缩放变化。`contentsGravity = kCAGravityTopLeft` 仅作为极端掉帧时的防拉伸保护。
- 启动时加载字体与 ImGui 后端，创建 `TextureCache` 与 `App`。`applicationShouldTerminateAfterLastWindowClosed:` 返回 `NO`：`⌘W`、`performClose:` 与红色关闭按钮只关闭窗口并停掉 timer，进程和 `App` 继续留在 Dock；关闭前若播放页正在播放，`windowWillClose:` 调用 `App::pausePlaybackForWindowClose()` 暂停 AVPlayer，避免窗口已关但只剩后台声音；`applicationShouldHandleReopen:hasVisibleWindows:` 在 Dock 图标被点击时重新 order front 同一窗口并恢复 timer。只有菜单 `⌘Q` 等真正终止时才走 `applicationWillTerminate:`，停止 timer 并调用 `shutdownApplication()` 释放 `App` / `TextureCache`、移除控制套接字并关闭 ImGui 后端；`[NSApp run]` 返回后再做幂等清理。
- 透明标题栏被全尺寸内容视图覆盖，顶部 28pt 由 `LiteBiliView mouseDown:` 接管：双击时读取 `AppleActionOnDoubleClick`，`Minimize` 调 `performMiniaturize:`，`None` 忽略，其余按系统默认调用 `performZoom:` 在标准窗口与当前尺寸间切换。主菜单“文件 → 关闭窗口”绑定 `performClose:` 与 `⌘W`。
- **非活动窗口悬停与首次点击**：`LiteBiliView acceptsFirstMouse:` 返回 `YES`，其他应用处于前台时，首次点击本窗口既完成激活也直接送入 ImGui 命中。由于失焦后 AppKit 不再向本窗口投递 `mouseMoved`，`syncNativePointer()` 每帧从 `[NSEvent mouseLocation]` 读取真实指针，并用 `+[NSWindow windowNumberAtPoint:belowWindowWithWindowNumber:]` 确认本窗口确实位于指针最上层，再把视口坐标喂给 `io.AddMousePosEvent`；指针离开或被其他窗口遮挡时送入视口外。`hitButton()` 的 hover 不再被 `io.AppFocusLost` 屏蔽，因此失焦状态下指针移入可点击区域会立即出现悬停样式与手型光标，单击即可交互。失焦帧仍由 ImGui 清除键盘与按下状态，避免按键粘滞。
- 窗口最小化、隐藏或完全被遮挡时 `canRender()` 返回 false，不调用 `nextDrawable`；timer 仍只做一次轻量检查。后台请求线程继续把结果放进 `AsyncState`，窗口重新可见后再消费；退出时不需要等待未完成的 HTTP 请求。
- **关闭系统验证码自动填充启发式**：macOS 26 起，AppKit 默认给所有可输入文本的 App 挂上“隔空／信息验证码自动填充”启发式。ImGui 通过自定义 `NSTextInputClient` 接收输入，一旦字体输入框等获得焦点，系统就会按需拉起 `SafariPlatformSupport.Helper`，在活动监视器中显示为“自动填充 (LiteBili)”。该进程由 launchd 管理，App 存活期间结束它会被立刻重新拉起，且 LiteBili 没有任何验证码输入框。`cmake/Info.plist.in` 因此声明 `NSAutoFillRequiresTextContentTypeForOneTimeCodeOnMac = true`：只有显式标注 `NSTextContentTypeOneTimeCode` 的字段才启用验证码自动填充，普通输入框不再触发启发式扫描。它不影响中文输入法、键盘输入、扫码登录或剪贴板，也不写入任何 Keychain／凭据。

## Debug 模式（编译期隔离）

- CMake 在 `Release` / `MinSizeRel` 下强制 `LITEBILI_DEBUG_UI_ENABLED=OFF`；其他构建类型提供 `LITEBILI_ENABLE_DEBUG_UI` 选项（默认 ON）。只有启用时才把 `src/debug_overlay.cpp` 加入 `litebili` 并定义 `LITEBILI_DEBUG_MODE=1`。因此 Release 二进制没有 `ui::debug::drawHitRegion` 符号、没有 debug 对象文件、没有 `AppOptions::debug_mode` 字段，`--debug` 与未知参数一样被拒绝。
- 运行时通过 `litebili --debug` 或 `LITEBILI_DEBUG=1` 开启；无头模式支持 `--headless --debug`。启动参数与字段声明都包在 `#if LITEBILI_DEBUG_MODE` 内。
- `drawCard()` 末尾在 debug 开启时对 **封面、每一行标题、作者名** 的独立命中区分别调用 `ui::debug::drawHitRegion()`，矩形与各自 `hitButtonClipped()` 使用的 bounds / viewport 交集完全一致。每个标题行只按该行实际文字的 advance 宽度建立热区；纵向基础高度为 `CardTitle.size`，行距空隙 `CardTitle.line_height - CardTitle.size` 由相邻两行 hitbox 各承担一半：上一行向下、下一行向上，边界在行间中线相接，因此多行标题内部没有竖直死区。首行上方与末行下方不延伸，单行标题严格保持 `CardTitle.size` 高度；较短第二行右侧留白不在热区内。作者区是作者名的 Meta 布局框；统计信息与空白没有区域。填充与描边取唯一 `color::Accent`：默认 alpha 0.075 / 描边 1.5pt，hover 0.16，active 0.24 / 描边 2pt。它只叠加在最终卡片内容之上，不参与输入、滚动、AX 或布局。
- `make debug` 以 `--debug` 启动开发构建；`make release` 输出到 `build-release/`，不包含任何 debug 代码或文案。

## 线程模型

UI 线程只做 ImGui 交互、绘制和 Metal 纹理上传。所有阻塞操作在后台执行，结果放回 `AsyncState` 的互斥队列，由下一帧 `drainAsync()` 取走。

| 工作 | 执行者 | 结果队列 |
| --- | --- | --- |
| 一轮推荐 / 热门抓取 | `std::thread`，每轮一个 | `feed_results` |
| 二维码生成 | `std::thread` | `qr_generate_results` |
| 二维码轮询（确认后顺带请求 `nav`） | `std::thread` | `qr_poll_results` |
| 启动时会话校验 | `std::thread` | `nav_results` |
| 播放地址解析（`view` → `playurl`） | `std::thread`，每次打开 / 重试一个 | `playback_results` |
| 封面 / 头像下载与解码 | `ImageLoader` 固定 4 线程 | `ImageLoader::tryPop()` |

后台线程只通过 `std::shared_ptr<AsyncState>` 回传结果；退出时不需要等待在途的 HTTP 请求。`ImageLoader` 由 `AppImpl` 持有，析构时设置取消标志并唤醒 libcurl 的进度回调，工作线程可以立即退出。

请求带两套失效机制：

- 每个 feed 会话有 `token`；重置会话（退出 / 登录成功）后旧 token 的结果被丢弃。
- 每个会话同一时间只有一个 `pending_request_id`；不匹配的结果被忽略。

## 首页渲染

- `BatchFeed` 维护连续视频队列与当前窗口起点；每批窗口固定 8 个（4 列 × 2 行），接口返回的尾巴可以不足 8 个。
- 页面在 `drawMain()` 里计算标题、批次导航条、视频网格、底部计数的位置：第一行左侧是页面标题、右侧是日期；第二行左侧只在加载 / 翻批 / 预载进行中或预载异常时显示带状态点的提示，预载成功后静默隐藏（不再显示“下一轮已预载”），`上一批 / 换一批 / 下一批` 使用直径 40pt 的独立圆形图标按钮，按钮间距 8pt，整体靠主区域右边缘对齐（`x1 - 136`）；按钮的辅助功能名称和悬停提示保留文字说明。主区域底部预留 48pt 固定页脚，`i / n` 以主区域水平中线居中显示；`drawGrid()` 只按槽位 0..7 在页脚上方绘制 `itemInCurrentBatch(slot)`。
- 卡片没有独立 ImGui 子窗口，也没有覆盖整张卡片的命中项：在窗口 draw list 上画封面、角标、标题、UP 主与播放/弹幕数据，再为封面、每个实际标题行、作者名分别注册互不重叠的命中区域。标题每行热区宽 = 该行 `measureWidth(CardTitle, line)`；基础纵向范围是以行中心为轴的 `CardTitle.size`，多行时把行距空隙 `line_height - size` 平分给上下相邻两行，上一行向下延伸、下一行向上延伸到中线相接；首行上方、末行下方和单行标题不延伸。单行标题没有第二行热区，换行的较短第二行只有文字宽度可点。封面（含推荐理由 / 时长角标）与任一标题行都调用 `openPlayback(video)` 进入应用内播放页；作者名仅在 B 站 `owner.mid` 有效时调用 `authorSpaceUrl(video)`，经默认浏览器打开 `https://space.bilibili.com/<mid>`。播放量、弹幕、标题第二行留白、行间空白与卡片边缘均无命中效果。卡片不做悬停底色变化，只在可点击区域使用手型光标。
- 封面框宽度来自四列网格，高度始终为 `card_w * 9 / 16`，整张 16:9 纹理铺满，不做非等比缩放。两行卡片与行间距组成内容高度；内容高于网格视口时启用纵向滚动（`FeedSession::scroll_offset`），鼠标滚轮只在页脚上方的网格视口内调整偏移，右侧绘制滚动条，卡片通过 `PushClipRect` 裁剪绘制并用 `hitButtonClipped()` 把命中区限制在可见部分，底部计数始终独立于滚动内容。切换 / 刷新批次时滚动位置回到顶部。
- 封面来自 CDN 的 `480w_270h_1c.jpg` 规格，由 `ImageLoader` 下载并用 ImageIO 解码成不透明 RGBA8；`TextureCache` 以 URL 为键缓存 Metal 纹理。加载中或加载失败时显示单一纯色圆角占位。运行中可用 `--ctl placeholders [on|off|toggle]` 强制视频卡片只显示纯色占位并跳过封面请求，也可立即恢复封面。

## 设置页

- 侧栏只保留品牌、`首页推荐` / `全站热门` 两个内容入口，以及底部常驻的 `设置`。账号卡片、单独的字体入口和版本号已从侧栏移除。
- `AppImpl::settings_page` 控制主区域显示：`drawRoot()` 在首页与 `drawSettings()` 之间切换。点击顶部内容入口会退出设置页并切换到对应信息流；设置页不响应 `⌘R` / `⌘←` / `⌘→` 的批次快捷键。
- `app_ui_settings.cpp` 绘制设置页：主区域先减去两侧各 34pt 安全边距，标题“设置”与 760pt 圆角面板都以剩余宽度的中线为轴对称水平居中；窗口变窄时面板宽度跟随可用宽度收缩并保持居中，标题随面板中心移动。面板内分三行。外观行控制跟随系统 / 浅色 / 深色；账号行显示未登录引导，或头像、用户名、验证状态与等级，按钮分别调用 `openLogin()` 与 `logout()`；字体行左侧只显示“字体”标题，当前字体家族名显示在右侧输入框内，点击后可直接输入新字体名搜索并应用；候选浮层锚定在输入框下方，随面板一起居中。
- 登录与字体仍复用原有覆盖层，不新增第二套弹窗或状态；设置页只作为入口与状态展示。

## 播放页

```text
点击封面或标题 → openPlayback(video)
  └─ 后台 fetchPlaybackSource(bvid, cookie)
       ├─ GET /x/web-interface/view?bvid=…     → cid
       └─ GET /x/player/playurl?bvid=…&cid=…&qn=80&fnval=1&fourk=1 → durl[0].url
  └─ drainAsync → handlePlaybackResult：校验 request_id → MediaPlayer::load(url)
       └─ AVPlayerItem 缓冲 → tickPlayback 轮询 status / timeControlStatus → 显示视频层
```

- **入口与页面结构**：首页封面与标题行现在调用 `openPlayback(video)`，作者仍然打开 B 站个人空间。`AppImpl::playback_open` 为真时 `drawRoot()` 不再画侧栏，而是全宽绘制 `drawPlayback()`：顶栏是返回按钮、视频标题、UP 主与播放 / 弹幕统计；中间是居中的 16:9 舞台；底部是与舞台等宽的圆角控制条。返回按钮或 `Esc` 调用 `closePlayback()`，递增 `playback_request_id` 让在途结果作废并清空播放器。
- **协议选择**：`fnval=1` 请求 B 站渐进式 `durl`（H.264 / AAC 的单个 MP4），交给系统 AVFoundation，不内置 ffmpeg、不解析 DASH 分离流；`parsePlayurlResponse()` 同时记录 `quality / format / timelength`，在 `durl[].length` 缺失时用 `timelength` 兜底。普通 UGC 无需登录即可拿到 720P；受版权、地区或登录限制的视频返回业务错误码，在舞台中央显示“无法播放”与原因，并提供 `重试` 按钮重新走同一加载流程。
- **原生视频层**：`MediaPlayer`（`media_player.h/.mm`）在 `main.mm` 启动时由 `App::attachVideoHost()` 绑定到 `LiteBiliView`，创建一个不接收鼠标事件的 `LiteBiliVideoSurfaceView` 子视图，其 layer 上放 `AVPlayerLayer`（`AVLayerVideoGravityResizeAspect`）。每帧 `drawPlayback()` 通过 `setViewport()` 把 ImGui 计算出的 16:9 舞台矩形换算为 AppKit 左下原点坐标，实时设置子视图与视频层 frame；竖屏视频在舞台内居中并保留黑色 / 深石墨侧边，不拉伸。`AVURLAsset` 通过 `AVURLAssetHTTPHeaderFieldsKey` 附带 `Referer: https://www.bilibili.com/` 与桌面 UA，满足 CDN 的防盗链校验；后台线程只取地址，AVFoundation 自己负责缓冲、解码、音视频同步与渲染。
- **状态机**：`Idle → Loading`（请求地址与封面）`→ Buffering`（AVPlayer 已换 item，等待 `ReadyToPlay`）`→ Ready`；任意阶段出错转 `Failed`。`handlePlaybackResult()` 在正常窗口先隐藏视频层并进入 `Buffering`，`tickPlayback()` 检测到 `ready()` 后显示视频层；播放中断或 item 失败会清空视频层并显示错误态。`AVPlayerItemDidPlayToEndTimeNotification` 标记真实到达片尾，播完后再次播放会先等零秒 seek 完成再 `play`；暂停、seek、重新加载或清空都会递增播放请求代次，使迟到的 seek 回调不会重新启动已暂停的视频。无头模式没有 AVPlayerLayer，`attachVideoHost` 不被调用，`handlePlaybackResult()` 直接进入 `Ready` 并用独立时钟模拟自动播放，便于离屏截图与语义测试；同一套 `drawPlayback()`、控件状态与 AX 节点被真实窗口复用。
- **控制条**：左侧 44pt 圆形 `Accent` 播放 / 暂停按钮（`player_toggle`），其后是等宽数字时间 `当前 / 总时长`（`playback_time`），中间是整段进度轨道与圆形旋钮（`player_seek`），最右是 40pt 静音切换（`player_mute`，`GhostLight` 圆形 hover 底）。控制条只在 `Ready` 可用；`Loading / Buffering` 时按钮、进度和静音呈禁用色。点击舞台任意位置（`player_stage_click`）切换播放 / 暂停。进度条按住或拖动时仅更新旋钮与时间预览，松开时一次性调用 `seekToTime`；键盘 `空格` 播放 / 暂停、`←` / `→` 后退 / 前进 5 秒、`Home` / `End` 回到开头 / 跳到片尾、`M` 静音。按钮的可见标签取当前动作（“播放 / 暂停”“静音 / 取消静音”），与 AXPress 行为一致。
- **点击层级**：原生视频子视图 `hitTest:` 返回 `nil`，不拦截事件；整个窗口仍由 `LiteBiliView` → ImGui 接收输入。舞台命中框严格等于 `stage_max - stage_min`，控制条位于舞台下方，不与舞台重叠；进度条与静音按钮之间保留间距，静音按钮不与进度命中区重叠。`ui::button` 继续负责 hover / pressed / tooltip 与 AX 登记。
- **主题**：播放页背景与顶栏文字使用 `Canvas / Ink / Muted`，控制条使用 `Surface / Line / Text`，进度填充、旋钮描边与播放按钮使用唯一 `Accent`；视频舞台本身始终为固定深色 `RailBg`，海报预览在加载 / 缓冲 / 错误时铺底。深色与浅色主题只切换页面外壳，不改变视频帧。

## 登录流程

```text
openLogin()
  └─ startQrGeneration() ──▶ [后台] generateQrCode()
                              └─▶ handleQrGenerated：显示二维码，状态 Waiting
tickLogin()  （每 ~2s，单飞）
  └─ [后台] pollQrCode(key)
       ├─ 86101 → Waiting
       ├─ 86090 → Scanned
       ├─ 86038 → Expired
       ├─ 其他  → Failed
       └─ 0     → 用 Set-Cookie 拼出 Cookie，再请求 fetchNav(cookie)
                    └─▶ handleQrPolled：成功则 completeLogin()
```

- 二维码文本由 `qrcodegen` 现场编码，按 4 模块静区、整数像素模块边长绘制。
- 每次打开弹窗、刷新二维码、关闭弹窗或完成登录都会递增 `login_token`；在途的生成、轮询和账号结果只有在 token 仍匹配时才生效。
- `completeLogin()` 保存会话、关闭弹窗、提示已登录，并重置推荐会话；下一次推荐请求携带新的 Cookie。
- 启动时若存在 `session.json`，先用缓存展示账号，同时后台请求 `nav` 校验：
  - 已登录 → 更新头像等信息；
  - 未登录 → 删除会话、恢复匿名推荐；
  - 网络错误 → 保留缓存并标记“离线 · 上次登录”，不强制退出。
- 退出登录会清空 Cookie 与账号、删除会话文件并重置推荐。

## 文字与控件

- **栅格化**：ImGui 通过 `IMGUI_ENABLE_FREETYPE` 使用 FreeType 加载器（`third_party/imgui/misc/freetype`）。ImGui 1.92+ 的动态字体按需栅格化字形，并按 framebuffer scale 适配 Retina。
- **默认字体**：通过 CoreText 按字体名定位系统 `PingFang SC`，使用 Regular / Semibold 两个字重；不依赖固定 AssetsV2 路径。若系统缺少苹方，加载器退回冬青黑体，保证界面可用。
- **语义光学字号**：页面只使用 `ui::type::*` token（字重、光学字号、行高）。token 的 `size` 是最终渲染的光学像素，按苹方字形校准；不做运行时字体判断或全局缩放。
- **跨字体基线归一化**：FreeType 原始 `baked->Ascent` / `Descent` 取自各字体自己的 ascender / descender，同样字号下不同字体的基线位置不同，换字体会让整行文字上下漂移。`font_metrics.h` 把一份 em 固定拆成 `0.8em` 上行高度与 `0.2em` 下行高度；`ui_kit.cpp` 的 `normalizedTextFontLoader()` 复制 FreeType 的 `ImFontLoader`，只接管 `FontBakedInit`：先让原加载器完成字体实例化，再对非合并的正文源按 `baked->Size` 与栅格密度重写 `Ascent` / `Descent`。`makeConfig()` 把这个 loader 只挂到正文 / 粗体 / 缺字兜底 / 符号源上；合并源沿用主字体的 `Ascent`，因此同一个 `ImFont` 里的主字体与兜底字形共享基线。Lucide 图标与内置矢量兜底保留原生度量。这个统一基线覆盖 ImGui 原生控件（例如 `InputText`）以及按绝对坐标绘制的文本。
- **墨迹光学居中**：只统一基线还不够——同样 em 下，不同字体的实际字形高度和上下伸部差别很大（例如宋体、冬青黑体与苹方的汉字字面高度不同），若按布局框居中，会看到文字“墨迹”随字体上下移动。`detail::inkBounds()` 按实际渲染路径遍历 UTF-8 文本与 advance，读取 `ImFontBaked` 中已加载（含合并兜底）的可见字形位图外框并求并集；`detail::textMid()` 与公开的 `ui::textCenter()` 用这个外框的实际中心定位，使同一字符串在不同字体下墨迹中心固定，只改变外框的宽高。Lucide 图标仍走 `detail::textCenter()` 的布局框居中，不参与文字光学对齐；页面标题改走 `ui::textMid()`。归因边界：字宽、字面高度、衬线伸出是字体本身的设计，不会被抹平；左对齐文本以传入的 `x` 为原点，字形 bearing 与后续 advance 仍随字体变化。
- **控件字号**：`ui::button` 由高度映射到 `ButtonSmall` / `Button` / `ButtonLarge`；文字测量与换行也只接收 `Fonts + TypeStyle`。底层 `ImFont* + float` 只在 `ui_kit.cpp` 内部使用。
- **字体选择与输入**：
  - 设置页字体行左侧只显示“字体”标题；当前家族名（`Fonts::family_label`，纯家族名如 `PingFang SC`）显示在右侧 `ui::comboBoxField` 中，不再左侧重复。外观完全采用 macbetter Combo Box 的 macOS 规格，只把颜色映射到 LiteBili token，并把 macbetter 的 28pt 基准等比放大 `40/28` 以匹配本项目 40pt 控件：40pt 字段、约 8.6pt 圆角、`SurfaceAlt` 填充 + `LineStrong` 细边、约 11.4pt 左内边距、`type::Control` 18.5px 常规字；右侧内嵌约 4.3pt 的 31.4pt 主题色 accent cap（`Accent` 底、`OnAccent` 约 15.7pt Lucide `chevron-down`），非空时在 cap 左侧显示约 22.9pt 实心圆清除按钮。编辑时绘制约 4.3pt、90% `Accent` 的焦点 halo。字段宽 320pt，与行内 40pt 按钮和分段控件同一视觉重量。点击输入区全选当前家族；点击 accent cap 展开 / 收起全部候选；点击清除按钮清空查询并展开列表。
  - 候选来自 CoreText 的 `platform::installedFontFamilies()`（排序并过滤隐藏字体）；打开时把当前生效字族滚到可见区域并高亮，输入时按大小写不敏感的包含关系过滤，命中字节区间用 `Strong` 字重加重。`↑` / `↓` 移动高亮并自动滚入视野、`Enter` 应用、`Esc` 取消、鼠标点击直接应用；应用后清除输入框焦点并回显新家族；浮动列表覆盖在设置面板之上，不推动布局。
  - 候选浮层遵照 macbetter Menu 并按同一比例放大：与字段同宽、下方约 5.7pt，`PopupSurface` 抬升表面 + `PopupBorder` 边线 + `Elevation::Popup` 阴影，约 17.1pt 圆角、约 7.1pt 内边距；最多显示 12 行并按视口高度自动收敛，行高约 34.3pt、行圆角约 8.6pt、右内边距约 12.9pt。高亮 / 悬停 / 键盘选中为整行实心 `Accent` + `OnAccent` 文字；为可勾选列预留约 31.4pt lead，当前项在行首约 11.4pt 处以约 15.7pt Lucide 对勾标记；普通行 `Ink`、禁用 `Subtle`、空结果以 `type::Control` 与 `Muted` 左对齐显示。滚轮 / 触控板按行滚动；overlay 细滚动条仅在指针进入菜单时显示，不长期占用文字空间。
  - 选中后 `AppImpl::applyFontFamilyName()` 用 `platform::fontFilePathForFamily()` 找到字体文件，经 `font_catalog` 的 FreeType 枚举验证并解析常规 / 粗体 face；只有常规字重时使用 `ImGuiFreeTypeLoaderFlags_Bold` 合成粗体。随后必须通过 `fontFaceSupportsChineseUI(path, regular_face)`：检查 Unicode charmap 里是否同时包含「中文字体设置首页热门账号登录」等常用简体字形。纯拉丁字体即使能正常枚举也直接拒绝并提示改选，不写偏好、不触发热重载；否则英文 / 数字来自主字体、中文来自回退字体，宽字面的纯西文字体再叠加合成粗体，会让中英文墨迹大小与笔画粗细明显不一致。
  - 自定义中文字体作为主字体；加载时把苹方 Regular / Semibold 以 `MergeMode` 合并，只用于该字体内部的个别缺字、标点或符号兜底，不再承担整套中文显示。字体文件通过只读 `mmap` 打开，`FontFile` 按路径复用映射，映射由 `Fonts::font_files` 保持存活。`loadFonts()` 对偏好里的纯拉丁字体同样拒绝并回退默认，置 `Fonts::custom_unsupported`；`AppImpl` 构造时清除并保存无效偏好，因此旧版本残留的 Microsoft Sans Serif 等配置会在下次启动自动恢复 `PingFang SC` 并提示原因。
  - 旧的字体文件选择弹窗代码仍保留作 `LITEBILI_OPEN_FONTS` 本地检查入口，不再是设置页的默认交互。
- **内存占用**：Metal 层使用两个 drawable；默认苹方共享一份映射后，首页加载完成的 `phys_footprint` 约 100 MB（此前每个字重各读一份 75 MB 的 PingFang.ttc，常驻约 270 MB）。
- **配色与主题**：`ui::color` 是唯一调色板，token 随主题动态更新；`theme.cpp` 保存浅色 / 深色两套色值，页面和控件只引用 token。所有深色表面都是中性石墨灰，不混入蓝绿色相；只有一组主题强调色 `Accent`（`#0EA5E9`，以及 `AccentHover / AccentPressed / AccentSoft / AccentOnSoft`）统一承担导航选中、分段选中、主操作 / 账号按钮、输入焦点、accent cap、菜单高亮、进度和提示点，不再为不同区域保留第二套装饰色。桃粉仅存在于不可主题化的 AppIcon / 品牌图形的切角资产中。浅色主题为浅石墨侧栏 + 雾白画布 + 白卡片 + 深墨字；深色主题为深石墨侧栏 + 石墨画布 / 抬升面板 + 浅色文字，主操作在两种主题下都使用同一个 `Accent`。侧栏使用独立的 `Sidebar*` token 随主题变化，登录弹窗等固定深色面板继续使用 `Rail*` / `Modal*`。浮层菜单使用独立的 `PopupSurface` / `PopupBorder` / `PopupScrollbar` 承载 macbetter 的抬升材质与玻璃边线，深色下为中性抬升石墨灰、浅色下为白色浮层，菜单高亮按 macbetter 使用实心强调色 `Accent` + `OnAccent`；错误状态使用独立语义红；按钮 hover / pressed / disabled、骨架屏、占位、遮罩、Toast、Tooltip 都由主题 token 驱动。登录弹窗左半边使用固定的 `Paper*` 浅色 token，深色模式下二维码仍保持白底黑码可扫。
- **外观模式**：`AppearanceMode { System, Light, Dark }` 保存在 `~/Library/Application Support/litebili/appearance.json`（`appearance_prefs.*`，目录 `0700`、文件 `0600`）。启动时在创建窗口前读取并调用 `platform::applyApplicationAppearance()`：Light / Dark 设置 `NSApp.appearance` 为 Aqua / DarkAqua，System 置空跟随 `effectiveAppearance`。`AppImpl::setAppearanceMode()` 立即切换并保存；System 模式下 `update()` 每帧检查系统实际外观，macOS 自动切换深浅色时界面同步刷新。设置页首行提供「跟随系统 / 浅色 / 深色」分段选择。
- **UI 组件**：`ui::textMid()` 以墨迹外框的垂直中心定位，`ui::textCenter()` 以墨迹外框的水平和垂直中心定位；`ui::measure()` 仍返回 advance 布局框，供宽度测量、省略与换行使用。`ui::button()` 统一处理图标、文字、spinner、内边距、禁用、悬停、按下和提示；`ui::navItem()` 接管侧栏选中底、图标文字与激活点；`ui::segmentedControl()` 接管轨道、选中底板、hover 与宽度测量；`ui::textField()` 接管通用 ImGui 输入框的样式栈与 AX 登记；`ui::comboBoxField()` 接管 macbetter 风格字段、accent cap、清除按钮与焦点 halo；`ui::popupList()` 接管 macbetter Menu 风格候选浮层的表面、阴影、实心强调色高亮、行首当前勾选、匹配加重、键盘 / 滚轮与 overlay 滚动条；`ui::badge()` 接管封面角标；`ui::toast()` 接管右下提示；`ui::drawElevation()` 统一四类浮层投影。页面只传规格、内容和业务回调，不再直接写调色板或重复控件状态。界面不绘制键盘焦点边框；控件仍保留 ImGui 的 focused 状态，供键盘导航时的 Tooltip 使用。
- **设计 token**：`ui::space`、`ui::radius`、`ui::stroke` 提供间距 / 圆角 / 描边尺度；`ui::Elevation` 提供 Tooltip / Popup / Modal / Toast 四档投影；`ui::color` 除动态 `Palette` 外还包含固定深色弹层的 `Overlay*`、封面角标的 `Media*`、浅色纸面的 `Paper*` 及 `ShadeSoft` 等命名常量。重构后 `app_ui_*.cpp`、`tooltip.cpp`、`app_impl.h` 内不再出现原始 `IM_COL32` 调色；原生颜色通道转换（`main.mm`）和离屏像素读回（`headless.mm`）除外。页面保留的少量直接绘制仅是卡片位置、骨架形状、二维码插画等一次性构图，并只引用 token。
- **系统 UI tree / Accessibility**：自绘 ImGui 控件对 AppKit 默认不可见，VoiceOver / CUA 只能看到空窗口。`accessibility.h/.cpp` 提供 `ui::a11y` 每帧快照：`Group` / `Button` / `TextField` / `StaticText` / `Link` 节点包含稳定 ID、parent、label、value、help、视口点坐标与 enabled / selected / focused / editable。`AppImpl::update()` 在绘制前 `beginFrame()`，侧栏、首页批次栏与视频卡片、设置页、扫码登录弹窗在绘制时登记语义节点（`ui::button` 自动登记，原始 `hitButton` 调用点显式登记，字体输入框登记为可编辑 `AXTextField`），绘制结束 `endFrame()` 过滤出当前页面或模态分组。
  - `main.mm` 的 `LiteBiliAXPressableElement : LiteBiliAXElement` 把按钮 / 链接映射为 `NSAccessibilityButtonRole` / `NSAccessibilityLinkRole`，仅这类节点支持 `AXPress`；分组、静态文本和输入框不宣称 press；`AXTextField` 的 `AXValue` 回显输入内容。`LiteBiliView` 自身是 `AXGroup` 根，`publishAccessibility()` 每帧复用按 ID 缓存的元素、更新屏幕 `AXFrame`（把左上原点的 ImGui 点坐标换算为主屏左下的 AppKit 屏幕坐标）并重建 parent / children。
  - 原生动作不直接改状态：`AXPress` 只把规范 ID 排队，下一帧对应 `hitButton()` / `ui::button()` 像鼠标点击一样消费 `state.pressed`；`AXSetValue` 把字符串排队，字体输入框绘制时消费并进入编辑会话，随后候选选项同样可通过 `AXPress` 应用。`endFrame()` 清空未消费动作，避免状态变化后误触；模态弹窗打开时仅发布模态分组子树。
  - 每张卡片发布封面 / 标题行 / 作者三类 `AXLink`：`card_cover_<序号>_<bvid>`（label 为视频标题，value `视频封面`）、`card_<序号>_<bvid>`（第一行标题，label 为完整标题，value 为 UP 主）、`card_title_<序号>_<bvid>_2`（换行后的第二行标题，frame 只覆盖第二行实际文字宽度）、`card_author_<序号>_<bvid>`（label 为 UP 主名，value `UP 主`，仅 owner.mid 有效时存在），每个 frame 与各自可点击区域一致。按钮标题取自 `ButtonSpec.label`（纯图标按钮取 `TooltipSpec.label`），输入框、分组及卡片带稳定 `AXIdentifier` 便于自动化定位。原生窗口红绿黄按钮仍由 AppKit 提供。
- **图标**：界面图标来自随包的 Lucide 字体 `assets/fonts/lucide/lucide.woff2`（`lucide-static@1.96.0`，ISC，许可证在 `assets/fonts/lucide/LICENSE`）。CMake 把字体与许可证拷进应用包 `Contents/Resources/`，`platform::resourcePath()` 定位，`FontFile` 以只读 `mmap` 打开。
  - `loadFonts()` 将 Lucide 加载为独立的 `Fonts::icons`，不合并进正文 / 粗体字体，也不改变 `io.FontDefault`。正文字体与自定义字体逻辑不受影响。
  - `ui::icon()` 把 `ui::Icon` 枚举映射到 Lucide 名称对应的私有区码位（`sparkles`、`flame`、`refresh-cw`、`chevron-left` / `chevron-right`、`play` / `pause`、`volume-2` / `volume-x`、`rotate-ccw`、`x`、`square-arrow-out-up-right`、`message-square-text`、`qr-code`、`check`、`circle-alert`、`user`、`case-sensitive`），编码为 UTF-8 后按目标像素尺寸交给 FreeType 动态栅格化。
  - `ui::spinner()` 复用 `icon()`：`rotation` 非零时，绕 `center` 旋转本次 `AddText` 新增的顶点，实现旋转刷新图标。
  - 界面图标只通过 Lucide 字体绘制，不再保留自绘矢量回退；字体或码位缺失时 `ui::icon()` 直接返回。
- **应用图标**：同时交付两套格式。`assets/AppIcon.icon` 是 Icon Composer 源文件：纯黑全出血背景 + 透明前景图层（白色电视轮廓与粉色切角，`glass: true`）；`scripts/generate_icon.py` 调 Xcode `actool` 编译为 `assets/Assets.car`，CMake 将其与 `AppIcon.icns` 一起放进 `Contents/Resources`。`Info.plist` 同时声明 `CFBundleIconName = AppIcon`（macOS 26+ 使用，由系统生成 squircle 外形、玻璃边缘与深浅色外观）和 `CFBundleIconFile = AppIcon`（旧系统回退到传统 `.icns`）。新格式不再自己绘制圆角底或透明留白，避免被系统误判为旧图标而套灰色底板。
- **品牌图形**：侧栏顶部只显示透明品牌图形，不再绘制 “LiteBili” 文字和“轻量逛 B 站”副标题。图形与 AppIcon 同源，由 `scripts/generate_icon.py` 的 `draw_icon(with_background=False)` 生成：只保留电视轮廓与粉色切角，裁掉空白并输出透明 RGBA，不带黑色圆角方底。
  - `BrandMark.png` 是白色字形，用于深色侧栏；`BrandMark-OnLight.png` 是深墨色字形，用于浅色侧栏，粉色切角一致。CMake 把两张图都拷入 `Contents/Resources/`。
  - `AppImpl::loadBrandMark()` 启动时读取并上传两张纹理：`decodeImageRgba(..., preserve_alpha=true)` 经 ImageIO 解码，把 CoreGraphics 的预乘 alpha 还原为直通 RGBA 后进入 `TextureCache`。
  - `drawSidebar()` 根据 `ui::currentTheme()` 选用对应纹理，用 `ImDrawList::AddImage` 按 80px 宽、`608:540` 比例绘制；背景是侧栏主题色，图标区域没有独立底色或黑框。
- **Tooltip**：
  - `ButtonSpec::tooltip` 是结构化 `TooltipSpec`：`label` 主文案、`shortcut` 快捷键、`detail` 说明行、可选 `icon`。`shortcut` 用空格分隔多个键帽（如 `"⌘ ←"`），`Esc` 这类单词按键单独成一枚键帽。
  - `ui::button()` 在命中测试后向 `ui::tooltip::submit()` 提交候选；`AppImpl::update()` 每帧先 `beginFrame()`，根界面与弹窗绘制完后、Toast 之前，在 Foreground draw list 上 `draw()` 至多一个提示。不创建 ImGui 窗口，不参与命中测试，不拦截鼠标或滚动。
  - 悬停延迟读取 macOS 全局偏好 `NSInitialToolTipDelay`（毫秒）：`platform::initialToolTipDelayMs()` → `ui::tooltip::setSystemDelayMs()`；缺失或非正数时回退 1000ms，不在界面层写死。键盘导航聚焦（仅 `io.NavVisible` 时）使用 `min(系统延迟, 120ms)`；同一控件同时被鼠标悬停和聚焦时以悬停为准。
  - 时间与定位逻辑在 `tooltip_logic.h` 的纯函数 / `StateMachine` 中：鼠标需在控件内移动不超过 4px 并停留满系统延迟；移动超阈值或切换控件都会重新计时，旧提示立即取消；离开控件保留 80ms 宽限，期间返回不闪烁，超时后隐藏；鼠标按键按下或应用失焦立即收起，按住期间不重新计时。绘制与候选存储只在 `tooltip.cpp`。
  - 视觉：深墨圆角底、细描边、多层低透明度柔影；主文案 `Caption` 用 `RailText`，说明行 `Footnote` 用 `ModalMuted`，快捷键用 `Micro` 独立键帽；可选图标用 `Accent` 强调。默认在控件上方居中，空间不足翻到下方，最后钳制在屏幕四边 8px 内。
  - 快捷键里的 `⌘` 等符号不在苹方中：`loadFonts()` 把 `/System/Library/Fonts/Apple Symbols.ttf` 作为最后一级缺字回退合并到默认与自定义字体；与其他回退一样按路径共享只读映射。
- **换行**：`wrapText()` 按词 / 汉字切分，行尾标点允许小幅悬挂，超过最大行数时在最后一行内省略。

## 错误与提示

- 首批加载失败：网格区域显示错误态卡片，保留具体原因与“重试”。
- 预载失败：静默保留当前窗口，状态行显示“下一轮预载未完成”；下一次显式操作会重新发起。
- 换一批 / 下一批失败：保留当前窗口，右下角 Toast 报错，可再次点击重试。
- 登录失败 / 二维码过期：在弹窗左侧说明原因，并给出刷新二维码入口。
- Toast 绘制在 Foreground draw list 上，不占据页面布局。

## 测试

`tests/test_core.cpp` 覆盖：

- 批次窗口：初始一轮、预载水位、换一批等待预载、尾部下一批、尾部预载不足、预载多次补足、预载失败后的排队动作、整轮重复、轮内重复、队列上限裁剪。
- WBI：混淆表、参数过滤、URL 编码、签名、推荐两段子请求的游标与首轮 / 重试 / 换一批 / 预载场景。
- B 站解析：推荐与热门结构、广告 / 直播过滤、HTML 实体、二维码轮询五种结果、Cookie 拼接、`nav` 登录 / 失效 / 异常；播放解析覆盖 `view.cid`、`playurl.durl` 的 HTTPS 归一化与时长 / 清晰度 / 格式、`timelength` 兜底、仅 DASH 或受限视频的错误。
- 会话：JSON 往返、版本与缺失字段校验、本地文件读写与删除。
- 字体：单一字体偏好 JSON 往返、非法版本 / 空路径处理、本地文件读写；FreeType 字体枚举对缺失文件、损坏文件及系统 TTC 的处理；字体家族分组、常规 / 粗体自动解析与单字重合成粗体判定；`fontFaceSupportsChineseUI()` 对冬青黑体等中文字体返回真、对 Microsoft Sans Serif 等纯拉丁字体与缺失文件返回假；`font_metrics.h` 的 0.8em / 0.2em 归一化在 1× / 2× 密度下按最近像素取整并合计为 1em。墨迹外框居中依赖运行时的 ImGui 字体图集，由应用构建与字体切换流程覆盖，不在无 UI 的核心单测里重复实现。
- 外观：`system / light / dark` 序列化往返、非法版本 / 模式回退；本地文件读写与缺失时默认跟随系统。
- Tooltip：系统延迟换算与缺失回退、键盘焦点延迟上限；上 / 下翻转与四边钳制；悬停满延迟显示、4px 静止阈值、移动 / 切换重计时、80ms 离开宽限、键盘焦点与鼠标接管、按下取消。
- Accessibility：语义快照的父子分组、规范 ID、AXPress / AXSetValue 排队与一次性消费、未消费动作清空，以及模态根下只发布弹窗子树。
