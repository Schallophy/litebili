# ui_kit 设计系统

`ui_kit` 不只是本项目的样式文件夹，而是整个应用的视觉语言。页面只负责内容、数据和排版；颜色、字体、间距、圆角、描边、阴影、控件状态和可复用交互都由 `ui_kit` 决定。以后做其他 macOS / Dear ImGui 项目时，沿用这套 token 与组件即可保持同一套外观。

## 分层

| 层 | 位置 | 职责 |
| --- | --- | --- |
| 颜色主题 | `ui_kit.h` 的 `ui::color`、`theme.cpp` | Light / Dark 动态调色板，固定深色弹层 / 纸面 / 媒体角标 token |
| 字体与光学字号 | `ui_kit.h` 的 `ui::type`、`ui_kit.cpp` | FreeType 加载、统一纵向度量、墨迹外框测量、语义字号 |
| 设计规格 | `ui_kit.h` 的 `space` / `radius` / `stroke` / `Elevation` | 间距、圆角、描边和投影层次 |
| 原子能力 | `ui_kit.cpp` | 文字、自动省略、换行、Lucide 图标、spinner、命中 / 焦点、`ui::button` |
| 通用组件 | `ui_kit_components.cpp` | `navItem`、`segmentedControl`、`textField`、`popupList`、`badge`、`toast` |
| 浮层行为 | `tooltip.cpp` | Tooltip 状态机与定位；外观取 `Elevation::Tooltip` 和 `Overlay*` token |

## 设计 token

- **颜色**：页面不写 `IM_COL32`，只引用 `ui::color::*`。会随主题变化的放 `Palette`（`theme.cpp`）；唯一主题强调色由 `Accent / AccentHover / AccentPressed / AccentSoft / AccentOnSoft / OnAccent` 表达，绿色 / 琥珀 / 红色只表示成功 / 警告 / 错误语义。固定深色弹层、媒体角标、浅色纸面等用 `Overlay*` / `Media*` / `Paper*` 常量。
- **字体**：只用 `ui::type::*` 语义字号和 `FontWeight`。不要向 `ImDrawList::AddText` 传裸字体；统一走 `ui::text` / `textMid` / `textCenter`。
- **间距**：`ui::space::xxs(2) / xs(4) / sm(6) / md(8) / lg(10) / xl(12) / xxl(16) / xxxl(20) / huge(24) / giant(32) / page(34)`。
- **圆角**：`ui::radius::xs(4) / sm(6) / md(8) / lg(10) / field(11) / xl(12) / media(13) / xxl(14) / card(18) / panel(22) / modal(24) / pill`。
- **描边**：`ui::stroke::hairline(1)`、`ui::stroke::focus(1.5)`。
- **投影**：`ui::drawElevation(dl, p0, p1, rounding, ui::Elevation::{Tooltip, Popup, Modal, Toast}, opacity)`。颜色、扩散、纵向偏移、透明度都封装在 `ui_kit.cpp`。

## 通用组件

### `ui::button`

所有按钮使用 `ButtonSpec` 选择 `GhostLight / Primary / Accent / OutlineDark / GhostDark`，高度自动映射语义字号。组件负责背景、边框、图标间距、spinner、hover / pressed / disabled / busy 与 Tooltip，同时自动登记 Accessibility 按钮。`Primary` 与 `Accent` 共享唯一的 `Accent / AccentHover / AccentPressed / OnAccent` 配色，保留两个名字只表示语义，不再出现第二套彩色按钮。

### `ui::navItem`

侧栏导航项。传入 `NavItemSpec{ id, label, icon, selected }` 和位置尺寸；选中 `Accent` 底、hover 中性底、图标 / 文字颜色、激活圆点全部由组件绘制。

### `ui::segmentedControl`

外观等分段选择。传入右侧中心点与 `SegmentedOption{ id, label, selected }` 列表；组件自动测量标签宽度，绘制轨道、边框、选中底板、hover，并返回 `clicked` 与轨道边界。

### `ui::textField`

单行输入框。承担背景、圆角、描边、hover / focus 青色描边、ImGui 内部 padding / 文字 / 选区颜色，并登记可编辑的 Accessibility `AXTextField`。页面只给 `TextFieldSpec{ a11y_label, hint, width, height, focused }` 与缓冲区。

### `ui::comboBoxField`

