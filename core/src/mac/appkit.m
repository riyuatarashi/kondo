// SPDX-License-Identifier: GPL-3.0-only
// Micro-couche Objective-C (ADR-026) : fermeture propre d'une app ouverte,
// comme un Cmd Q (F4.6). Le reste du cœur est en C.
#import <AppKit/AppKit.h>

#include <stdbool.h>
#include <string.h>

static NSArray<NSRunningApplication *> *apps_at(const char *bundle_path)
{
    NSString *path = [NSString stringWithUTF8String:bundle_path];
    NSMutableArray *found = [NSMutableArray array];
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (app.bundleURL != nil && [app.bundleURL.path isEqualToString:path]) {
            [found addObject:app];
        }
    }
    return found;
}

bool kd_mac_app_running(const char *bundle_path)
{
    @autoreleasepool {
        for (NSRunningApplication *app in apps_at(bundle_path)) {
            if (!app.terminated) {
                return true;
            }
        }
        return false;
    }
}

bool kd_mac_terminate_app(const char *bundle_path)
{
    @autoreleasepool {
        bool asked = false;
        for (NSRunningApplication *app in apps_at(bundle_path)) {
            asked |= [app terminate];
        }
        return asked;
    }
}
