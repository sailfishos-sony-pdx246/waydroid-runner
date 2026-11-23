// SPDX-License-Identifier: BSD-3-Clause
// This file is part of waydroid-runner.

#include "appwindows.h"

#include <cstring>

#include <wayland-client.h>

namespace {

void registryGlobal(void *data, wl_registry *, uint32_t, const char *interface, uint32_t)
{
  if (!std::strcmp(interface, "alien_manager"))
    *static_cast<bool *>(data) = true;
}

void registryGlobalRemove(void *, wl_registry *, uint32_t)
{
}

const wl_registry_listener registryListener = {
  registryGlobal,
  registryGlobalRemove,
};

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
