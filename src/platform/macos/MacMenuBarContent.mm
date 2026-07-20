#include "platform/macos/MacMenuBarContent.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace
{

NSString* ns_string(std::string const& value)
{
    NSString* text = [NSString stringWithUTF8String:value.c_str()];
    return text == nil ? @"" : text;
}

std::string format_bytes(uint64_t value)
{
    char const* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double scaled = static_cast<double>(value);
    std::size_t unit = 0;
    while (scaled >= 1024.0 && unit + 1 < std::size(units))
    {
        scaled /= 1024.0;
        ++unit;
    }

    std::ostringstream out;
    out << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << scaled << ' ' << units[unit];
    return out.str();
}

std::string format_rate(double value)
{
    if (value < 0.0)
    {
        value = 0.0;
    }
    return format_bytes(static_cast<uint64_t>(value)) + "/s";
}

NSString* percent_text(double value)
{
    return [NSString stringWithFormat:@"%.0f%%", std::clamp(value, 0.0, 100.0)];
}

NSString* update_age_text(lt::MenuBarMetrics const& metrics)
{
    if (!metrics.has_snapshot)
    {
        return @"waiting for data";
    }

    auto const elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - metrics.received_at);
    auto const seconds = std::max<int64_t>(0, elapsed.count());
    if (seconds < 2)
    {
        return @"updated now";
    }
    if (seconds < 60)
    {
        return [NSString stringWithFormat:@"updated %llds ago", static_cast<long long>(seconds)];
    }
    return [NSString stringWithFormat:@"updated %lldm ago", static_cast<long long>(seconds / 60)];
}

NSTextField* label(NSString* text, CGFloat size, NSColor* color, BOOL bold)
{
    NSTextField* field = [NSTextField labelWithString:text == nil ? @"" : text];
    field.font = bold ? [NSFont boldSystemFontOfSize:size] : [NSFont systemFontOfSize:size];
    field.textColor = color;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    field.maximumNumberOfLines = 1;
    return field;
}

NSView* separator()
{
    NSBox* box = [[[NSBox alloc] initWithFrame:NSZeroRect] autorelease];
    box.boxType = NSBoxSeparator;
    return box;
}

NSStackView* metric_row(NSString* name, NSString* value)
{
    NSTextField* name_field = label(name, 12.0, [NSColor secondaryLabelColor], NO);
    NSTextField* value_field = label(value, 12.0, [NSColor labelColor], YES);
    value_field.alignment = NSTextAlignmentRight;
    [name_field setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                         forOrientation:NSLayoutConstraintOrientationHorizontal];
    [value_field setContentHuggingPriority:NSLayoutPriorityRequired
                            forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSStackView* row = [NSStackView stackViewWithViews:@[ name_field, value_field ]];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeCenterY;
    row.distribution = NSStackViewDistributionFill;
    row.spacing = 8.0;
    return row;
}

NSButton* command_button(NSString* title, NSString* symbol, id target, SEL action)
{
    NSButton* button = [NSButton buttonWithTitle:title target:target action:action];
    button.bezelStyle = NSBezelStyleRounded;
    button.controlSize = NSControlSizeSmall;
    if (@available(macOS 11.0, *))
    {
        NSImage* image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:title];
        if (image != nil)
        {
            button.image = image;
            button.imagePosition = NSImageLeading;
        }
    }
    return button;
}

} // namespace

@interface OITMenuBarHistoryView : NSView {
  @private
    std::vector<lt::MenuBarHistorySample> samples_;
    NSColor* primary_color_;
    NSColor* secondary_color_;
    BOOL percentage_scale_;
}

- (instancetype)initWithSamples:(std::vector<lt::MenuBarHistorySample> const&)samples
                    primaryColor:(NSColor*)primary
                  secondaryColor:(NSColor*)secondary
                 percentageScale:(BOOL)percentageScale;

@end

@implementation OITMenuBarHistoryView

- (instancetype)initWithSamples:(std::vector<lt::MenuBarHistorySample> const&)samples
                    primaryColor:(NSColor*)primary
                  secondaryColor:(NSColor*)secondary
                 percentageScale:(BOOL)percentageScale
{
    self = [super initWithFrame:NSZeroRect];
    if (self != nil)
    {
        samples_ = samples;
        primary_color_ = [primary retain];
        secondary_color_ = [secondary retain];
        percentage_scale_ = percentageScale;
        self.wantsLayer = YES;
    }
    return self;
}

