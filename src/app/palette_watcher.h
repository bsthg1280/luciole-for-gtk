#pragma once

#include "model/directory_options.h"

#include <filesystem>
#include <gio/gio.h>
#include <glib.h>
#include <memory>

namespace luciole {
  class DirectoryWatch;

  // Applies $XDG_CONFIG_HOME/luciole/colors.toml when present, or automatically
  // syncs from the active GNOME/Cinnamon GTK theme (live via GSettings + gtk.css),
  // falling back to Noctalia's built-in palette.
  class PaletteWatcher {
  public:
    explicit PaletteWatcher(ColorScheme scheme);
    ~PaletteWatcher();
    PaletteWatcher(const PaletteWatcher&) = delete;
    PaletteWatcher& operator=(const PaletteWatcher&) = delete;
    void setScheme(ColorScheme scheme);

  private:
    void reload();
    void scheduleReload();
    void watch();
    void watchGSettings();

    std::filesystem::path m_path;
    ColorScheme m_scheme;
    std::filesystem::path m_watched;
    std::unique_ptr<DirectoryWatch> m_monitor;
    std::filesystem::path m_resolved;
    std::unique_ptr<DirectoryWatch> m_resolvedMonitor;
    GSettings* m_gsettings = nullptr;
    gulong m_gsettingsHandler = 0;
    GSource* m_debounce = nullptr;
  };
} // namespace luciole
