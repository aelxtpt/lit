#include "platform/macos/MacApplication.hpp"

#import <AppKit/AppKit.h>

#include <cstdlib>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

constexpr char const* elevated_gui_environment = "OIT_MACOS_ELEVATED_GUI";

void activate_elevated_gui()
{
    NSString* bundle_identifier = [[NSBundle mainBundle] bundleIdentifier];
    if (bundle_identifier == nil)
    {
        return;
    }

    pid_t const current_pid = getpid();
    for (NSRunningApplication* application in
         [NSRunningApplication runningApplicationsWithBundleIdentifier:bundle_identifier])
    {
        if ([application processIdentifier] == current_pid)
        {
            continue;
        }

        [application activateWithOptions:NSApplicationActivateAllWindows];
        return;
    }
}

} // namespace

@interface OITElevatedGuiProxyDelegate : NSObject <NSApplicationDelegate>
@end

@implementation OITElevatedGuiProxyDelegate

- (BOOL)applicationShouldHandleReopen:(NSApplication*)sender hasVisibleWindows:(BOOL)hasVisibleWindows
{
    (void)sender;
    (void)hasVisibleWindows;
    activate_elevated_gui();
    return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
    (void)sender;
    activate_elevated_gui();
    return NSTerminateCancel;
}

@end

namespace
{

int wait_status_to_exit_code(int status)
{
    if (WIFEXITED(status))
    {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status))
    {
        return 128 + WTERMSIG(status);
    }
    return 1;
}

} // namespace

namespace lt
{

void configure_macos_application()
{
    @autoreleasepool
    {
        if (std::getenv(elevated_gui_environment) == nullptr)
        {
            return;
        }

        NSApplication* application = [NSApplication sharedApplication];
        [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [application activateIgnoringOtherApps:YES];
    }
}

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

int wait_for_macos_elevated_gui(pid_t authorization_process)
{
    @autoreleasepool
    {
        NSApplication* application = [NSApplication sharedApplication];
        id<NSApplicationDelegate> previous_delegate = [application delegate];
        OITElevatedGuiProxyDelegate* proxy_delegate = [[OITElevatedGuiProxyDelegate alloc] init];
        [application setDelegate:proxy_delegate];
        [application setActivationPolicy:NSApplicationActivationPolicyRegular];

        int status = 0;
        while (true)
        {
            pid_t const result = waitpid(authorization_process, &status, WNOHANG);
            if (result == authorization_process)
            {
                break;
            }
            if (result == -1)
            {
                status = 1 << 8;
                break;
            }

            @autoreleasepool
            {
                NSDate* until = [NSDate dateWithTimeIntervalSinceNow:0.05];
                NSEvent* event = [application nextEventMatchingMask:NSEventMaskAny
                                                          untilDate:until
                                                             inMode:NSDefaultRunLoopMode
                                                            dequeue:YES];
                if (event != nil)
                {
                    [application sendEvent:event];
                }
            }
        }

        [application setDelegate:previous_delegate];
        [proxy_delegate release];
        return wait_status_to_exit_code(status);
    }
}

} // namespace lt
