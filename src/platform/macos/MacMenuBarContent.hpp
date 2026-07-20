#pragma once

#include "gui/MenuBarMetrics.hpp"

#import <AppKit/AppKit.h>

typedef NS_ENUM(NSInteger, OITMenuBarMetricKind) {
    OITMenuBarMetricCpu = 1,
    OITMenuBarMetricMemory = 2,
    OITMenuBarMetricGpu = 3,
    OITMenuBarMetricNetwork = 4,
};

@protocol OITMenuBarContentDelegate <NSObject>
- (void)menuBarContentRequestedOpen;
- (void)menuBarContentRequestedSettings;
- (void)menuBarContentRequestedRefresh;
- (void)menuBarContentRequestedQuit;
@end

@interface OITMenuBarContentController : NSViewController {
  @private
    lt::MenuBarMetrics metrics_;
    OITMenuBarMetricKind kind_;
    BOOL paused_;
    BOOL stale_;
    NSString* error_;
    id<OITMenuBarContentDelegate> delegate_;
}

@property(assign) id<OITMenuBarContentDelegate> delegate;

- (void)setMetricKind:(OITMenuBarMetricKind)kind;
- (void)updateMetrics:(lt::MenuBarMetrics const&)metrics
                paused:(BOOL)paused
                 stale:(BOOL)stale
                 error:(NSString*)error;

@end
