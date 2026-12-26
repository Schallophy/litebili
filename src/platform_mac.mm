#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "platform.h"

#include <algorithm>
#include <cstdlib>
#include <unistd.h>

namespace platform {

std::string appSupportDir()
{
    NSArray<NSString*>* paths = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSString* base = paths.firstObject;
    if (!base)
        base = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support"];
    NSString* directory = [base stringByAppendingPathComponent:@"litebili"];
    return std::string(directory.UTF8String);
}

bool openUrl(const std::string& url)
{
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0)
        return false;
    @autoreleasepool {
        NSURL* ns_url = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (!ns_url)
            return false;
        return [[NSWorkspace sharedWorkspace] openURL:ns_url] == YES;
    }
}

std::string pingFangFontPath()
{
    @autoreleasepool {
        CTFontRef font = CTFontCreateWithName(CFSTR("PingFangSC-Regular"), 16.0, nullptr);
        if (font) {
            CFTypeRef url_attribute = CTFontCopyAttribute(font, kCTFontURLAttribute);
            if (url_attribute) {
                if (CFGetTypeID(url_attribute) == CFURLGetTypeID()) {
                    CFStringRef path = CFURLCopyFileSystemPath(static_cast<CFURLRef>(url_attribute), kCFURLPOSIXPathStyle);
                    if (path) {
                        std::string result = [(__bridge NSString*)path UTF8String];
                        CFRelease(path);
                        CFRelease(url_attribute);
                        CFRelease(font);
                        if (!result.empty() && ::access(result.c_str(), R_OK) == 0)
                            return result;
                        return {};
                    }
                }
                CFRelease(url_attribute);
            }
            CFRelease(font);
        }
    }

    // 少数系统版本可能把字体放在固定目录；作为 CoreText 查询失败时的兜底。
    const char* candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/AssetsV2/com_apple_MobileAsset_Font8/86ba2c91f017a3749571a82f2c6d890ac7ffb2fb.asset/AssetData/PingFang.ttc",
    };
    for (const char* candidate : candidates) {
        if (::access(candidate, R_OK) == 0)
            return candidate;
    }
    return {};
}

std::string chooseFontFile()
{
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        panel.resolvesAliases = YES;
        panel.prompt = @"选择";
        panel.message = @"选择字体文件（TTF / OTF / TTC）";

        NSMutableArray<UTType*>* types = [NSMutableArray array];
        for (NSString* extension in @[@"ttf", @"otf", @"ttc", @"otc"]) {
            UTType* type = [UTType typeWithFilenameExtension:extension];
            if (type)
                [types addObject:type];
        }
        if (types.count > 0)
            panel.allowedContentTypes = types;

        if ([panel runModal] != NSModalResponseOK || !panel.URL)
            return {};
        return std::string(panel.URL.path.UTF8String);
    }
}

int initialToolTipDelayMs()
{
    @autoreleasepool {
        // NSInitialToolTipDelay 以毫秒存储在全局偏好域；未设置时 AppKit 使用自身默认值。
        id value = [[NSUserDefaults standardUserDefaults] objectForKey:@"NSInitialToolTipDelay"];
        if ([value isKindOfClass:[NSNumber class]]) {
            const long long milliseconds = [value longLongValue];
            if (milliseconds > 0 && milliseconds <= 2147483647LL)
                return static_cast<int>(milliseconds);
        }
        return 0;
    }
}

void applyApplicationAppearance(AppearanceMode mode)
{
    @autoreleasepool {
        switch (mode) {
        case AppearanceMode::Light:
            NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
            break;
        case AppearanceMode::Dark:
            NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
            break;
        case AppearanceMode::System:
            NSApp.appearance = nil;
            break;
        }
    }
}

bool applicationUsesDarkAppearance()
{
    @autoreleasepool {
        NSAppearance* appearance = NSApp.effectiveAppearance;
        if (!appearance)
            return false;
        NSString* match = [appearance bestMatchFromAppearancesWithNames:@[
            NSAppearanceNameAqua, NSAppearanceNameDarkAqua
        ]];
        return [match isEqualToString:NSAppearanceNameDarkAqua];
    }
}

std::vector<std::string> installedFontFamilies()
{
    @autoreleasepool {
        NSArray<NSString*>* names = CFBridgingRelease(CTFontManagerCopyAvailableFontFamilyNames());
        std::vector<std::string> families;
        if (!names)
            return families;
        families.reserve(names.count);
        for (NSString* name in names) {
            if (name.length == 0 || [name hasPrefix:@"."])
                continue;
            const char* utf8 = name.UTF8String;
            if (utf8 && *utf8)
                families.emplace_back(utf8);
        }
        std::sort(families.begin(), families.end(), [](const std::string& a, const std::string& b) {
            NSString* left = [NSString stringWithUTF8String:a.c_str()];
            NSString* right = [NSString stringWithUTF8String:b.c_str()];
            return [left localizedCaseInsensitiveCompare:right] == NSOrderedAscending;
        });
        return families;
    }
}

std::string fontFilePathForFamily(const std::string& family)
{
    @autoreleasepool {
        if (family.empty())
            return {};
        NSString* name = [NSString stringWithUTF8String:family.c_str()];
        if (!name)
            return {};
        NSDictionary* attributes = @{(__bridge NSString*)kCTFontFamilyNameAttribute : name};
        CTFontDescriptorRef descriptor = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attributes);
        if (!descriptor)
            return {};
        CTFontRef font = CTFontCreateWithFontDescriptor(descriptor, 16.0, nullptr);
        CFRelease(descriptor);
        if (!font)
            return {};
        CFTypeRef attribute = CTFontCopyAttribute(font, kCTFontURLAttribute);
        CFRelease(font);
        if (!attribute)
            return {};
        NSURL* url = CFBridgingRelease(attribute);
        if (![url isKindOfClass:[NSURL class]] || ![url isFileURL])
            return {};
        const char* utf8 = url.path.UTF8String;
        return utf8 ? std::string(utf8) : std::string();
    }
}

std::string resourcePath(const std::string& filename)
{
    @autoreleasepool {
        NSString* name = [NSString stringWithUTF8String:filename.c_str()];
        NSString* directory = [[NSBundle mainBundle] resourcePath];
        if (!name || !directory)
            return {};
        NSString* path = [directory stringByAppendingPathComponent:name];
        if (![[NSFileManager defaultManager] fileExistsAtPath:path])
            return {};
        return std::string(path.UTF8String);
    }
}

} // namespace platform
