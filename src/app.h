#pragma once

#include "ui_kit.h"

#include <memory>

class TextureCache;
struct AppImpl;

class App {
public:
    App(TextureCache& textures, ui::Fonts fonts);
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // 每帧在 ImGui::NewFrame() 之后、ImGui::Render() 之前调用。
    void update();

private:
    std::unique_ptr<AppImpl> impl_;
};
