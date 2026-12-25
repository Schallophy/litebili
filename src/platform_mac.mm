#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>

#include "platform.h"

#include <cstdlib>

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

} // namespace platform
