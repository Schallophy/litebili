#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include "image_decode.h"

#include <algorithm>
#include <cmath>

bool decodeImageRgba(const std::vector<uint8_t>& bytes, int max_pixel_size, DecodedImage& out)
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
        static_cast<uint32_t>(kCGImageAlphaNoneSkipLast) | static_cast<uint32_t>(kCGBitmapByteOrder32Big));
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

    out.width = static_cast<int>(width);
    out.height = static_cast<int>(height);
    out.rgba = std::move(pixels);
    return true;
}
