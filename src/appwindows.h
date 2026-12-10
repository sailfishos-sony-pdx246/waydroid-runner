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
// (version 2 or later, as Waydroid's hwcomposer needs it)
bool compositorOffersAlienManager();

// Whether Android started now gets a window per app, when all of these hold:
// - The switch is on: persist.waydroid.alien_windows in waydroid.cfg's
//   [properties] is not "false". Waydroid passes it on to Android at its
//   next upgrade ("waydroid upgrade --offline"), but the runner's window
//   offers no alien_manager anyway.
// - Android's display driver can make them: it comes with the
//   distribution's overlay of Android parts, which Waydroid mounts only for
//   the images it was built for (the build times in overlay.cfg are those
//   of the installed images in waydroid.cfg).
// - The compositor offers alien_manager.
// It prints why not.
bool appWindowsAvailable();

#endif // APPWINDOWS_H
