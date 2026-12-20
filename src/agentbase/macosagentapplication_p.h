// SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>
// SPDX-License-Identifier: LGPL-2.0-or-later

#pragma once

#include <QtGlobal>

namespace Akonadi::Internal
{
// GUI agents are unbundled executables with LSUIElement in their embedded Info.plist.
// Qt then leaves them background-only (NSApplicationActivationPolicyProhibited), so
// their dialogs are never shown or focused. Switch them to the accessory policy, which
// still keeps them out of the Dock. Call after the QApplication has been created.
#ifdef Q_OS_MACOS
void makeAccessoryApplication();
#else
inline void makeAccessoryApplication()
{
}
#endif
}
