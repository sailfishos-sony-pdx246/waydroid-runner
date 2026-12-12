# Waydroid Runner

This is a helper program for running Waydroid session on Sailfish. It
starts a new session when launched. Either every Android app gets a
window of its own on Sailfish OS's display (below), or the runner is the
Wayland compositor that Android draws into and shows all of Android in
its window. Either way Android lives as long as the runner does.

## Setting Android up

If Waydroid is not set up yet (no `/var/lib/waydroid/waydroid.cfg` or
`rootfs`, Waydroid's own test), this fork's window offers the setup
instead of starting a session: it says what is downloaded, checks the
free space, and runs Waydroid's own setup when the user taps *Set up
Android*. Then it starts Android.

Waydroid's root service (`waydroid container start`) runs the setup for
any user through D-Bus: `Init(a{ss})` on `id.waydro.Initializer`, object
`/Initializer` of `id.waydro.Container` on the system bus, with the
signals `ProgressChanged(s)`, `Finished()` and `Interrupted()`, and
`Cancel()`. It asks for no authorization when the channels in the call
are those of `/usr/share/waydroid-extra/channels.cfg` (Waydroid's
defaults if there is none), so the runner passes exactly these. A device
package can name a channel with the images tested on that device there.
The window shows the download's progress from `ProgressChanged`, and
the last line of Waydroid's error after `Interrupted`. Closing the
window during the setup lets it finish; Android starts the next time
the window is opened.

Before the setup the user chooses Android without or with Google apps:
Waydroid's system types `VANILLA` and `GAPPS`, two system images of the
same build on the channel, with the same vendor image. The runner passes
the choice as `system_type` in `Init`; the preselected one is the
`system_type` of `channels.cfg`. Waydroid writes the system image's
channel file to `waydroid.cfg` (`system_ota`), so its upgrades keep the
choice. Changing it means removing Android and setting it up again.

## Updating Android

The settings page (below) asks the download channels whether they offer
images newer than the installed ones, and offers *Update Android*. The
runner then updates Android with Waydroid's setup once more: `Init` with
the same channels and the system type that Android has. With the same
channel files Waydroid downloads only images newer than the installed
ones, as `waydroid upgrade` does, checks their SHA-256 and unpacks them
over the old images. Android's data, in the user's home, stays: Android
starts the new build on the old data, as after an update on a phone.

The settings page calls `Update()` on the runner's D-Bus interface
(`org.sailfishosopen.WaydroidRunner`, session bus). The runner stops
Android first, also Android left without its session, and starts no
session while the images are replaced: the launchers and notifications
only bring its window up. The window shows the progress as during the
setup. Cancelling is possible until Waydroid unpacks; after a failure
before that, the window offers to start Android as it was. When the
update is done, Android starts again. Started through D-Bus activation
for the update, the runner does not start Android first: with
`-prestart` it waits for the call that started it, and starts Android
after a second only if no call came (the user unit enabled at login).

## Background mode

This fork (github.com/sailfishos-sony-pdx246/waydroid-runner) keeps
Android running when its window is closed, so that Android's
notifications keep arriving. The launcher shows the window again
without booting Android. Stop Android with the action on the app's
cover in the app switcher; the runner quits once the session has ended
and the window is closed.

- The desktop file has `X-Maemo-Service` keys: the launcher calls
  `activateWindow` on the running instance. If none runs, D-Bus
  activation starts the user unit `waydroid-runner.service`, which runs
  `waydroid-runner -prestart` (window hidden) and gets the same call.
- `waydroid-runner` from a shell shows the running instance, or runs as
  the instance itself if there is none.
- To start Android at login as well:
  `systemctl --user enable waydroid-runner`.

Settings > Apps > Waydroid has the setting *Closing the window*: it keeps
Android running (the default) or stops Android, as the original runner
did. It is the dconf key `/apps/waydroid-runner/close_action`
(`keep-running` or `stop`); a running instance follows a change at once,
so setting `stop` while the window is closed stops Android. Moving the
window to the app switcher, or the display turning off, does not close
it.

Pausing Android while its window is hidden (`waydroid container freeze`)
is not offered: Android's alarm timers are watched with `EPOLLWAKEUP`, so
a frozen Android holds a `[timerfd]` wakeup source from its next alarm
on, and the phone cannot suspend until it is thawed.

## When the session crashes

Waydroid's session (`waydroid session start`, the runner's child
process) links Android to Sailfish OS: notifications, clipboard,
launchers of new apps, opening apps. If it crashes or is killed, Android
keeps running without it, and Waydroid's root service keeps the
session's record, which blocks a new session. The runner reads the
record (`GetSession()` on `id.waydro.ContainerManager`); if it is the
user's and its process no longer runs, the runner stops that Android
through the root service (`Stop(false)`):

- With the window open: a notice on top of Android's display offers
  *Restart Android*, and the cover offers restart and stop actions.
  Launchers only show the window; an app opened meanwhile opens after
  the restart.
