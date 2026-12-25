#pragma once

#include "image_loader.h"
#include "imgui.h"

#include <memory>
#include <string>

// 把解码后的 RGBA 图像上传为 Metal 纹理；返回的 ImTextureID 可直接交给 ImGui。
class TextureCache {
public:
    explicit TextureCache(void* mtl_device);
    ~TextureCache();

    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    bool upload(const ImageResult& image);
    ImTextureID get(const std::string& key) const;
    bool contains(const std::string& key) const;
    size_t count() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
