#include "app/palette_watcher.h"

#include "core/log.h"
#include "fs/directory_watch.h"
#include "ui/gtk_theme_sync.h"
#include "ui/palette_file.h"

#include <glib.h>

namespace {
  constexpr auto kLog = Logger("palette");

  bool schemaExists(const char* id) {
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    if (source == nullptr) {
      return false;
    }
    GSettingsSchema* schema = g_settings_schema_source_lookup(source, id, TRUE);
    if (schema != nullptr) {
      g_settings_schema_unref(schema);
      return true;
    }
    return false;
  }
} // namespace

luciole::PaletteWatcher::PaletteWatcher(ColorScheme scheme) : m_path(palettePath()), m_scheme(scheme) {
  watch();
  watchGSettings();
  reload();
}

luciole::PaletteWatcher::~PaletteWatcher() {
  if (m_gsettings != nullptr) {
    if (m_gsettingsHandler != 0) {
      g_signal_handler_disconnect(m_gsettings, m_gsettingsHandler);
    }
    g_object_unref(m_gsettings);
  }
  if (m_debounce) {
    g_source_destroy(m_debounce);
    g_source_unref(m_debounce);
  }
}

void luciole::PaletteWatcher::setScheme(ColorScheme scheme) {
  if (scheme == m_scheme) {
    return;
  }
  m_scheme = scheme;
  reload();
}

void luciole::PaletteWatcher::reload() {
  std::error_code ec;
  if (std::filesystem::exists(m_path, ec)) {
    auto palette = loadPalette(m_path, m_scheme);
    if (!palette) {
      kLog.warn("{}", palette.error());
      return;
    }
    setPalette(*palette);
    return;
  }
  if (auto gtkPalette = loadGtkThemePalette(m_scheme)) {
    setPalette(*gtkPalette);
    return;
  }
  setPalette(defaultPalette(m_scheme));
}

void luciole::PaletteWatcher::scheduleReload() {
  if (m_debounce) {
    g_source_destroy(m_debounce);
    g_source_unref(m_debounce);
  }
  m_debounce = g_timeout_source_new(100);
  g_source_set_callback(
      m_debounce,
      [](gpointer data) -> gboolean {
        auto* self = static_cast<PaletteWatcher*>(data);
        g_source_unref(std::exchange(self->m_debounce, nullptr));
        self->watch();
        self->reload();
        return G_SOURCE_REMOVE;
      },
      this, nullptr
  );
  g_source_attach(m_debounce, g_main_context_default());
}

void luciole::PaletteWatcher::watchGSettings() {
  const char* schema = schemaExists("org.gnome.desktop.interface") ? "org.gnome.desktop.interface"
      : schemaExists("org.cinnamon.desktop.interface")             ? "org.cinnamon.desktop.interface"
                                                                   : nullptr;
  if (schema == nullptr) {
    return;
  }
  m_gsettings = g_settings_new(schema);
  m_gsettingsHandler = g_signal_connect(
      m_gsettings, "changed",
      G_CALLBACK(+[](GSettings*, gchar* key, gpointer userData) {
        if (key == nullptr) {
          return;
        }
        const std::string_view k(key);
        if (k == "gtk-theme" || k == "color-scheme" || k == "accent-color") {
          static_cast<PaletteWatcher*>(userData)->scheduleReload();
        }
      }),
      this
  );
}

void luciole::PaletteWatcher::watch() {
  const auto folder = m_path.parent_path();
  std::error_code error;
  const auto target = std::filesystem::is_directory(folder, error) ? folder : folder.parent_path();
  if (target != m_watched || !m_monitor) {
    m_watched = target;
    m_monitor = DirectoryWatch::start(target, [this, folder](const std::filesystem::path& path) {
      if (path == m_path || path == folder) {
        scheduleReload();
      }
    });
  }

  const auto resolved = std::filesystem::canonical(m_path, error);
  if (error || resolved == m_resolved) {
    return;
  }
  m_resolved = resolved;
  m_resolvedMonitor.reset();
  if (resolved != m_path) {
    m_resolvedMonitor = DirectoryWatch::start(resolved.parent_path(), [this](const std::filesystem::path& path) {
      if (path == m_resolved) {
        scheduleReload();
      }
    });
  }
}
