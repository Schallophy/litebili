# 架构

## 分层

```text
main.mm（GLFW + Cocoa + Metal 窗口与渲染循环）
  └─ App / AppImpl
       ├─ 控制器：app.cpp / app_feed.cpp / app_auth.cpp / app_fonts.cpp
       ├─ 绘制：app_ui_home.cpp / app_ui_chrome.cpp / app_ui_login.cpp / app_ui_fonts.cpp
       ├─ ui_kit：字体加载、语义光学字号、颜色、图标、文字度量、Button 组件
       ├─ ImageLoader → httpGet → ImageIO 解码 → TextureCache（Metal）
       └─ litebili_core：BatchFeed / Bilibili 协议 / HTTP / 会话存储 / 字体枚举与偏好
```

- **litebili_core** 不依赖 ImGui 和窗口系统，可以单独运行测试。
- **AppImpl** 持有全部界面状态；每帧在 `ImGui::NewFrame()` 之后调用 `update()`，按“消费异步结果 → 更新登录轮询 → 处理快捷键 → 绘制”的顺序执行。
- **ui_kit** 只处理视觉与交互原子能力。页面层负责排版，控件的内部布局由组件负责。

## 运行中控制

- `ControlServer` 在 `/tmp/litebili-<uid>.sock` 监听（权限 `0600`），由后台线程接收单行命令并回复 `ok`，再把合法命令放入互斥队列。
- UI 线程每帧 `handleControlCommands()` 取出命令，只接受 `placeholders` / `placeholders on` / `placeholders off` / `placeholders toggle`，切换 `options.show_placeholders` 并弹 Toast。
- CLI 客户端（同一二进制的 `--ctl` 模式）不初始化窗口，连接该套接字后退出；应用退出时停止监听线程并移除套接字文件。
- 若已有实例在监听，新实例不抢占套接字；套接字残留但无人监听时会在启动时清理。

## 窗口与退出

- 窗口关闭、菜单栏 `⌘Q` 与 Dock 的“退出”最终都由 AppKit 的终止流程转成 GLFW 的 `windowShouldClose`；主循环退出后 `AppImpl` 释放图片线程池并销毁 Metal 资源，进程结束。
- 窗口最小化、应用隐藏或被完全遮挡时，主循环不调用 `[CAMetalLayer nextDrawable]`，只用 `glfwWaitEventsTimeout(0.05)` 等待事件。这样绘制调用不会阻塞 AppKit 处理退出事件，也避免后台空转耗电。
- 后台请求线程继续把结果放进 `AsyncState`，窗口重新可见后再消费；退出时不需要等待未完成的 HTTP 请求。

## 线程模型

UI 线程只做 ImGui 交互、绘制和 Metal 纹理上传。所有阻塞操作在后台执行，结果放回 `AsyncState` 的互斥队列，由下一帧 `drainAsync()` 取走。

| 工作 | 执行者 | 结果队列 |
| --- | --- | --- |
| 一轮推荐 / 热门抓取 | `std::thread`，每轮一个 | `feed_results` |
| 二维码生成 | `std::thread` | `qr_generate_results` |
| 二维码轮询（确认后顺带请求 `nav`） | `std::thread` | `qr_poll_results` |
| 启动时会话校验 | `std::thread` | `nav_results` |
| 封面 / 头像下载与解码 | `ImageLoader` 固定 4 线程 | `ImageLoader::tryPop()` |

后台线程只通过 `std::shared_ptr<AsyncState>` 回传结果；退出时不需要等待在途的 HTTP 请求。`ImageLoader` 由 `AppImpl` 持有，析构时设置取消标志并唤醒 libcurl 的进度回调，工作线程可以立即退出。

请求带两套失效机制：

- 每个 feed 会话有 `token`；重置会话（退出 / 登录成功）后旧 token 的结果被丢弃。
- 每个会话同一时间只有一个 `pending_request_id`；不匹配的结果被忽略。

## 首页渲染