- (void)dealloc
{
    [primary_color_ release];
    [secondary_color_ release];
    [super dealloc];
}

- (BOOL)isFlipped
{
    return YES;
}

- (void)drawRect:(NSRect)dirtyRect
{
    [super drawRect:dirtyRect];

    NSRect const bounds = NSInsetRect(self.bounds, 1.0, 1.0);
    [[NSColor separatorColor] setStroke];
    for (int row = 1; row < 4; ++row)
    {
        CGFloat const y = bounds.origin.y + (bounds.size.height * static_cast<CGFloat>(row) / 4.0);
        NSBezierPath* grid = [NSBezierPath bezierPath];
        [grid moveToPoint:NSMakePoint(bounds.origin.x, y)];
        [grid lineToPoint:NSMakePoint(NSMaxX(bounds), y)];
        grid.lineWidth = 0.5;
        [grid stroke];
    }

    if (samples_.empty())
    {
        NSDictionary* attributes = @{
            NSFontAttributeName : [NSFont systemFontOfSize:11.0],
            NSForegroundColorAttributeName : [NSColor tertiaryLabelColor],
        };
        [@"Waiting for samples" drawAtPoint:NSMakePoint(8.0, bounds.size.height / 2.0 - 7.0)
                              withAttributes:attributes];
        return;
    }

    double maximum = percentage_scale_ ? 100.0 : 0.0;
    if (!percentage_scale_)
    {
        for (auto const& sample : samples_)
        {
            maximum = std::max({maximum, sample.primary, sample.secondary});
        }
        maximum = std::max(1.0, maximum * 1.1);
    }

    auto draw_series = [&](bool secondary) {
        NSBezierPath* path = [NSBezierPath bezierPath];
        std::size_t const count = samples_.size();
        for (std::size_t index = 0; index < count; ++index)
        {
            double const value = secondary ? samples_[index].secondary : samples_[index].primary;
            CGFloat const x = count == 1
                                      ? NSMidX(bounds)
                                      : bounds.origin.x +
                                                bounds.size.width * static_cast<CGFloat>(index) /
                                                        static_cast<CGFloat>(count - 1);
            CGFloat const ratio = static_cast<CGFloat>(std::clamp(value / maximum, 0.0, 1.0));
            CGFloat const y = NSMaxY(bounds) - (bounds.size.height * ratio);
            if (index == 0)
            {
                [path moveToPoint:NSMakePoint(x, y)];
            }
            else
            {
                [path lineToPoint:NSMakePoint(x, y)];
            }
        }

        [(secondary ? secondary_color_ : primary_color_) setStroke];
        path.lineWidth = secondary ? 1.5 : 2.0;
        path.lineJoinStyle = NSLineJoinStyleRound;
        [path stroke];
    };

    draw_series(false);
    bool const has_secondary = std::any_of(samples_.begin(), samples_.end(), [](auto const& sample) {
        return sample.secondary > 0.0;
    });
    if (has_secondary)
    {
        draw_series(true);
    }
}

@end

@interface OITMenuBarProgressView : NSView {
  @private
    CGFloat fraction_;
    NSColor* fill_color_;
}

- (instancetype)initWithFraction:(double)fraction color:(NSColor*)color;

@end

@implementation OITMenuBarProgressView

- (instancetype)initWithFraction:(double)fraction color:(NSColor*)color
{
    self = [super initWithFrame:NSZeroRect];
    if (self != nil)
    {
        fraction_ = static_cast<CGFloat>(std::clamp(fraction, 0.0, 1.0));
        fill_color_ = [color retain];
    }
    return self;
}

- (void)dealloc
{
    [fill_color_ release];
    [super dealloc];
}

- (void)drawRect:(NSRect)dirtyRect
{
    [super drawRect:dirtyRect];

    NSRect const bounds = NSInsetRect(self.bounds, 0.5, 0.5);
    NSBezierPath* background = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:3.0 yRadius:3.0];
    [[NSColor quaternaryLabelColor] setFill];
    [background fill];

    NSRect fill = bounds;
    fill.size.width *= fraction_;
    if (fill.size.width <= 0.0)
    {
        return;
    }

    NSBezierPath* foreground = [NSBezierPath bezierPathWithRoundedRect:fill xRadius:3.0 yRadius:3.0];
    [fill_color_ setFill];
    [foreground fill];
}

@end

@interface OITMenuBarContentController ()
- (void)rebuildContent;
- (void)openPressed:(id)sender;
- (void)settingsPressed:(id)sender;
- (void)refreshPressed:(id)sender;
- (void)quitPressed:(id)sender;
@end

