# Third-party notices

litebili bundles the following third-party components. Their licenses are reproduced in the respective directories.

| Component | Version | License | Location |
| --- | --- | --- | --- |
| Dear ImGui（含 `misc/freetype` 字体加载器） | 1.93.1 | MIT | `third_party/imgui/` (see `LICENSE.txt`) |
| nlohmann/json | 3.11.3 | MIT | `third_party/json/` (see `LICENSE.MIT`) |
| QR Code generator (Project Nayuki) | 1.8.0 | MIT | `third_party/qrcodegen/` (see `LICENSE`) |

Build-time dependencies not vendored in this repository:

- GLFW 3.3+ (zlib/libpng license), installed through Homebrew.
- FreeType 2.13+ (FreeType License or GPLv2), installed through Homebrew.
- libcurl (curl license), provided by macOS.
- Apple system frameworks: Metal, MetalKit, QuartzCore, Cocoa, Foundation, ImageIO, CoreGraphics, CoreFoundation, CommonCrypto.
