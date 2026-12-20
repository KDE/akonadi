// SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>
// SPDX-License-Identifier: LGPL-2.0-or-later

#include "macosagentapplication_p.h"

#import <AppKit/AppKit.h>

void Akonadi::Internal::makeAccessoryApplication()
{
    // Leave agents that were deliberately built as regular applications alone.
    if ([NSApp activationPolicy] == NSApplicationActivationPolicyProhibited) {
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    }
}
