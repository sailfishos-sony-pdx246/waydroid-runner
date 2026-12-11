// SPDX-License-Identifier: BSD-3-Clause
// This file is part of waydroid-runner.

#ifndef APPWINDOWS_H
#define APPWINDOWS_H

#include <QString>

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
// (a nested compositor) with all of Android in it, when the user's setting
// asks for it (appWindowsKey) and this system supports it.

// dconf key of the user's setting, Settings > Apps > Waydroid's "A window
// for each app": true (also when unset) or false
extern const QString appWindowsKey;

// (version 2 or later, as Waydroid's hwcomposer needs it)
bool compositorOffersAlienManager();

// Whether this system can give Android's apps windows of their own, and if
// not, why. The runner prints it, the settings page shows it.
enum class AppWindowsSupport
{
  Available,
  // The switch for all users is off: persist.waydroid.alien_windows in
  // waydroid.cfg's [properties] is "false". Waydroid passes it on to
  // Android at its next upgrade ("waydroid upgrade --offline"), but the
  // runner's window offers no alien_manager anyway.
  SwitchedOff,
  // Android's display driver for them is not installed: it comes with the
  // distribution's overlay of Android parts
  NoDriver,
  // The driver was built for other Android images: Waydroid mounts the
  // overlay only for the images it was built for (the build times in
  // overlay.cfg are those of the installed images in waydroid.cfg)
  OtherImages,
  // The compositor offers no alien_manager
  NoAlienManager,
};
AppWindowsSupport appWindowsSupport();

// Whether Android started now can get a window per app (the user's setting
// aside): appWindowsSupport(), printing why not
bool appWindowsAvailable();

#endif // APPWINDOWS_H