- Closing the window stops it, and the runner quits.
- With the window closed: Android is restarted once by itself; after a
  second crash within 5 minutes it is stopped.
- At the start: the runner stops it first, then starts Android. A
  session that still runs (one started in a terminal) is left alone.

## Settings page

Settings > Apps > Waydroid is a page of its own (`settings/`) with a QML
plugin (`plugin/`, `org.sailfishosopen.waydroidrunner`) that reads
Android's state without starting the app, whose D-Bus activation would
start Android. Besides *Closing the window* it has:

- *A window for each app* (see *A window per app*), where Android's
  display driver for them is installed and Lipstick offers
  `alien_manager`. A change applies at Android's next start; while
  Android runs the other way, the page says so. The switch is disabled,
  with the reason, while the switch for all users is off or the driver
  was made for other Android images (an update of Android or of the
  driver brings them together again). The plugin runs the runner's own
  check (`src/appwindows.cpp`) and reads the running Android's mode from
  the runner's D-Bus property `AppWindows`.
- *Android settings*: Android's Settings app, for Android apps'
  permissions, notifications and storage and for uninstalling them
  (`Launch()` with `com.android.settings`).
- *Stop Android*, while Android runs: the runner's `Stop()`. Android's
  apps close; opening one starts Android again.
- *Installed apps*: the Android apps that the user installed, each with
  *Uninstall* (after Sailfish OS's countdown, the runner's
  `Uninstall()`). Sailfish OS's home screen cannot uninstall them: its
  uninstall button hands an Android app to Jolla's installation
  handler, which knows only App Support. Waydroid's root service lists
  them: `GetUserApps()` (returns `as`) on `id.waydro.ContainerManager`,
  a third patch of the port's Waydroid, gives the packages in Android's
  `/data/app` without the updates of Android's own apps, which cannot
  be uninstalled. Name and icon come from the apps' launchers. The
  runner uninstalls one through `UninstallApp(s)` of the same patch:
  Android's own `pm uninstall` in the container. `waydroid app remove`
  fails for an app from a store: Waydroid's Android service first makes
  itself the app's installer, which Android refuses.

- *Updates*: each time the page opens, the plugin fetches the channel
  files that the update would use (`channels.cfg`'s channels with the
  system type and vendor file of `waydroid.cfg`) and finds the first
  entry newer than the installed image, as Waydroid does. It shows the
  build date, the download size and whether the free space suffices
  (the download and 1 GB), and *Update Android* has the runner update
  it (above).
- *Remove Android*: Waydroid's root service stops Android and deletes
  Android's images, the container's files, this user's Android data and
  the launchers of Android's apps (`Remove()` on Waydroid's
  `/Initializer`, a patch of the port's Waydroid). The window then
  offers the setup again.
- With Google apps, a *Google Play* section with the ID that Google's
  [registration of uncertified
  devices](https://www.google.com/android/uncertified) asks for, a
  button that copies it and one that opens the registration page.
  Waydroid's root service reads the ID from this user's Android data:
  `GetGoogleServicesId()` (returns `s`) on `id.waydro.ContainerManager`,
  object `/ContainerManager`, another patch of the port's Waydroid. It
  is empty until Android has started with a network connection. After
  the registration, Android is stopped and started again before the
  sign-in to Google Play.

## Android's files

Android's internal storage (`/storage/emulated/0` in Android) is part of
Waydroid's data, `~/.local/share/waydroid/data/media/0`, and the device
user can read and write it: Sailfish OS has the user in the group
`media_rw`, which owns Android's storage, and Android's default ACLs
keep new files writable for that group.

The port's Waydroid mounts it on `~/android_storage`, the folder where
Sailfish OS looks for Android's files (Jolla's Android App Support keeps
them there): Gallery's album *Android™ storage*, the file index (DCIM,
Download, Pictures, Podcasts, Music), the storage page in Settings and
the folders that sandboxed apps may use there (pictures, music, videos,
documents, downloads). Waydroid's root side mounts it before the user's
session starts (`waydroid-android-storage@.service`), and when Android
starts for the first time and makes its storage; an app that was open
then sees it once it is opened again. Anything else at that path stays
as it is. *Remove Android* unmounts it, removes the empty folder and
deletes Android's storage with Android's data.

