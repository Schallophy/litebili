# LiteBili

轻量、原生的 B 站 macOS 桌面客户端。使用 C++20、Dear ImGui（FreeType 字体栅格化）和 Metal 后端。

以 **首页浏览**、**应用内播放** 和 **账号登录** 为核心，并支持自定义界面字体。不内置网页视图，不依赖 Electron 或 ffmpeg。

![LiteBili 首页](docs/screenshots/home.png)


## 第一版功能

- **首页推荐**：WBI 签名的推荐流；登录后使用带会话的请求，推荐会随账号变化。
- **全站热门**：独立的批次队列，预载水位与推荐流一致。
- **批次导航**：默认每批展示 8 个视频，固定 4 列 × 2 行；`上一批` / `换一批` / `下一批` 位于顶部右侧，当前 `第 i / n 批` 居中显示在底部页脚，预载成功不再显示常驻状态。
- **预载下一轮**：当前批之后剩余的视频不足一轮时，后台补拉下一轮。一轮有多少条由接口决定，不由界面假定。
- **换一批**：追加新的一轮并落到新内容所在批；预载在飞时先等它落地，再发新请求。尾部未满的批由新内容补齐。
- **去重**：同一会话内按 BV 号跳过已展示条目；整轮重复不会破坏当前窗口。
- **扫码登录**：B 站官方二维码接口；轮询扫码 / 已扫码待确认 / 过期；成功后读取账号信息。
- **会话保存**：登录 Cookie 只保存在本机 `~/Library/Application Support/litebili/session.json`（目录 `0700`、文件 `0600`），可退出登录清除。
- **浏览体验**：封面始终按 16:9 完整显示，窗口高度不足时网格可纵向滚动；封面与头像在后台下载并解码，UI 线程只上传 Metal 纹理。卡片交互按区域区分：点击封面或标题进入应用内播放页，点击作者名打开其 B 站个人空间，播放量 / 弹幕与空白区域不响应点击。
- **应用内播放页**：点击封面或标题进入；顶部是返回、标题与 UP 主信息，中间是居中的 16:9 视频舞台，底部是播放 / 暂停、时间、可拖动进度条与静音。播放由原生 `AVPlayer` + `AVPlayerLayer` 承担，支持 H.264 / AAC 渐进流（普通视频匿名最高 720P）；获取地址、缓冲、播放、暂停、静音、拖动定位与播完重播都可用。加载与失败状态在舞台内显示，失败可重试；返回或 `Esc` 退出并停止播放。无头模式无视频层，但保留完整页面、控制条状态与语义节点。
- **设置页**：侧栏只保留内容导航与底部“设置”，外观、账号状态和字体入口收进设置页。标题与设置面板在主区域中水平居中，窗口变窄时面板自适应收缩；可在设置页切换跟随系统 / 浅色 / 深色，扫码登录 / 退出登录，或修改正文字体。
- **字体输入与切换**：当前字体家族名直接显示在设置页的输入框内，点击后输入即可筛选本机字体；候选列表支持鼠标点击、滚轮 / 触控板滚动、方向键与 Enter。选择后自动匹配家族内的常规与粗体字重，单字重由 FreeType 合成粗体。作为整套 UI 字体，候选的常规 face 必须覆盖常用简体中文；纯拉丁字体会提示改选，不会让英文 / 数字来自主字体而中文回退到另一套字形，避免字面高度、粗细和合成粗体墨迹不一致。已接受的中文字体若有极少数缺字或符号，仍用苹方与 Apple Symbols 补齐；设置保存在本机并在下次启动时恢复。所有正文字体统一使用 0.8em 上行 / 0.2em 下行的纵向度量，自绘文字再按实际墨迹外框的光学中心定位，切换字体时基线与墨迹中心不再上下漂移，只改变字宽和字形轮廓。
- **辅助功能与自动化**：自绘界面逐帧同步到 macOS Accessibility 树，提供 `AXGroup` / `AXButton` / `AXTextField` / `AXStaticText` / `AXLink` 节点、稳定的 `AXIdentifier`、标签、值与屏幕坐标；VoiceOver 与 CUA 可以用角色 + 标题定位，并通过 `AXPress` / `AXSetValue` 操作真实控件。
- **不挂系统验证码自动填充**：macOS 26+ 会为使用文本输入的应用额外启动“自动填充 (App)”辅助进程（`SafariPlatformSupport.Helper`）。LiteBili 没有验证码输入框，构建时在 `Info.plist` 设置 `NSAutoFillRequiresTextContentTypeForOneTimeCodeOnMac = true`，主动退出这套启发式，输入字体名时不会在活动监视器里留下常驻的“自动填充 (LiteBili)”。中文输入法与键盘输入不受影响。
- **设计系统 ui_kit**：颜色 / 字体 / 间距 / 圆角 / 描边 / 投影统一为 token；按钮、导航项、分段选择、输入框、搜索候选浮层、媒体角标、Toast 与 Tooltip 都由 `ui_kit` 提供完整外观和交互状态。业务页面只写内容与布局，不再出现原始调色或控件样式；详见 [docs/design-system.md](docs/design-system.md)。
- **无头渲染与交互回放**：`--headless` 用离屏 Metal 纹理渲染同一套界面与业务逻辑，不创建窗口、不抢前台，可把截图保存为 PNG 并导出 Accessibility JSON 快照；支持按视口坐标注入真实鼠标按下 / 松开、移动、滚轮、字符输入和按键，也可按语义 ID 触发 `AXPress` / `AXSetValue`。默认使用结束后即删除的临时数据目录，不会污染正式登录、主题或字体设置。

