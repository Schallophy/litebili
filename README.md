# litebili

轻量、原生的 B 站 macOS 桌面客户端。使用 C++20、Dear ImGui 和 Metal 后端。

第一版只做两件事：**首页浏览** 和 **账号登录**。不内置网页视图，不依赖 Electron。

![litebili 首页](docs/screenshots/home.png)

## 第一版功能

- **首页推荐**：WBI 签名的推荐流；登录后使用带会话的请求，推荐会随账号变化。
- **全站热门**：独立的批次队列，预载水位与推荐流一致。
- **批次导航**：默认每批展示 8 个视频，固定 4 列 × 2 行；`上一批` / `换一批` / `下一批`。
- **预载下一轮**：当前批之后剩余的视频不足一轮时，后台补拉下一轮。一轮有多少条由接口决定，不由界面假定。
- **换一批**：追加新的一轮并落到新内容所在批；预载在飞时先等它落地，再发新请求。尾部未满的批由新内容补齐。
- **去重**：同一会话内按 BV 号跳过已展示条目；整轮重复不会破坏当前窗口。
- **扫码登录**：B 站官方二维码接口；轮询扫码 / 已扫码待确认 / 过期；成功后读取账号信息。
- **会话保存**：登录 Cookie 只保存在本机 `~/Library/Application Support/litebili/session.json`（目录 `0700`、文件 `0600`），可退出登录清除。
- **浏览体验**：封面与头像在后台下载并解码，UI 线程只上传 Metal 纹理；点击视频卡片在默认浏览器打开视频页。

应用内播放、搜索、动态、收藏、评论、私信等不在第一版范围内。

## 截图

| 全站热门 | 扫码登录 |
| --- | --- |
| ![热门](docs/screenshots/popular.png) | ![扫码登录](docs/screenshots/login.png) |

## 构建与运行

环境：macOS 13+、Xcode Command Line Tools、Homebrew。

```sh
brew install glfw cmake ninja
make build      # RelWithDebInfo，生成 build/litebili.app
make run        # 打开 build/litebili.app
make test       # 构建并运行核心测试
```

不使用 `make` 也可以直接调用 CMake：

```sh
/opt/homebrew/bin/cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/opt/homebrew
/opt/homebrew/bin/cmake --build build
```

依赖：

- 系统提供：Metal / MetalKit / QuartzCore / Cocoa / ImageIO / CoreGraphics / libcurl / CommonCrypto。
- Homebrew 提供：GLFW 3.3+。
- 已随仓库放在 `third_party/`：Dear ImGui 1.93.1、nlohmann/json 3.11.3、QR Code generator 1.8.0。

## 快捷键

| 操作 | 快捷键 |
| --- | --- |
| 换一批 | `⌘R`（Windows 键位下也接受 `Ctrl+R`） |
| 上一批 | `⌘←` |
| 下一批 | `⌘→` |
| 关闭登录弹窗 | `Esc` |
| 键盘聚焦控件 | `Tab` / `Shift+Tab`，`Enter` 或空格触发 |

## 目录结构

```text
src/
  app.h / app.cpp          应用入口、异步结果分发、结果队列
  app_impl.h               AppImpl 内部声明（控制器与绘制层共用）
  app_feed.cpp             首页批次控制器：启动、预载、翻批、换一批
  app_auth.cpp             账号验证、扫码登录、会话保存与失效
  app_ui_chrome.cpp        根窗口、侧栏、头像、Toast
  app_ui_home.cpp          首页排版、批次导航条、卡片网格、错误态
  app_ui_login.cpp         登录弹窗与二维码绘制
  ui_kit.h / ui_kit.cpp    字体、调色板、图标、文字度量、Button 组件
  batch_feed.h / .cpp      批次队列状态机（纯逻辑，无 UI / 网络依赖）
  bilibili.h / .cpp        B 站接口、WBI 签名、JSON 解析、轮询
  http.h / .cpp            libcurl 封装（响应头、超时、取消）
  image_loader.*           后台图片线程池
  image_decode_mac.mm      ImageIO 解码与缩放
  texture_cache.*          RGBA → Metal 纹理
  storage.*                会话序列化与本地文件
  format.* / model.h       格式化与数据模型
  main.mm                  GLFW + Metal 窗口与渲染循环
assets/                    AppIcon.icns 与 1024 源图（由脚本生成）
scripts/generate_icon.py   用 Pillow 几何绘制图标并调用 iconutil
tests/
  test_core.cpp            批次状态机、WBI、解析、会话存储
docs/
  architecture.md          线程模型、状态机与登录流程
  batch-navigation.md      批次导航规格与边界行为
third_party/               随仓库的第三方源码与许可证
```

图标由代码绘制，修改参数后重新生成：

```sh
python3 scripts/generate_icon.py   # 需要 Pillow 与 macOS iconutil
```

## 数据与隐私

- 应用只访问 B 站公开 Web 接口、`passport.bilibili.com` 登录接口及 `hdslb.com` 图片 CDN。
- 不读取、不保存账号密码；扫码确认在手机 App 内完成。
- 登录会话：`~/Library/Application Support/litebili/session.json`，包含 Cookie 与账号展示信息；只在本机保存。
- 退出登录删除会话文件，并重置推荐队列；下一次未登录启动不会发送旧 Cookie。
- 登录 Cookie 同时以 `0600` 权限保存；不要把该文件提交到仓库或分享给他人。

## 本地检查开关

仅用于截图与冒烟检查，正常启动不触发：

```sh
LITEBILI_TAB=popular ./build/litebili.app/Contents/MacOS/litebili     # 启动即进入全站热门
LITEBILI_OPEN_LOGIN=1 ./build/litebili.app/Contents/MacOS/litebili    # 启动即打开扫码登录
```

## 已知边界

- B 站 Web 接口没有稳定性承诺；接口字段或风控策略变化时，相应解析与提示会需要更新。
- 推荐流条数、热门榜条数由接口决定；接口给的不足 8 条时，该批只显示实际条数。
- 登录成功后的真实账号读取与推荐刷新已按协议接入，但自动化测试不包含手机扫码确认这一步。
- 第一版点击卡片会调用系统默认浏览器；应用内播放器留待后续版本。

## 许可

项目代码采用 MIT License，见 [LICENSE](LICENSE)。第三方组件及其许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

litebili 是独立项目，与哔哩哔哩官方无关联。