Files copied there from Sailfish OS appear in Android's Files app at
once. Android's media database, which its galleries and pickers use,
learns of them by a scan of the storage: whenever the window comes to
the front while Android runs, the runner asks Waydroid's root service
for one (`ScanMedia()` on `id.waydro.ContainerManager`, object
`/ContainerManager`, a patch of the port's Waydroid), which has Android
scan its storage if anything there changed since the last scan. Android
also scans it at its start.

## A window per app

With the port's display driver for Android, every Android app opens in a
window of its own, as with Jolla's Android App Support: its own entry
and cover in the app switcher, and its launcher brings it back. Lipstick
offers the `alien_manager` protocol for this. A window made through it
belongs to the launcher whose `X-apkd-packageName` is the app's package,
which the port's Waydroid writes into Android apps' launchers.

The runner decides at each start of Android. All of these must hold:

- The setting *A window for each app* in Settings > Apps > Waydroid is on
  (the default): the dconf key `/apps/waydroid-runner/app_windows` is not
  `false`. Off, all of Android runs in the runner's window, with Android's
  home screen.
- The switch for all users is on: `persist.waydroid.alien_windows` under
  `[properties]` in `/var/lib/waydroid/waydroid.cfg` is not `false`.
- The display driver is there for the installed Android images: the
  distribution's overlay of Android parts in
  `/usr/share/waydroid-extra/overlay`, which the port's Waydroid mounts
  over the images only when the build times in `overlay.cfg` are those of
  the installed images.
- Lipstick offers `alien_manager`, version 2 or later.

Android then runs on Sailfish OS's display instead of in the runner's
window, which shows only the setup, an update, errors, and a starting
screen with the app's icon and name for an app opened while Android
starts. Opened while Android runs, the window says where Android's apps
are and how to get a first one: buttons open Android's browser and, in
images with Google apps, Google Play. The starting screen and the window
from which one of these opened close two seconds after the app's window
came over them, not at once: Lipstick 0.37 crashes when a window closes
just after another one covered it. Once Android has booted, the runner
checks that the display driver made the windows
(`waydroid.alien_windows` is `1`); if not, Android starts again in the
runner's window. Android keeps running when the last app's window
closes; *Stop Android* in the settings stops it.

## Android apps

The port's Waydroid package writes a launcher for each Android app
(`~/.local/share/applications/waydroid.<package>.desktop`) that calls
`activateWindow` with the app's package (`X-Maemo-Fixed-Args`, no
`Exec`): the runner starts Android if needed and opens the app with
`waydroid app launch` once Android is up. With a window per app it
opens in its own window. Otherwise the runner shows its window, and
Waydroid's `app launch` keeps the full UI while it is shown, so the app
opens there. A tap on an Android notification calls `Show()`
(Lipstick's remote action `x-nemo-remote-action-default`), while Android
opens the notification's target: in the app's own window, or in the
runner's window, which `Show()` brings up.

D-Bus interface on the session bus: service and interface
`org.sailfishosopen.WaydroidRunner`, object
`/org/sailfishosopen/WaydroidRunner`.

| Member | |
|---|---|
| `activateWindow(as)` | Launcher entry point: without arguments start Android if needed and show the window, with an Android app's package first `Launch(package)` |
| `Launch(s)` | Open the Android app with this package (once Android is up): in its own window, or in the runner's window, which it shows |
| `Show()` | Show the window; start Android if it does not run (the setup if Android is not set up yet), but not while it runs without its session. While Android runs with a window per app it does nothing |
| `Hide()` | Close the window, as the user would; Android keeps running unless the setting is `stop` |
| `Stop()` | Stop the Android session, or Android left without it |
| `Update()` | Update Android: stop it, run the update in the window and start Android again (the settings page's *Update Android*); without Android set up, `Show()` |
| `Uninstall(s)` | Uninstall the Android app with this package once Android is up (Waydroid's `UninstallApp`), and reply when Android has done it. If Android does not run, it starts without the window and stops again once the app's launcher is gone, unless the window or an app was opened meanwhile. Errors `org.sailfishosopen.WaydroidRunner.Error.NotSetUp`, `.Updating`, `.Orphaned` (Android runs without its session), `.Stopped` (Android stopped first) and `.Failed` (with Android's reason) |
| `State` (s) | `setup` (Android is not set up yet), `updating` (Android is being updated), `stopped`, `starting`, `running`, `stopping` or `error`; signal `StateChanged(s)` |
| `Open` (b) | Whether the window is open, on screen or in the app switcher; signal `OpenChanged(b)` |
| `AppWindows` (b) | Whether the Android that runs or starts has a window per app (decided at its start) |

For example:
`gdbus call --session --dest org.sailfishosopen.WaydroidRunner --object-path /org/sailfishosopen/WaydroidRunner --method org.sailfishosopen.WaydroidRunner.Hide`

## Acknowledgments

The code is based on QtWayland [example
compositor](https://github.com/qt/qtwayland/tree/5.6/examples/wayland/qml-compositor)
and adaptation of it for Sailfish:
[qxcompositor](https://github.com/elros34/qxcompositor). Code was
first evolved into [Flatpak
Runner](https://github.com/sailfishos-flatpak/flatpak-runner) and
adopted here for managing Waydroid session.

The window per app, its starting screen and the session's end with the
runner come from the Sailfish OS port for the Nothing Phone (3a)
([sfosasteroids/waydroid-runner](https://github.com/sfosasteroids/waydroid-runner)).

