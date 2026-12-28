#pragma once

#include "model/directory_options.h"
#include "ui/palette.h"

#include <optional>
#include <string>
#include <vector>

namespace luciole {
  struct GtkWindowDecorationConfig {
    bool macTrafficLights = true;
    std::vector<std::string> leftButtons;
    std::vector<std::string> rightButtons;
  };

  // Reads the active desktop's GTK theme name, color-scheme, and accent color from
  // GNOME or Cinnamon GSettings and parses @define-color tokens from gtk.css into a
  // cohesive 28-role Luciole palette. Returns nullopt when no usable GTK theme is found.
  std::optional<Palette> loadGtkThemePalette(ColorScheme scheme);

  // Reads window button layout and macOS-theme detection from GNOME/Cinnamon GSettings.
  GtkWindowDecorationConfig readGtkWindowDecorationConfig();
} // namespace luciole