搜索、动态、收藏、评论、私信、弹幕发送、画质手动切换、倍速与画中画暂不在范围内。

## 截图

| 自定义字体 | 字体家族选择 |
| --- | --- |
| ![自定义字体](docs/screenshots/fonts.png) | ![字体家族选择](docs/screenshots/font-families.png) |

| 扫码登录 | 全站热门 |
| --- | --- |
| ![扫码登录](docs/screenshots/login.png) | ![全站热门](docs/screenshots/popular.png) |

## 构建与运行

环境：macOS 13+、Xcode Command Line Tools、Homebrew。

```sh
brew install freetype cmake ninja
make build      # RelWithDebInfo，生成 build/litebili.app（含可选 debug 模式）
make run        # 打开 build/litebili.app
make debug      # 以 --debug 启动，叠加视频卡片点击区域
make test       # 构建并运行核心测试
make release    # Release，生成 build-release/litebili.app（不编译任何 debug 内容）
```

不使用 `make` 也可以直接调用 CMake：

```sh
/opt/homebrew/bin/cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/opt/homebrew
/opt/homebrew/bin/cmake --build build
```

依赖：

- 系统提供：Metal / MetalKit / QuartzCore / Cocoa / AVFoundation / CoreMedia / ImageIO / CoreGraphics / libcurl / CommonCrypto。
- Homebrew 提供：FreeType 2.13+。
- 已随仓库放在 `third_party/`：Dear ImGui 1.93.1（含 AppKit 平台后端、Metal 渲染后端与 FreeType 字体加载器）、nlohmann/json 3.11.3、QR Code generator 1.8.0。

## 快捷键

| 操作 | 快捷键 |
| --- | --- |
| 换一批 | `⌘R`（Windows 键位下也接受 `Ctrl+R`） |
| 上一批 | `⌘←` |
| 下一批 | `⌘→` |
| 关闭登录 / 字体弹窗 | `Esc` |
| 播放页：返回首页 / 关闭页面 | `Esc` 或点击 `返回` |
| 播放页：播放 / 暂停 | `空格` 或点击舞台、播放按钮 |
| 播放页：后退 / 前进 5 秒 | `←` / `→` |
| 播放页：回到开头 / 跳到片尾 | `Home` / `End` |
| 播放页：静音切换 | `M` 或点击喇叭按钮 |
| 关闭窗口 | `⌘W` |
| 键盘聚焦控件 | `Tab` / `Shift+Tab`，`Enter` 或空格触发 |

双击窗口顶部 28pt 标题栏区域会按系统“双击标题栏”偏好缩放或最小化窗口。`⌘W` 或红色关闭按钮只关闭窗口，应用仍留在 Dock；点击 Dock 图标会重新显示窗口，`⌘Q` 才完全退出。

## 目录结构

