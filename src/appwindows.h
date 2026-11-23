// SPDX-License-Identifier: BSD-3-Clause
// This file is part of waydroid-runner.

#ifndef APPWINDOWS_H
#define APPWINDOWS_H

// Per-app windows: whether Android's apps can be windows of their own on
// the session's compositor.
//
// Lipstick (Sailfish OS's compositor) ties a window to an app by the
// window's process, and all of Android's windows come from one process.
// For Android apps it offers alien_manager: a window made through it
// belongs to the app whose launcher has X-apkd-packageName=<package>, with
// its own entry and cover in the app switcher. Waydroid's hwcomposer uses
// it when the compositor offers it. The runner then starts Android on
// lipstick's display with a window per app, instead of in its own window
// (a nested compositor) with all of Android in it.
bool compositorOffersAlienManager();

#endif // APPWINDOWS_H
