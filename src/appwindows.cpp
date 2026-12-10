// SPDX-License-Identifier: BSD-3-Clause
// This file is part of waydroid-runner.

#include "appwindows.h"

#include <cstring>
#include <iostream>

#include <QFileInfo>
#include <QSettings>

#include <wayland-client.h>

namespace {

void registryGlobal(void *data, wl_registry *, uint32_t, const char *interface, uint32_t version)
{
  if (!std::strcmp(interface, "alien_manager") && version >= 2)
    *static_cast<bool *>(data) = true;
}

void registryGlobalRemove(void *, wl_registry *, uint32_t)
{
}

const wl_registry_listener registryListener = {
  registryGlobal,
  registryGlobalRemove,
};

const QString waydroidConfig = QStringLiteral("/var/lib/waydroid/waydroid.cfg");
// the distribution's overlay (Waydroid's images.extra_overlay)
const QString overlayConfig = QStringLiteral("/usr/share/waydroid-extra/overlay.cfg");
const QString overlayHwcomposer = QStringLiteral("/usr/share/waydroid-extra/overlay/vendor/lib64/hw/hwcomposer.waydroid.so");

QString iniValue(const QSettings &ini, const char *key)
{
  return ini.value(QLatin1String(key)).toString().trimmed();
}

}

bool compositorOffersAlienManager()
{
  // A connection of its own: Qt's has bound what it needs already, and the
  // registry is read only once here
  wl_display *display = wl_display_connect(nullptr);
  if (!display)
    return false;

  bool found = false;
  wl_registry *registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, &registryListener, &found);
  wl_display_roundtrip(display);
  wl_registry_destroy(registry);
  wl_display_disconnect(display);
  return found;
}

bool appWindowsAvailable()
{
  const QSettings waydroid(waydroidConfig, QSettings::IniFormat);
  if (iniValue(waydroid, "properties/persist.waydroid.alien_windows") == QLatin1String("false"))
    {
      std::cerr << "Per-app windows: off (persist.waydroid.alien_windows in waydroid.cfg)\n";
      return false;
    }

  if (!QFileInfo::exists(overlayHwcomposer))
    {
      std::cerr << "Per-app windows: Android's display driver for them is not installed\n";
      return false;
    }
  const QSettings overlay(overlayConfig, QSettings::IniFormat);
  const QString system = iniValue(overlay, "images/system_datetime");
  const QString vendor = iniValue(overlay, "images/vendor_datetime");
  if (system.isEmpty() || vendor.isEmpty() ||
      system != iniValue(waydroid, "waydroid/system_datetime") ||
      vendor != iniValue(waydroid, "waydroid/vendor_datetime"))
    {
      std::cerr << "Per-app windows: Android's display driver for them was built for other Android images\n";
      return false;
    }

  if (!compositorOffersAlienManager())
    {
      std::cerr << "Per-app windows: the compositor offers no alien_manager\n";
      return false;
    }
  return true;
}