```text
src/
  app.h / app.cpp          应用入口、异步结果分发、结果队列
  app_impl.h               AppImpl 内部声明（控制器与绘制层共用）
  app_feed.cpp             首页批次控制器：启动、预载、翻批、换一批
  app_playback.cpp         播放页控制器：获取播放地址、缓冲 / 就绪 / 失败状态与无头模拟时钟
  app_auth.cpp             账号验证、扫码登录、会话保存与失效
  accessibility.*           系统 UI tree 的每帧语义快照与 AXPress / AXSetValue 排队
  app_fonts.cpp            字体设置状态：选择、校验、保存、回退与重载请求
  app_ui_chrome.cpp        根窗口、侧栏、头像、Toast
  app_ui_home.cpp          首页排版、批次导航条、卡片网格、错误态
  app_ui_playback.cpp      播放页：顶栏、16:9 舞台、加载 / 错误态、控制条与快捷键
  media_player.h / .mm     原生 AVPlayer + AVPlayerLayer 封装与视频子视图
  app_ui_login.cpp         登录弹窗与二维码绘制
  app_ui_fonts.cpp         字体文件选择弹窗（本地检查入口）：当前字体与字体家族列表
  app_ui_settings.cpp      设置页：账号状态、登录 / 退出与字体入口
  ui_kit.h / ui_kit.cpp    设计系统：字体加载、语义光学字号、动态调色板、间距 / 圆角 / 描边 / 投影 token、文字、图标与 Button
  ui_kit_components.cpp    通用组件：导航项、分段选择、输入框、候选浮层、媒体角标、Toast 与内容调色板
                            （ui_kit.* / theme.cpp / tooltip.cpp 独立编译为 litebili_ui 静态库）
  theme.cpp                浅色 / 深色两套调色板与运行时切换
  appearance_prefs.*       外观模式（跟随系统 / 浅色 / 深色）序列化与本地文件
  tooltip.h / tooltip.cpp  自绘 Tooltip：候选提交、计时状态与 Foreground 绘制
  tooltip_logic.h          Tooltip 定位、延迟换算与悬停状态机（纯逻辑）
  font_catalog.*           FreeType 字体枚举与字重名称
  font_metrics.h           跨字体统一的纵向度量（0.8em 上行 / 0.2em 下行）
  font_prefs.*             自定义字体偏好序列化与本地文件
  batch_feed.h / .cpp      批次队列状态机（纯逻辑，无 UI / 网络依赖）
  bilibili.h / .cpp        B 站接口、WBI 签名、JSON 解析、轮询
  http.h / .cpp            libcurl 封装（响应头、超时、取消）
  image_loader.*           后台图片线程池
  image_decode_mac.mm      ImageIO 解码与缩放
  texture_cache.*          RGBA → Metal 纹理
  storage.*                会话序列化与本地文件
  format.* / model.h       格式化与数据模型
  main.mm                  原生 AppKit + Metal 窗口、输入与渲染循环
  debug_overlay.*          仅非 Release 构建编译的 debug 绘制（卡片点击区域）
  headless.h / headless.mm 离屏 Metal 无头渲染、PNG 截图、输入注入与脚本回放
assets/                    AppIcon.icon / Assets.car / AppIcon.icns、双主题透明 BrandMark、Lucide 图标字体与许可证
scripts/generate_icon.py   用 Pillow 几何绘制图标并调用 iconutil
tests/
  test_core.cpp            批次状态机、WBI、解析、会话 / 字体偏好 / 外观设置存储、字体枚举与统一度量、Accessibility 快照与模态过滤、Tooltip 定位与时序
docs/
  architecture.md          线程模型、状态机与登录流程
  design-system.md         ui_kit 设计语言、token、通用组件与新项目复用方式
  batch-navigation.md      批次导航规格与边界行为
third_party/               随仓库的第三方源码与许可证
```

应用图标与侧栏透明品牌图形由脚本一起生成，修改参数后重新生成：

```sh
python3 scripts/generate_icon.py
```

脚本需要 Pillow 和 Xcode：用 `iconutil` 生成兼容旧系统的 `AppIcon.icns`，用 `actool` 把 `assets/AppIcon.icon` 编译为 macOS 26+ 使用的 `Assets.car`（`CFBundleIconName = AppIcon`），同时输出 `AppIcon-1024.png`、深 / 浅侧栏使用的透明 `BrandMark.png` / `BrandMark-OnLight.png` 与侧栏透明图层。新格式由系统提供 squircle 外形与玻璃边缘，不再出现旧式 `.icns` 被套灰色底板的问题。

