#include "platform/macos/MacMenuBar.hpp"

#include "platform/macos/MacMenuBarContent.hpp"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace
{

class MenuBarActionSink
{
public:
    virtual ~MenuBarActionSink() = default;
    virtual void show_metric(OITMenuBarMetricKind kind, NSStatusBarButton* button) = 0;
    virtual void request(lt::MacMenuBarCommand command) = 0;
};

NSString* ns_string(std::string const& value)
{
    NSString* text = [NSString stringWithUTF8String:value.c_str()];
    return text == nil ? @"" : text;
}

std::string compact_rate(double bytes_per_second)
{
    struct Unit
    {
        double divisor;
        char const* suffix;
    };
    Unit const units[] = {
            {1024.0 * 1024.0 * 1024.0, "G"},
            {1024.0 * 1024.0, "M"},
            {1024.0, "K"},
            {1.0, "B"},
    };

    double const value = std::max(0.0, bytes_per_second);
    for (auto const& unit : units)
    {
        if (value < unit.divisor && unit.divisor > 1.0)
        {
            continue;
        }

        double const scaled = value / unit.divisor;
        std::ostringstream out;
        out << std::fixed << std::setprecision(scaled >= 10.0 || unit.divisor == 1.0 ? 0 : 1) << scaled
            << unit.suffix;
        return out.str();
    }
    return "0B";
}

NSString* symbol_image_name(OITMenuBarMetricKind kind)
{
    switch (kind)
    {
        case OITMenuBarMetricCpu:
            return @"cpu";
        case OITMenuBarMetricMemory:
            return @"memorychip";
        case OITMenuBarMetricGpu:
            return @"display";
        case OITMenuBarMetricNetwork:
            return @"network";
    }
    return @"gauge";
}

NSString* metric_name(OITMenuBarMetricKind kind)
{
    switch (kind)
    {
        case OITMenuBarMetricCpu:
            return @"CPU";
        case OITMenuBarMetricMemory:
            return @"Memory";
        case OITMenuBarMetricGpu:
            return @"GPU";
        case OITMenuBarMetricNetwork:
            return @"Network";
    }
    return @"OIT";
}

} // namespace

@interface OITMacMenuBarDelegate : NSObject <OITMenuBarContentDelegate> {
  @private
    MenuBarActionSink* sink_;
}

- (instancetype)initWithSink:(MenuBarActionSink*)sink;
- (void)statusItemClicked:(id)sender;

@end

@implementation OITMacMenuBarDelegate

- (instancetype)initWithSink:(MenuBarActionSink*)sink
{
    self = [super init];
    if (self != nil)
    {
        sink_ = sink;
    }
    return self;
}

- (void)statusItemClicked:(id)sender
{
    NSStatusBarButton* button = [sender isKindOfClass:[NSStatusBarButton class]] ? sender : nil;
    if (button == nil || sink_ == nullptr)
    {
        return;
    }
    sink_->show_metric(static_cast<OITMenuBarMetricKind>(button.tag), button);
}

- (void)menuBarContentRequestedOpen
{
    sink_->request(lt::MacMenuBarCommand::open);
}

- (void)menuBarContentRequestedSettings
{
    sink_->request(lt::MacMenuBarCommand::settings);
}

- (void)menuBarContentRequestedRefresh
{
    sink_->request(lt::MacMenuBarCommand::refresh);
}

- (void)menuBarContentRequestedQuit
{
    sink_->request(lt::MacMenuBarCommand::quit);
}

@end

namespace lt
{

struct MacMenuBar::Impl : MenuBarActionSink
{
    Impl()
    {
        delegate = [[OITMacMenuBarDelegate alloc] initWithSink:this];
        content = [[OITMenuBarContentController alloc] init];
        content.delegate = delegate;
        popover = [[NSPopover alloc] init];
        popover.behavior = NSPopoverBehaviorTransient;
        popover.animates = YES;
        popover.contentViewController = content;
    }

    ~Impl() override
    {
        remove_item(cpu_item);
        remove_item(memory_item);
        remove_item(gpu_item);
        remove_item(network_item);
        [popover close];
        popover.contentViewController = nil;
        content.delegate = nil;
        [popover release];
        [content release];
        [delegate release];
    }

