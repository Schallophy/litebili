#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include "image_decode.h"

#include <algorithm>
#include <cmath>

bool decodeImageRgba(const std::vector<uint8_t>& bytes, int max_pixel_size, DecodedImage& out,
                     bool preserve_alpha)
{
    out = {};
    if (bytes.empty())
        return false;

    CFDataRef data = CFDataCreate(kCFAllocatorDefault, bytes.data(), static_cast<CFIndex>(bytes.size()));
    if (!data)
        return false;

    CGImageSourceRef source = CGImageSourceCreateWithData(data, nullptr);
    CFRelease(data);
    if (!source)
        return false;

    const int limit = std::max(16, max_pixel_size);
    NSDictionary* options = @{
        (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
        (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize : @(limit),
        (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform : @YES,
        (__bridge NSString*)kCGImageSourceShouldCacheImmediately : @YES,
    };
    CGImageRef image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
    CFRelease(source);
    if (!image)
        return false;

    const size_t width = CGImageGetWidth(image);
    const size_t height = CGImageGetHeight(image);
    if (width == 0 || height == 0 || width > 4096 || height > 4096) {
        CGImageRelease(image);
        return false;
    }

    const size_t bytes_per_row = width * 4;
    std::vector<uint8_t> pixels(bytes_per_row * height, 0);
    CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
    if (!color_space) {
        CGImageRelease(image);
        return false;
    }

    const CGBitmapInfo bitmap_info = static_cast<CGBitmapInfo>(
        static_cast<uint32_t>(preserve_alpha ? kCGImageAlphaPremultipliedLast : kCGImageAlphaNoneSkipLast)
        | static_cast<uint32_t>(kCGBitmapByteOrder32Big));
    CGContextRef context = CGBitmapContextCreate(pixels.data(), width, height, 8, bytes_per_row, color_space,
                                                 bitmap_info);
    CGColorSpaceRelease(color_space);
    if (!context) {
        CGImageRelease(image);
        return false;
    }

    CGContextSetBlendMode(context, kCGBlendModeCopy);
    CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
    CGContextDrawImage(context, CGRectMake(0, 0, static_cast<CGFloat>(width), static_cast<CGFloat>(height)), image);
    CGContextRelease(context);
    CGImageRelease(image);

    if (preserve_alpha) {
        // CoreGraphics 输出预乘 alpha；ImGui 使用直通 alpha 混合，这里还原为直通 RGBA。
        for (size_t i = 0; i < pixels.size(); i += 4) {
            const uint32_t alpha = pixels[i + 3];
            if (alpha == 0 || alpha == 255)
                continue;
            for (size_t channel = 0; channel < 3; ++channel) {
                const uint32_t value = pixels[i + channel];
                pixels[i + channel] = static_cast<uint8_t>(std::min<uint32_t>(255, (value * 255 + alpha / 2) / alpha));
            }
        }
    }

    out.width = static_cast<int>(width);
    out.height = static_cast<int>(height);
    out.rgba = std::move(pixels);
    return true;
}
