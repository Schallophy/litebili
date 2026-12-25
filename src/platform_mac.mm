#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>

#include "platform.h"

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

} // namespace platform