    void apply_settings(MacMenuBarSettings value)
    {
        settings = value;
        set_item_enabled(cpu_item, OITMenuBarMetricCpu, settings.cpu);
        set_item_enabled(memory_item, OITMenuBarMetricMemory, settings.memory);
        set_item_enabled(gpu_item, OITMenuBarMetricGpu, settings.gpu);
        set_item_enabled(network_item, OITMenuBarMetricNetwork, settings.network);
        update_titles();
    }

    void update(MenuBarMetrics const& value)
    {
        metrics = value;
        stale = calculate_stale();
        update_titles();
        refresh_content_if_visible();
    }

    void update_health(bool is_paused, int interval_ms, std::string value)
    {
        bool const old_stale = stale;
        bool const changed = paused != is_paused || refresh_ms != interval_ms || error != value;
        paused = is_paused;
        refresh_ms = std::clamp(interval_ms, 250, 5000);
        error = std::move(value);
        stale = calculate_stale();
        if (!changed && old_stale == stale)
        {
            return;
        }

        update_titles();
        refresh_content_if_visible();
    }

    [[nodiscard]] bool has_visible_items() const
    {
        return cpu_item != nil || memory_item != nil || gpu_item != nil || network_item != nil;
    }

    MacMenuBarCommand take_command()
    {
        MacMenuBarCommand const result = command;
        command = MacMenuBarCommand::none;
        return result;
    }

    void show_metric(OITMenuBarMetricKind kind, NSStatusBarButton* button) override
    {
        if (popover.shown && active_kind == kind)
        {
            [popover performClose:nil];
            return;
        }
        if (popover.shown)
        {
            [popover close];
        }

        active_kind = kind;
        [content setMetricKind:kind];
        refresh_content();
        [popover showRelativeToRect:button.bounds ofView:button preferredEdge:NSRectEdgeMinY];
    }