macOS Combo Box 输入区，结构、比例、焦点和按钮位置遵照 [macbetter Combo Box](https://macbetter.dev/docs/components/combo-box) 的 macOS 规格，颜色映射到本项目 token。macbetter 基准为 28pt 控件，LiteBili 的按钮与分段控件统一为 40pt，因此把全部线性规格等比放大 `40/28 ≈ 1.4286`：

- 40pt 字段、约 8.6pt 圆角、`SurfaceAlt` 填充、`LineStrong` 细边、约 11.4pt 左内边距、`type::Control` 18.5px 常规输入字；
- 右侧内嵌约 4.3pt 的 31.4pt 主题色 accent cap（`Accent` 底、`OnAccent` 约 15.7pt Lucide `chevron-down`），按下时稍微压暗；
- 有值或文本时在 cap 左侧显示约 22.9pt 实心圆清除按钮，圆内小叉使用字段底色；点击 trigger / clear 可分别展开列表与清空查询；
- 编辑时显示约 4.3pt、90% `Accent` 的焦点 halo；trigger 与 clear 各自登记 Accessibility 按钮，输入框登记为 `AXTextField`。

页面只传 `ComboBoxFieldSpec`、缓冲区和坐标；不再自行拼输入框样式或画箭头。

### `ui::popupList`

macbetter macOS Menu 风格的下拉列表。调用方提供过滤后的 `PopupListItem{ id, label, current, enabled, match_offset, match_length }` 与 `PopupListState`（页面持有，会话结束重置）。组件负责：

- `PopupSurface / PopupBorder`、`Elevation::Popup`、约 17.1pt 圆角、约 7.1pt 内边距；深色顶部带一条玻璃高光，列表与字段之间间距约 5.7pt（`sideOffset 4 × 40/28`）；
- 约 34.3pt 行高（macbetter 24pt × 40/28）、约 8.6pt 行圆角；当前选中 / 悬停 / 键盘高亮使用**整行实心 `Accent`** + `OnAccent` 文字与对勾；普通行 `Ink`，禁用 `Subtle`；
- 带可勾选列时所有行左侧预留约 31.4pt lead；当前项在行首约 11.4pt 处显示约 15.7pt Lucide 对勾，未选中不显示；查询命中的字节区间使用 `Strong` 字重加重；
- `↑/↓` 循环、高亮自动滚入可见区域、滚轮 / 触控板累计按行滚动；最多 12 行并按视口剩余高度自动收敛；overlay 细滚动条只在指针进入菜单时出现；空结果使用 18.5px `Muted` 左对齐文案；
- 候选项自动登记 Accessibility 按钮并消费 `AXPress` / 鼠标点击。

### `ui::badge`

封面角标：`BadgeKind::MediaLabel`（推荐理由）和 `MediaDuration`（时长）。`badgeSize()` 先测量胶囊尺寸，`badge()` 负责暗色底、圆角、白字与垂直居中。

### `ui::toast`

消息 Toast：自动按视口宽度省略、右下定位、`Elevation::Toast` 阴影、边框、强调色圆点、文字与淡出透明度，并登记 Accessibility 状态。

### Typography / Icon / Tooltip

- `ui::text`、`textMid`、`textCenter`、`ellipsize`、`wrapText`、`measureWidth`。
- `ui::icon`、`ui::spinner`，基于随包 Lucide 字体。
- `ui::tooltip` 的提交 / 计时 / 定位为独立模块，外观 token 与阴影仍由 `ui_kit` 提供。

## 页面边界

页面（`app_ui_*.cpp`）允许写：

- 内容字符串、数据格式化与业务状态；
- 布局坐标、卡片列宽、响应式尺寸和哪些组件放在哪里；
- 组件返回的点击索引 / 状态对应的业务动作。

页面不应该再写：

- `IM_COL32` 调色板、临时透明度颜色或投影层；
- 可复用控件的 hover / selected / disabled 样式；
- 裸 `InputText` 的 ImGui 样式栈、裸下拉列表绘制；
- 控件的 Accessibility 语义登记（通用组件内部完成）。

一次性插画（扫码登录的二维码、步骤连线、骨架屏动画形状）属于页面内容的构图；它们只能使用 `ui::color::*`、`ui::radius::*`、`ui::space::*`、`ui::drawElevation()` 等已命名 token，不能重新定义颜色或阴影语言。

## 在新项目复用

当前设计系统独立为 CMake 静态库 `litebili_ui`（`src/ui_kit.h`、`src/ui_kit.cpp`、`src/ui_kit_components.cpp`、`src/theme.cpp`、`src/tooltip.*`），只依赖 `litebili_imgui` 和不含业务控制器的 `litebili_core`（字体枚举 / 无障碍排队）；LiteBili 的可执行文件只链接它，不再把样式源码直接编进业务目标。新项目需要：

1. 在 CMake 链接 `litebili_ui`（或复用同组源文件），并把 `assets/fonts/lucide/` 加入资源包。
2. 启动时调用 `ui::configureImGuiStyle()`，设置 `ui::setTheme()`，再调用 `ui::loadFonts()`；平台层需提供 `platform::pingFangFontPath()` / `platform::resourcePath()` 等字体与资源定位函数。
3. 在自己的页面里只组合 `ui::button`、`ui::navItem`、`ui::segmentedControl`、`ui::textField` / `ui::comboBoxField`、`ui::popupList`、`ui::badge`、`ui::toast` 等组件，并用 `ui::space` / `ui::radius` / `ui::type` 排版。
4. 修改外观时改 token 或组件一次，所有页面同步生效；不要在业务页面覆盖样式。

后续若要发布成独立包，可直接分发 `litebili_ui` 目标及其字体资源；不要把业务控制器或 LiteBili 数据模型放进去。当前 `litebili_ui` 仍通过平台回调获取本机字体与资源路径，跨出本仓库时需要提供对应的 macOS 平台实现。