- `BatchFeed` 维护连续视频队列与当前窗口起点；每批窗口固定 8 个（4 列 × 2 行），接口返回的尾巴可以不足 8 个。
- 页面在 `drawMain()` 里计算标题、批次导航条、视频网格的位置；`drawGrid()` 只按槽位 0..7 绘制 `itemInCurrentBatch(slot)`。
- 卡片没有独立 ImGui 子窗口：用一个覆盖整张卡片的 `hitButton` 命中区域，之后在窗口 draw list 上画封面、角标、标题、UP 主与播放/弹幕数据。卡片不做悬停视觉反馈；点击仍在默认浏览器打开视频页。
- 封面来自 CDN 的 `480w_270h_1c.jpg` 规格，由 `ImageLoader` 下载并用 ImageIO 解码成不透明 RGBA8；`TextureCache` 以 URL 为键缓存 Metal 纹理。加载中或加载失败时显示单一纯色圆角占位。运行中可用 `--ctl placeholders [on|off|toggle]` 强制视频卡片只显示纯色占位并跳过封面请求，也可立即恢复封面。
- 批次变化不产生页面级滚动；网格高度根据可用高度计算封面高度，窗口缩到最小尺寸时仍保持两行完整可见。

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
- **控件字号**：`ui::button` 由高度映射到 `ButtonSmall` / `Button` / `ButtonLarge`；文字测量与换行也只接收 `Fonts + TypeStyle`。底层 `ImFont* + float` 只在 `ui_kit.cpp` 内部使用。
- **自定义字体**：
  - 侧栏“自定义字体”打开设置弹窗，用户只选择一个字体家族；正文与粗体字重由应用自动解析。
  - 文件选择使用系统 `NSOpenPanel`，只接受 TTF / OTF / TTC / OTC。`font_catalog` 用 FreeType 枚举文件内具有 Unicode 字符映射的 face，按家族分组。单家族文件直接选中；多家族文件进入家族选择页。
  - 每个家族内自动挑选常规与粗体 face；若家族只有常规字重（或仅斜体变体），则用 `ImGuiFreeTypeLoaderFlags_Bold` 合成粗体。偏好文件只保存 `path` 与 `family`。
  - 应用设置时写入 `font-settings.json`，主循环在下一帧前调用 `ui::loadFonts()`：`ClearFonts()` 后加载自定义字体家族。ImGui 的字体纹理更新由 Metal 后端自动处理。
  - 自定义字体作为主字体；加载时把苹方 Regular / Semibold 以 `MergeMode` 合并为其缺字兜底，因此非中文字体不会让中文界面出现空白。
  - 字体文件通过只读 `mmap` 打开，`FontFile` 按路径复用同一份映射；同一 TTC 的正文 / 粗体 face 共享映射，`ImFontConfig::FontDataOwnedByAtlas=false`，避免把几十 MB 的字体文件复制进堆内存。映射由 `Fonts::font_files` 保持存活，字体重新加载完成后释放旧映射。
  - 文件缺失或无法加载时回退到默认字体，并通过 Toast 提示。
- **内存占用**：Metal 层使用两个 drawable；默认苹方共享一份映射后，首页加载完成的 `phys_footprint` 约 100 MB（此前每个字重各读一份 75 MB 的 PingFang.ttc，常驻约 270 MB）。
- **UI 组件**：`ui::textMid()` / `ui::textCenter()` 用实测字形框定位；`ui::button()` 统一处理图标、文字、spinner、内边距、禁用、悬停、按下、焦点环和提示。页面只传 `ButtonSpec`，不手写按钮内部的坐标。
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
- B 站解析：推荐与热门结构、广告 / 直播过滤、HTML 实体、二维码轮询五种结果、Cookie 拼接、`nav` 登录 / 失效 / 异常。
- 会话：JSON 往返、版本与缺失字段校验、本地文件读写与删除。
- 字体：单一字体偏好 JSON 往返、非法版本 / 空路径处理、本地文件读写；FreeType 字体枚举对缺失文件、损坏文件及系统 TTC 的处理；字体家族分组、常规 / 粗体自动解析与单字重合成粗体判定。