    void request(MacMenuBarCommand value) override
    {
        command = value;
        if (value != MacMenuBarCommand::refresh)
        {
            [popover performClose:nil];
        }
    }

private:
    void set_item_enabled(NSStatusItem*& item, OITMenuBarMetricKind kind, bool enabled)
    {
        if (!enabled)
        {
            remove_item(item);
            return;
        }
        if (item != nil)
        {
            return;
        }

        item = [[[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength] retain];
        NSString* name = metric_name(kind);
        item.autosaveName = [NSString stringWithFormat:@"io.github.aelxtpt.oit.%@", name.lowercaseString];
        NSStatusBarButton* button = item.button;
        button.tag = kind;
        button.target = delegate;
        button.action = @selector(statusItemClicked:);
        button.toolTip = [NSString stringWithFormat:@"OIT %@", name];
        [button setAccessibilityLabel:[NSString stringWithFormat:@"OIT %@ monitor", name]];

        if (@available(macOS 11.0, *))
        {
            NSImage* image = [NSImage imageWithSystemSymbolName:symbol_image_name(kind)
                                       accessibilityDescription:name];
            [image setTemplate:YES];
            button.image = image;
            button.imagePosition = NSImageLeading;
        }
    }

    void remove_item(NSStatusItem*& item)
    {
        if (item == nil)
        {
            return;
        }
        if (popover.shown)
        {
            [popover close];
        }
        item.button.target = nil;
        [[NSStatusBar systemStatusBar] removeStatusItem:item];
        [item release];
        item = nil;
    }

    [[nodiscard]] bool calculate_stale() const
    {
        if (!metrics.has_snapshot)
        {
            return false;
        }
        auto const threshold = std::chrono::milliseconds(std::max(5000, refresh_ms * 2));
        return std::chrono::steady_clock::now() - metrics.received_at > threshold;
    }

    NSString* warning_suffix() const
    {
        return stale || !error.empty() ? @" !" : @"";
    }

    void update_percent_item(NSStatusItem* item, std::optional<double> value, OITMenuBarMetricKind kind)
    {
        if (item == nil)
        {
            return;
        }

        NSString* prefix = item.button.image == nil ? [NSString stringWithFormat:@"%@ ", metric_name(kind)] : @" ";
        NSString* displayed = value ? [NSString stringWithFormat:@"%@%.0f%%%@", prefix, *value, warning_suffix()]
                                    : [NSString stringWithFormat:@"%@--%@", prefix, warning_suffix()];
        item.button.title = displayed;
        NSString* target = metrics.target_label.empty() ? @"waiting" : ns_string(metrics.target_label);
        NSString* tooltip = [NSString stringWithFormat:@"OIT %@ | target %@", metric_name(kind), target];
        if (paused)
        {
            tooltip = [tooltip stringByAppendingString:@" | paused"];
        }
        if (!error.empty())
        {
            tooltip = [tooltip stringByAppendingFormat:@" | %@", ns_string(error)];
        }
        item.button.toolTip = tooltip;
        [item.button setAccessibilityValue:displayed];
    }

    void update_titles()
    {
        std::optional<double> cpu;
        std::optional<double> memory;
        if (metrics.has_snapshot)
        {
            cpu = metrics.cpu_percent;
            memory = metrics.memory_percent;
        }
        update_percent_item(cpu_item, cpu, OITMenuBarMetricCpu);
        update_percent_item(memory_item, memory, OITMenuBarMetricMemory);
        update_percent_item(gpu_item, metrics.gpu_percent, OITMenuBarMetricGpu);

        if (network_item != nil)
        {
            NSString* prefix = network_item.button.image == nil ? @"Network " : @" ";
            NSString* value = metrics.has_snapshot
                                      ? [NSString stringWithFormat:@"%@↓%@ ↑%@%@",
                                                                   prefix,
                                                                   ns_string(compact_rate(metrics.network_rx_bytes_per_sec)),
                                                                   ns_string(compact_rate(metrics.network_tx_bytes_per_sec)),
                                                                   warning_suffix()]
                                      : [NSString stringWithFormat:@"%@--%@", prefix, warning_suffix()];
            network_item.button.title = value;
            NSString* target = metrics.target_label.empty() ? @"waiting" : ns_string(metrics.target_label);
            NSString* tooltip = [NSString stringWithFormat:@"OIT Network | target %@", target];
            if (paused)
            {
                tooltip = [tooltip stringByAppendingString:@" | paused"];
            }
            if (!error.empty())
            {
                tooltip = [tooltip stringByAppendingFormat:@" | %@", ns_string(error)];
            }
            network_item.button.toolTip = tooltip;
            [network_item.button setAccessibilityValue:value];
        }
    }

    void refresh_content()
    {
        NSString* error_text = ns_string(error);
        [content updateMetrics:metrics paused:paused stale:stale error:error_text];
    }

    void refresh_content_if_visible()
    {
        if (popover.shown)
        {
            refresh_content();
        }
    }

    MacMenuBarSettings settings;
    MenuBarMetrics metrics;
    OITMacMenuBarDelegate* delegate = nil;
    OITMenuBarContentController* content = nil;
    NSPopover* popover = nil;
    NSStatusItem* cpu_item = nil;
    NSStatusItem* memory_item = nil;
    NSStatusItem* gpu_item = nil;
    NSStatusItem* network_item = nil;
    OITMenuBarMetricKind active_kind = OITMenuBarMetricCpu;
    MacMenuBarCommand command = MacMenuBarCommand::none;
    bool paused = false;
    bool stale = false;
    int refresh_ms = 1000;
    std::string error;
};

MacMenuBar::MacMenuBar()
{
    @autoreleasepool
    {
        impl_ = std::make_unique<Impl>();
    }
}

MacMenuBar::~MacMenuBar()
{
    @autoreleasepool
    {
        impl_.reset();
    }
}

void MacMenuBar::apply_settings(MacMenuBarSettings settings)
{
    @autoreleasepool
    {
        impl_->apply_settings(settings);
    }
}

void MacMenuBar::update(MenuBarMetrics const& metrics)
{
    @autoreleasepool
    {
        impl_->update(metrics);
    }
}

void MacMenuBar::update_health(bool paused, int refresh_ms, std::string error)
{
    @autoreleasepool
    {
        impl_->update_health(paused, refresh_ms, std::move(error));
    }
}

bool MacMenuBar::has_visible_items() const
{
    return impl_->has_visible_items();
}

MacMenuBarCommand MacMenuBar::take_command()
{
    return impl_->take_command();
}

} // namespace lt
