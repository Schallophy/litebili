#pragma once

// 离屏 Metal 渲染 + ImGui 输入注入。无需窗口、无需前台激活。
// 由 main 在识别到 --headless 后调用，参数从 argv[2] 开始解析。
int runHeadless(int argc, char** argv);
