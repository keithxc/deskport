// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Foundation/Foundation.h>
#include <QCoreApplication>
#include "hostwindowmaximizer.h"

#include <cstdio>

extern "C" Boolean AXIsProcessTrusted(void) { return TRUE; }

struct HostWindowMaximizerTestAccess {
    static std::unique_ptr<HostWindowMaximizer::Backend> createBackend() {
        return HostWindowMaximizer::createBackend();
    }
};

static void clobberStack() {
    volatile char buf[8192];
    for (int i = 0; i < 8192; ++i) buf[i] = 0;
}

static void pumpRunLoop(int steps, double stepSeconds = 0.015) {
    for (int i = 0; i < steps; ++i) {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:stepSeconds]];
    }
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    auto backend = HostWindowMaximizerTestAccess::createBackend();
    if (!backend) {
        fprintf(stderr, "FAIL: createBackend returned nullptr\n");
        return 1;
    }

    // Use a synthetic offscreen display target so no real user windows are touched.
    HostWindowMaximizer::Target target;
    target.macDisplayId = 999999;
    target.displayBounds = {-999999.0, -999999.0, 100.0, 100.0};
    target.visibleFrame = {-999999.0, -999999.0, 100.0, 100.0};

    backend->configure(target, true);
    pumpRunLoop(20);
    clobberStack();

    NSNotificationCenter* center = [[NSWorkspace sharedWorkspace] notificationCenter];
    NSDictionary* info = @{ NSWorkspaceApplicationKey: [NSRunningApplication currentApplication] };
    for (int i = 0; i < 10; ++i) {
        [center postNotificationName:NSWorkspaceDidActivateApplicationNotification object:nil userInfo:info];
        [center postNotificationName:NSWorkspaceDidLaunchApplicationNotification object:nil userInfo:info];
        [center postNotificationName:NSWorkspaceDidUnhideApplicationNotification object:nil userInfo:info];
        [center postNotificationName:NSWorkspaceDidTerminateApplicationNotification object:nil userInfo:info];
        pumpRunLoop(1, 0.01);
    }

    backend->pause();
    pumpRunLoop(10, 0.01);
    clobberStack();
    [center postNotificationName:NSWorkspaceDidActivateApplicationNotification object:nil userInfo:info];

    backend->configure(target, true);
    pumpRunLoop(15, 0.01);
    clobberStack();
    [center postNotificationName:NSWorkspaceDidUnhideApplicationNotification object:nil userInfo:info];

    backend->stop(false);
    backend.reset();
    pumpRunLoop(15, 0.01);
    clobberStack();
    [center postNotificationName:NSWorkspaceDidActivateApplicationNotification object:nil userInfo:info];

    fprintf(stderr, "PASS: macOS workspace observer lifetime & block capture verified\n");
    return 0;
}