## 数据与隐私

- 应用只访问 B 站公开 Web 接口、`passport.bilibili.com` 登录接口及 `hdslb.com` 图片 CDN。
- 不读取、不保存账号密码；扫码确认在手机 App 内完成。
- 登录会话：`~/Library/Application Support/litebili/session.json`，包含 Cookie 与账号展示信息；只在本机保存。
- 退出登录删除会话文件，并重置推荐队列；下一次未登录启动不会发送旧 Cookie。
- 登录 Cookie 同时以 `0600` 权限保存；不要把该文件提交到仓库或分享给他人。
- 自定义字体设置保存在 `~/Library/Application Support/litebili/font-settings.json`，只记录本机字体文件路径与所选家族；不复制字体文件。
- 外观模式保存在 `~/Library/Application Support/litebili/appearance.json`（`system` / `light` / `dark`），默认跟随系统。

## 运行中 CLI 控制

通过本地 Unix socket 控制正在运行的实例，不需要重启：

```sh
./build/litebili.app/Contents/MacOS/litebili --ctl placeholders          # 切换占位图
./build/litebili.app/Contents/MacOS/litebili --ctl placeholders on       # 强制显示纯色占位
./build/litebili.app/Contents/MacOS/litebili --ctl placeholders off      # 恢复显示封面
```

- 开启时视频卡片只显示纯色占位图并停止请求封面；关闭后当前可见卡片会立即开始加载封面。
- 切换后应用内会弹出“占位图模式：开 / 关”的 Toast。
- 控制通道为 `/tmp/litebili-<uid>.sock`，权限 `0600`，只接受占位图切换命令；未运行时执行会提示“未找到运行中的实例”。

## 无头渲染与交互回放

不需要窗口或前台焦点，适合自动化冒烟、截图对比与验证点击结果：

```sh
BIN=./build/litebili.app/Contents/MacOS/litebili

# 隔离目录 + 深色主题，等首批加载后保存首页截图和语义快照
$BIN --headless --theme dark --placeholders --wait 1200 \
  --screenshot /tmp/litebili-home.png --ax /tmp/litebili-home.json

# 按坐标点击侧栏“设置”，再用语义动作改字体并截图
$BIN --headless --theme dark --placeholders --actions "
  click nav_settings; wait 150; screenshot /tmp/litebili-settings.png
  click font_family_input; type Songti SC; wait 150; screenshot /tmp/litebili-fonts.png
  click font_family_option_0; wait 600; screenshot /tmp/litebili-songti.png
"

# 脚本从 stdin 读取；--scale 2 输出 Retina 物理像素
printf 'press nav_settings\nwait 80\npress theme_light\nwait 120\nscreenshot /tmp/litebili-light.png\n' |
  $BIN --headless --theme dark --scale 2 --script -
```

- `click ID` 直接按 Accessibility ID 找当前控件矩形中心，再注入真实鼠标点击，不需要写坐标，例如 `click nav_settings`、`click theme_light`、`click font_family_option_0`；点击输入框用 `click font_family_input`。`click-id ID` 是显式别名；`press ID` 则直接走语义 `AXPress`，不经过鼠标命中。`click X Y` 仍支持逻辑视口坐标（左上原点），`--size` 可改视口；所有点击都依次泵送移动、按下、松开帧，`wheel` 注入 `io.AddMouseWheelEvent`。
- `press ID` / `set ID VALUE` 复用 Accessibility 的排队通道，ID 与 `--ax` JSON 中一致（如 `nav_settings`、`theme_light`、`font_family_input`、`font_family_option_0`）。
- `--data-dir PATH` 可复用或保留状态；不指定时自动创建临时目录并在退出时删除。`--placeholders` 不下载封面；推荐 / 热门文字仍来自真实网络请求。
- `--actions` 用分号或换行分隔；`--script -` 从 stdin 读取，`#` 开头为注释。完整命令见 `$BIN --headless --help`。

## Debug 模式

非 Release 构建可叠加视频卡片的可点击区域：

```sh
make debug                                                           # 调试启动
./build/litebili.app/Contents/MacOS/litebili --debug                 # 等同入口
LITEBILI_DEBUG=1 ./build/litebili.app/Contents/MacOS/litebili        # 环境变量
./build/litebili.app/Contents/MacOS/litebili --headless --debug --placeholders --wait 700 --screenshot /tmp/debug.png
```