@implementation OITMenuBarContentController

@synthesize delegate = delegate_;

- (instancetype)init
{
    self = [super initWithNibName:nil bundle:nil];
    if (self != nil)
    {
        kind_ = OITMenuBarMetricCpu;
        error_ = [@"" copy];
        self.preferredContentSize = NSMakeSize(380.0, 430.0);
    }
    return self;
}

- (void)dealloc
{
    [error_ release];
    [super dealloc];
}

- (void)loadView
{
    [self rebuildContent];
}

- (void)setMetricKind:(OITMenuBarMetricKind)kind
{
    kind_ = kind;
    if (self.isViewLoaded)
    {
        [self rebuildContent];
    }
}

- (void)updateMetrics:(lt::MenuBarMetrics const&)metrics
                paused:(BOOL)paused
                 stale:(BOOL)stale
                 error:(NSString*)error
{
    metrics_ = metrics;
    paused_ = paused;
    stale_ = stale;
    [error_ release];
    error_ = [error == nil ? @"" : error copy];
    if (self.isViewLoaded)
    {
        [self rebuildContent];
    }
}

- (void)rebuildContent
{
    CGFloat content_height = 430.0;
    if (kind_ == OITMenuBarMetricGpu)
    {
        std::size_t const count = metrics_.gpus.size();
        content_height = count == 0 ? 190.0 : 310.0 + 105.0 * static_cast<CGFloat>(count - 1);
        content_height = std::min<CGFloat>(500.0, content_height);
    }
    if (error_.length > 0)
    {
        content_height += 22.0;
    }
    self.preferredContentSize = NSMakeSize(380.0, content_height);

    NSView* root = [[[NSView alloc] initWithFrame:NSMakeRect(0.0, 0.0, 380.0, content_height)] autorelease];
    NSStackView* stack = [[[NSStackView alloc] initWithFrame:NSZeroRect] autorelease];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.distribution = NSStackViewDistributionFill;
    stack.spacing = 7.0;
    [root addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:16.0],
        [stack.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-16.0],
        [stack.topAnchor constraintEqualToAnchor:root.topAnchor constant:14.0],
        [stack.bottomAnchor constraintLessThanOrEqualToAnchor:root.bottomAnchor constant:-12.0],
    ]];

    NSString* title = @"Processor";
    if (kind_ == OITMenuBarMetricMemory)
    {
        title = @"Memory";
    }
    else if (kind_ == OITMenuBarMetricGpu)
    {
        title = @"Graphics";
    }
    else if (kind_ == OITMenuBarMetricNetwork)
    {
        title = @"Network";
    }
    [stack addArrangedSubview:label(title, 16.0, [NSColor labelColor], YES)];

    NSString* target = metrics_.target_label.empty() ? @"waiting for target" : ns_string(metrics_.target_label);
    NSString* state = paused_ ? @"paused" : (stale_ ? @"stale" : @"live");
    NSString* status_text = [NSString stringWithFormat:@"Target: %@ | %@ | %@",
                                                       target,
                                                       state,
                                                       update_age_text(metrics_)];
    NSTextField* status_label = label(status_text,
                                      11.0,
                                      stale_ || error_.length > 0 ? [NSColor systemOrangeColor]
                                                                   : [NSColor secondaryLabelColor],
                                      NO);
    status_label.toolTip = status_text;
    [stack addArrangedSubview:status_label];
    if (error_.length > 0)
    {
        NSTextField* error_label = label(error_, 10.0, [NSColor systemRedColor], NO);
        error_label.toolTip = error_;
        [stack addArrangedSubview:error_label];
    }
    [stack addArrangedSubview:separator()];

    if (kind_ == OITMenuBarMetricCpu)
    {
        NSString* usage = metrics_.has_snapshot ? percent_text(metrics_.cpu_percent) : @"--";
        [stack addArrangedSubview:metric_row(@"Total utilization", usage)];
        [stack addArrangedSubview:metric_row(@"User / System",
                                             [NSString stringWithFormat:@"%.0f%% / %.0f%%",
                                                                        metrics_.cpu_user_percent,
                                                                        metrics_.cpu_system_percent])];

        OITMenuBarHistoryView* chart = [[[OITMenuBarHistoryView alloc]
                initWithSamples:metrics_.cpu_history
                    primaryColor:[NSColor systemBlueColor]
                  secondaryColor:[NSColor systemRedColor]
                 percentageScale:YES] autorelease];
        [chart.heightAnchor constraintEqualToConstant:92.0].active = YES;
        [stack addArrangedSubview:chart];

        [stack addArrangedSubview:label([NSString stringWithFormat:@"Top processes (%zu)", metrics_.process_count],
                                        11.0,
                                        [NSColor secondaryLabelColor],
                                        YES)];
        for (auto const& process : metrics_.top_cpu_processes)
        {
            NSString* name = [NSString stringWithFormat:@"%@ (%d)", ns_string(process.name), process.pid];
            [stack addArrangedSubview:metric_row(name, percent_text(process.cpu_percent))];
        }
    }
    else if (kind_ == OITMenuBarMetricMemory)
    {
        NSString* usage = metrics_.has_snapshot
                                  ? [NSString stringWithFormat:@"%@ / %@ (%@)",
                                                               ns_string(format_bytes(metrics_.memory_used_bytes)),
                                                               ns_string(format_bytes(metrics_.memory_total_bytes)),
                                                               percent_text(metrics_.memory_percent)]
                                  : @"--";
        [stack addArrangedSubview:metric_row(@"Used", usage)];
        OITMenuBarProgressView* progress = [[[OITMenuBarProgressView alloc]
                initWithFraction:metrics_.memory_percent / 100.0
                           color:[NSColor systemGreenColor]] autorelease];
        [progress.heightAnchor constraintEqualToConstant:8.0].active = YES;
        [stack addArrangedSubview:progress];
        [stack addArrangedSubview:metric_row(@"Available",
                                             ns_string(format_bytes(metrics_.memory_available_bytes)))];
        [stack addArrangedSubview:metric_row(@"Cached", ns_string(format_bytes(metrics_.memory_cached_bytes)))];

        OITMenuBarHistoryView* chart = [[[OITMenuBarHistoryView alloc]
                initWithSamples:metrics_.memory_history
                    primaryColor:[NSColor systemGreenColor]
                  secondaryColor:[NSColor clearColor]
                 percentageScale:YES] autorelease];
        [chart.heightAnchor constraintEqualToConstant:72.0].active = YES;
        [stack addArrangedSubview:chart];

        [stack addArrangedSubview:label(@"Top processes by resident memory",
                                        11.0,
                                        [NSColor secondaryLabelColor],
                                        YES)];
        for (auto const& process : metrics_.top_memory_processes)
        {
            NSString* name = [NSString stringWithFormat:@"%@ (%d)", ns_string(process.name), process.pid];
            [stack addArrangedSubview:metric_row(name, ns_string(format_bytes(process.memory_bytes)))];
        }
    }
    else if (kind_ == OITMenuBarMetricGpu)
    {
        NSStackView* gpu_stack = [[[NSStackView alloc] initWithFrame:NSZeroRect] autorelease];
        gpu_stack.orientation = NSUserInterfaceLayoutOrientationVertical;
        gpu_stack.alignment = NSLayoutAttributeLeading;
        gpu_stack.distribution = NSStackViewDistributionFill;
        gpu_stack.spacing = 7.0;

        if (metrics_.gpus.empty())
        {
            [gpu_stack addArrangedSubview:label(@"No GPU telemetry is available for this target.",
                                                12.0,
                                                [NSColor secondaryLabelColor],
                                                NO)];
        }
        else
        {
            for (std::size_t index = 0; index < metrics_.gpus.size(); ++index)
            {
                if (index > 0)
                {
                    [gpu_stack addArrangedSubview:separator()];
                }
                auto const& gpu = metrics_.gpus[index];
                NSString* device = gpu.device.empty() ? ns_string(gpu.card) : ns_string(gpu.device);
                [gpu_stack addArrangedSubview:label(device, 13.0, [NSColor labelColor], YES)];
                [gpu_stack addArrangedSubview:metric_row(@"Vendor / Driver",
                                                         [NSString stringWithFormat:@"%@ / %@",
                                                                                    ns_string(gpu.vendor),
                                                                                    ns_string(gpu.driver)])];
                [gpu_stack addArrangedSubview:metric_row(
                                                      @"Utilization",
                                                      gpu.usage_available ? percent_text(gpu.usage_percent) : @"--")];
                OITMenuBarProgressView* usage_bar = [[[OITMenuBarProgressView alloc]
                        initWithFraction:gpu.usage_available ? gpu.usage_percent / 100.0 : 0.0
                                   color:[NSColor systemOrangeColor]] autorelease];
                [usage_bar.heightAnchor constraintEqualToConstant:8.0].active = YES;
                [gpu_stack addArrangedSubview:usage_bar];
                if (gpu.memory_total_bytes > 0)
                {
                    [gpu_stack addArrangedSubview:metric_row(
                                                          @"GPU memory",
                                                          [NSString stringWithFormat:
                                                                            @"%@ / %@",
                                                                            ns_string(format_bytes(
                                                                                    gpu.memory_used_bytes)),
                                                                            ns_string(format_bytes(
                                                                                    gpu.memory_total_bytes))])];
                }
            }
        }

        if (!metrics_.gpu_history.empty())
        {
            OITMenuBarHistoryView* chart = [[[OITMenuBarHistoryView alloc]
                    initWithSamples:metrics_.gpu_history
                        primaryColor:[NSColor systemOrangeColor]
                      secondaryColor:[NSColor clearColor]
                     percentageScale:YES] autorelease];
            [chart.heightAnchor constraintEqualToConstant:72.0].active = YES;
            [gpu_stack addArrangedSubview:chart];
        }

        if (metrics_.gpus.size() > 3)
        {
            CGFloat const document_height = 105.0 * static_cast<CGFloat>(metrics_.gpus.size()) +
                                            (metrics_.gpu_history.empty() ? 0.0 : 79.0);
            gpu_stack.frame = NSMakeRect(0.0, 0.0, 348.0, document_height);
            gpu_stack.autoresizingMask = NSViewWidthSizable;

            NSScrollView* scroll = [[[NSScrollView alloc] initWithFrame:NSZeroRect] autorelease];
            scroll.borderType = NSNoBorder;
            scroll.drawsBackground = NO;
            scroll.hasVerticalScroller = YES;
            scroll.autohidesScrollers = YES;
            scroll.documentView = gpu_stack;
            [scroll.heightAnchor constraintEqualToConstant:350.0].active = YES;
            [stack addArrangedSubview:scroll];
            [scroll.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
        }
        else
        {
            [stack addArrangedSubview:gpu_stack];
            [gpu_stack.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
        }
    }
    else
    {
        [stack addArrangedSubview:metric_row(@"Receive",
                                             ns_string(format_rate(metrics_.network_rx_bytes_per_sec)))];
        [stack addArrangedSubview:metric_row(@"Send",
                                             ns_string(format_rate(metrics_.network_tx_bytes_per_sec)))];
        OITMenuBarHistoryView* chart = [[[OITMenuBarHistoryView alloc]
                initWithSamples:metrics_.network_history
                    primaryColor:[NSColor systemGreenColor]
                  secondaryColor:[NSColor systemBlueColor]
                 percentageScale:NO] autorelease];
        [chart.heightAnchor constraintEqualToConstant:96.0].active = YES;
        [stack addArrangedSubview:chart];
        [stack addArrangedSubview:label(@"Interfaces",
                                        11.0,
                                        [NSColor secondaryLabelColor],
                                        YES)];
        for (auto const& interface : metrics_.network_interfaces)
        {
            NSString* rates = [NSString stringWithFormat:@"R %@  S %@",
                                                          ns_string(format_rate(interface.rx_bytes_per_sec)),
                                                          ns_string(format_rate(interface.tx_bytes_per_sec))];
            [stack addArrangedSubview:metric_row(ns_string(interface.name), rates)];
        }
    }

    [stack addArrangedSubview:separator()];
    NSStackView* commands = [NSStackView stackViewWithViews:@[
        command_button(@"Open OIT", @"macwindow", self, @selector(openPressed:)),
        command_button(@"Refresh", @"arrow.clockwise", self, @selector(refreshPressed:)),
        command_button(@"Settings", @"gearshape", self, @selector(settingsPressed:)),
        command_button(@"Quit", @"power", self, @selector(quitPressed:)),
    ]];
    commands.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    commands.spacing = 6.0;
    commands.distribution = NSStackViewDistributionFillEqually;
    [stack addArrangedSubview:commands];

    self.view = root;
}

- (void)openPressed:(id)sender
{
    (void)sender;
    [delegate_ menuBarContentRequestedOpen];
}

- (void)settingsPressed:(id)sender
{
    (void)sender;
    [delegate_ menuBarContentRequestedSettings];
}

- (void)refreshPressed:(id)sender
{
    (void)sender;
    [delegate_ menuBarContentRequestedRefresh];
}

- (void)quitPressed:(id)sender
{
    (void)sender;
    [delegate_ menuBarContentRequestedQuit];
}

@end
