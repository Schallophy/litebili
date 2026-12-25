#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "texture_cache.h"

#include <cstdint>
#include <unordered_map>
#include <utility>

struct TextureCache::Impl {
    id<MTLDevice> device = nil;
    std::unordered_map<std::string, void*> textures; // CFBridgingRetain 后的 id<MTLTexture>
};

TextureCache::TextureCache(void* mtl_device)
    : impl_(std::make_unique<Impl>())
{
    impl_->device = (__bridge id<MTLDevice>)mtl_device;
}

TextureCache::~TextureCache()
{
    for (const auto& [key, retained] : impl_->textures) {
        if (retained)
            CFRelease(retained);
    }
}

bool TextureCache::upload(const ImageResult& image)
{
    if (!image.ok || image.width <= 0 || image.height <= 0 || image.rgba.empty())
        return false;
    if (impl_->textures.contains(image.key))
        return true;

    @autoreleasepool {
        MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                               width:(NSUInteger)image.width
                                                                                              height:(NSUInteger)image.height
                                                                                           mipmapped:NO];
        descriptor.usage = MTLTextureUsageShaderRead;
#if defined(__arm64__) || defined(__aarch64__)
        descriptor.storageMode = MTLStorageModeShared;
#else
        descriptor.storageMode = MTLStorageModeManaged;
#endif

        id<MTLTexture> texture = [impl_->device newTextureWithDescriptor:descriptor];
        if (!texture)
            return false;
        const NSUInteger bytes_per_row = static_cast<NSUInteger>(image.width) * 4;
        if (image.rgba.size() < bytes_per_row * static_cast<size_t>(image.height))
            return false;
        [texture replaceRegion:MTLRegionMake2D(0, 0, static_cast<NSUInteger>(image.width), static_cast<NSUInteger>(image.height))
                   mipmapLevel:0
                     withBytes:image.rgba.data()
                   bytesPerRow:bytes_per_row];

        void* retained = (void*)CFBridgingRetain(texture);
        impl_->textures.emplace(image.key, retained);
        return true;
    }
}

ImTextureID TextureCache::get(const std::string& key) const
{
    const auto it = impl_->textures.find(key);
    if (it == impl_->textures.end())
        return ImTextureID_Invalid;
    return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(it->second));
}

bool TextureCache::contains(const std::string& key) const
{
    return impl_->textures.contains(key);
}

size_t TextureCache::count() const
{
    return impl_->textures.size();
}