- 每张卡片分别画出 **封面、逐行标题、作者名** 的独立命中区域，统一 `Accent` 半透明填充与 1.5pt 描边；各自 hover 时填充变深、描边 2pt，按下时进一步增强。
- 标题换行时每一行单独成矩形，只覆盖该行实际文字的宽度；相邻两行之间的行距空隙由两行 hitbox 各填一半（上一行向下延伸、下一行向上延伸，在行间中线相接），没有竖直死区。单行标题保持原字框高度，不额外填充任何方向。较短的第二行右侧留白不画框也不可点击；播放量、弹幕、标题预留的第二行空位与卡片外留白均没有命中项，作者只覆盖作者名文本。
- 每个矩形都是对应 `hitButtonClipped()` 的真实可见命中区域与网格视口裁剪后的交集，滚动时被裁掉的部分不会画成可点击。
- 仅改变绘制，不影响命中、滚动、点击、Accessibility 或无头输入。
- **编译期隔离**：Release 与 MinSizeRel 构建强制不定义 `LITEBILI_DEBUG_MODE`，也不把 `debug_overlay.cpp` 加入目标；`AppOptions::debug_mode`、`--debug` 解析及调用点都由预处理器移除。`--debug` 在 Release 中与未知参数相同。非 Release 可用 `-DLITEBILI_ENABLE_DEBUG_UI=OFF` 主动剔除 debug 代码。

## 本地检查开关

仅用于截图与冒烟检查，正常启动不触发：

```sh
LITEBILI_TAB=popular ./build/litebili.app/Contents/MacOS/litebili     # 启动即进入全站热门
LITEBILI_OPEN_LOGIN=1 ./build/litebili.app/Contents/MacOS/litebili    # 启动即打开扫码登录
LITEBILI_OPEN_FONTS=1 ./build/litebili.app/Contents/MacOS/litebili    # 启动即打开自定义字体
LITEBILI_OPEN_FONTS=faces ./build/litebili.app/Contents/MacOS/litebili  # 打开苹方字体家族选择页
LITEBILI_TEST_FONT_RELOAD=1 ./build/litebili.app/Contents/MacOS/litebili # 首帧后触发一次字体热重载
LITEBILI_NO_ACTIVATE=1 ./build/litebili.app/Contents/MacOS/litebili   # 后台启动，不抢焦点（截图 / 冒烟）
```

## 已知边界

- B 站 Web 接口没有稳定性承诺；接口字段或风控策略变化时，相应解析与提示会需要更新。
- 推荐流条数、热门榜条数由接口决定；接口给的不足 8 条时，该批只显示实际条数。
- 登录成功后的真实账号读取与推荐刷新已按协议接入，但自动化测试不包含手机扫码确认这一步。
- 应用内播放只使用 B 站 `playurl` 渐进式 `durl`（H.264 / AAC 的 MP4），通过原生 AVFoundation 播放；不解析 DASH 分离流，因此不提供需要独立音轨的高规格画质、手动选档、倍速与离线缓存。普通 UGC 匿名最高 720P；番剧、付费、地区限制或需要登录的内容会返回业务错误并在播放页提示，可登录后重试。
- 点击封面 / 标题进入应用内播放页；作者名仍由系统默认浏览器打开 UP 主空间，内置作者页与搜索等留待后续版本。
- 自定义字体只读取有 Unicode 字符映射的 TTF / OTF / TTC / OTC；彩色 emoji 与 SVG 字体的专门渲染、可变字体轴调节暂未支持。界面字体必须覆盖常用简体中文，纯拉丁字体不会被接受为整套 UI 字体；已接受字体里的个别缺字与符号仍回退到苹方 / Apple Symbols。旧版本保存的纯拉丁 UI 字体在启动时会自动恢复默认并清除无效偏好。
- 字体切换会统一基线并把自绘文字按墨迹中心对齐；不同字体的字宽、字面高度和衬线伸出仍是字体本身的设计。左对齐文本以原点为锚，字宽和 bearing 不同会让后续字符与整体占宽变化，这属于字形差异而不是位置漂移。

## 许可

项目代码采用 MIT License，见 [LICENSE](LICENSE)。第三方组件及其许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

LiteBili 是独立项目，与哔哩哔哩官方无关联。
