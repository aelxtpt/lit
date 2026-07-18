#include "platform/macos/MacApplication.hpp"

#import <AppKit/AppKit.h>

#include <string>

namespace lt
{

bool set_macos_application_icon(std::filesystem::path const& path)
{
    std::string const path_value = path.string();

    @autoreleasepool
    {
        NSString* file_path = [NSString stringWithUTF8String:path_value.c_str()];
        if (file_path == nil)
        {
            return false;
        }

        NSImage* icon = [[NSImage alloc] initWithContentsOfFile:file_path];
        if (icon == nil)
        {
            return false;
        }

        [[NSApplication sharedApplication] setApplicationIconImage:icon];
        [icon release];
        return true;
    }
}

} // namespace lt
