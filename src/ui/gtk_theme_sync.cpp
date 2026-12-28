#include "ui/gtk_theme_sync.h"

#include "render/core/color.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gio/gio.h>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {
  namespace fs = std::filesystem;

  std::string toLower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
  }

  std::string trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
      s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
      s.remove_suffix(1);
    }
    return std::string(s);
  }

  bool hasSchema(const char* id) {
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

  std::optional<std::string> readGSettingString(const char* schemaId, const char* key) {
    if (!hasSchema(schemaId)) {
      return std::nullopt;
    }
    GSettings* settings = g_settings_new(schemaId);
    GSettingsSchema* schema = nullptr;
    g_object_get(settings, "settings-schema", &schema, nullptr);
    std::optional<std::string> result;
    if (schema != nullptr && g_settings_schema_has_key(schema, key)) {
      char* raw = g_settings_get_string(settings, key);
      if (raw != nullptr) {
        result = std::string(raw);
        g_free(raw);
      }
    }
    if (schema != nullptr) {
      g_settings_schema_unref(schema);
    }
    g_object_unref(settings);
    return result;
  }

  std::optional<std::string> readFirstSetting(std::initializer_list<const char*> schemas, const char* key) {
    for (const char* schema : schemas) {
      if (auto val = readGSettingString(schema, key); val && !val->empty()) {
        return val;
      }
    }
    return std::nullopt;
  }

  bool isMacThemeName(std::string_view themeName) {
    const std::string lower = toLower(themeName);
    for (const std::string_view token :
         {"mac", "tahoe", "whitesur", "mojave", "monterey", "sonoma", "sequoia", "ventura", "bigsur"}) {
      if (lower.find(token) != std::string::npos) {
        return true;
      }
    }
    return false;
  }

  std::vector<std::string> splitButtons(std::string_view part) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= part.size()) {
      const auto comma = part.find(',', pos);
      const std::string token = toLower(trim(part.substr(pos, comma == std::string_view::npos ? part.size() - pos : comma - pos)));
      if (token == "close" || token == "minimize" || token == "maximize") {
        out.push_back(token);
      }
      if (comma == std::string_view::npos) {
        break;
      }
      pos = comma + 1;
    }
    return out;
  }

  std::optional<Color> parseHexColor(std::string_view sv) {
    if (sv.empty() || sv.front() != '#') {
      return std::nullopt;
    }
    sv.remove_prefix(1);
    const auto hexVal = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
      if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
      return -1;
    };
    if (sv.size() == 3) {
      const int r = hexVal(sv[0]), g = hexVal(sv[1]), b = hexVal(sv[2]);
      if (r < 0 || g < 0 || b < 0) return std::nullopt;
      return rgba(static_cast<float>(r * 17) / 255.0F, static_cast<float>(g * 17) / 255.0F,
                  static_cast<float>(b * 17) / 255.0F, 1.0F);
    }
    if (sv.size() == 6 || sv.size() == 8) {
      auto byte = [&](std::size_t idx) -> int {
        const int hi = hexVal(sv[idx]);
        const int lo = hexVal(sv[idx + 1]);
        return (hi < 0 || lo < 0) ? -1 : hi * 16 + lo;
      };
      const int r = byte(0), g = byte(2), b = byte(4);
      const int a = sv.size() == 8 ? byte(6) : 255;
      if (r < 0 || g < 0 || b < 0 || a < 0) return std::nullopt;
      return rgba(static_cast<float>(r) / 255.0F, static_cast<float>(g) / 255.0F, static_cast<float>(b) / 255.0F,
                  static_cast<float>(a) / 255.0F);
    }
    return std::nullopt;
  }

  std::optional<Color> parseRgbFunc(std::string_view sv) {
    const std::string lower = toLower(sv);
    const bool isRgba = lower.starts_with("rgba(");
    const bool isRgb = lower.starts_with("rgb(");
    if (!isRgb && !isRgba) {
      return std::nullopt;
    }
    const auto open = lower.find('(');
    const auto close = lower.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close <= open) {
      return std::nullopt;
    }
    std::string inner = lower.substr(open + 1, close - open - 1);
    std::stringstream ss(inner);
    std::vector<float> nums;
    std::string tok;
    while (std::getline(ss, tok, ',')) {
      const std::string t = trim(tok);
      char* end = nullptr;
      const float v = std::strtof(t.c_str(), &end);
      if (end == t.c_str()) {
        return std::nullopt;
      }
      nums.push_back(v);
    }
    if (nums.size() < 3) {
      return std::nullopt;
    }
    return rgba(std::clamp(nums[0] / 255.0F, 0.0F, 1.0F), std::clamp(nums[1] / 255.0F, 0.0F, 1.0F),
                std::clamp(nums[2] / 255.0F, 0.0F, 1.0F),
                nums.size() >= 4 ? std::clamp(nums[3], 0.0F, 1.0F) : 1.0F);
  }

  std::optional<Color> resolveColor(
      const std::unordered_map<std::string, std::string>& defs, std::string_view expr, int depth = 0
  ) {
    if (depth > 8) {
      return std::nullopt;
    }
    const std::string t = trim(expr);
    if (t.empty()) {
      return std::nullopt;
    }
    if (t.front() == '@') {
      const auto it = defs.find(t.substr(1));
      if (it == defs.end()) {
        return std::nullopt;
      }
      return resolveColor(defs, it->second, depth + 1);
    }
    if (auto c = parseHexColor(t)) {
      return c;
    }
    if (auto c = parseRgbFunc(t)) {
      return c;
    }
    return std::nullopt;
  }

  void parseDefineColors(const fs::path& cssPath, std::unordered_map<std::string, std::string>& defs) {
    std::ifstream in(cssPath);
    if (!in) {
      return;
    }
    std::string line;
    while (std::getline(in, line)) {
      const auto pos = line.find("@define-color ");
      if (pos == std::string::npos) {
        continue;
      }
      const std::string rest = trim(line.substr(pos + 14));
      const auto space = rest.find_first_of(" \t");
      if (space == std::string::npos) {
        continue;
      }
      const std::string name = rest.substr(0, space);
      auto semi = rest.find(';', space);
      const std::string value = trim(rest.substr(space, semi == std::string::npos ? rest.size() - space : semi - space));
      if (!name.empty() && !value.empty()) {
        defs[name] = value;
      }
    }
  }

  Color mixColor(const Color& a, const Color& b, float t) {
    const float u = 1.0F - t;
    return rgba(a.r * u + b.r * t, a.g * u + b.g * t, a.b * u + b.b * t, 1.0F);
  }

  Color accentPreset(std::string_view name) {
    const std::string l = toLower(name);
    if (l == "teal") return rgbHex(0x2190a4);
    if (l == "green") return rgbHex(0x3a944a);
    if (l == "yellow") return rgbHex(0xc88800);
    if (l == "orange") return rgbHex(0xed5b00);
    if (l == "red") return rgbHex(0xe62d42);
    if (l == "pink") return rgbHex(0xd56199);
    if (l == "purple") return rgbHex(0x9141ac);
    if (l == "slate") return rgbHex(0x6f8396);
    return rgbHex(0x3584e4);
  }

  float luminance(const Color& c) { return 0.2126F * c.r + 0.7152F * c.g + 0.0722F * c.b; }
} // namespace

luciole::GtkWindowDecorationConfig luciole::readGtkWindowDecorationConfig() {
  GtkWindowDecorationConfig cfg;
  const auto themeName =
      readFirstSetting({"org.gnome.desktop.interface", "org.cinnamon.desktop.interface"}, "gtk-theme").value_or("");
  const auto layout =
      readFirstSetting({"org.gnome.desktop.wm.preferences", "org.cinnamon.desktop.wm.preferences"}, "button-layout")
          .value_or("");

  cfg.macTrafficLights = isMacThemeName(themeName);
  if (cfg.macTrafficLights) {
    cfg.leftButtons = {"close", "minimize", "maximize"};
    cfg.rightButtons.clear();
    return cfg;
  }

  if (!layout.empty()) {
    const auto colon = layout.find(':');
    if (colon != std::string::npos) {
      cfg.leftButtons = splitButtons(layout.substr(0, colon));
      cfg.rightButtons = splitButtons(layout.substr(colon + 1));
    } else {
      cfg.rightButtons = splitButtons(layout);
    }
  }
  if (cfg.leftButtons.empty() && cfg.rightButtons.empty()) {
    cfg.rightButtons = {"minimize", "maximize", "close"};
  }
  return cfg;
}

std::optional<Palette> luciole::loadGtkThemePalette(ColorScheme scheme) {
  const auto themeName =
      readFirstSetting({"org.gnome.desktop.interface", "org.cinnamon.desktop.interface"}, "gtk-theme").value_or("");
  const auto schemePref =
      readFirstSetting({"org.gnome.desktop.interface", "org.cinnamon.desktop.interface"}, "color-scheme").value_or("");
  const auto accentName =
      readFirstSetting({"org.gnome.desktop.interface", "org.cinnamon.desktop.interface"}, "accent-color").value_or("blue");

  const std::string lowerTheme = toLower(themeName);
  const bool dark = scheme == ColorScheme::Dark ? true
      : scheme == ColorScheme::Light            ? false
      : schemePref == "prefer-dark"             ? true
      : schemePref == "prefer-light"            ? false
                                                : lowerTheme.find("dark") != std::string::npos;

  const char* home = std::getenv("HOME");
  std::vector<fs::path> candidates;
  if (home != nullptr && home[0] != '\0') {
    const fs::path h(home);
    if (dark) {
      candidates.push_back(h / ".config/gtk-4.0/gtk-dark.css");
    }
    candidates.push_back(h / ".config/gtk-4.0/gtk.css");
    if (!themeName.empty()) {
      for (const fs::path base : {h / ".themes", h / ".local/share/themes", fs::path("/usr/share/themes")}) {
        if (dark) {
          candidates.push_back(base / themeName / "gtk-4.0/gtk-dark.css");
          candidates.push_back(base / themeName / "gtk-3.0/gtk-dark.css");
        }
        candidates.push_back(base / themeName / "gtk-4.0/gtk.css");
        candidates.push_back(base / themeName / "gtk-3.0/gtk.css");
      }
    }
  }

  std::unordered_map<std::string, std::string> defs;
  std::error_code ec;
  for (const auto& p : candidates) {
    if (fs::is_regular_file(p, ec)) {
      parseDefineColors(p, defs);
      if (!defs.empty()) {
        break;
      }
    }
  }

  if (defs.empty() && themeName.empty()) {
    return std::nullopt;
  }

  const auto pick = [&](std::initializer_list<const char*> keys, Color fallback) {
    for (const char* k : keys) {
      if (const auto it = defs.find(k); it != defs.end()) {
        if (auto c = resolveColor(defs, it->second); c && c->a > 0.1F) {
          return rgba(c->r, c->g, c->b, 1.0F);
        }
      }
    }
    return fallback;
  };

  const Color defaultSurface = dark ? rgbHex(0x1e1f22) : rgbHex(0xf5f6f8);
  const Color defaultWindow = dark ? rgbHex(0x2c2e34) : rgbHex(0xe8eaef);
  const Color defaultFg = dark ? rgbHex(0xeef0f4) : rgbHex(0x1e1f22);
  const Color white = rgbHex(0xffffff);
  const Color black = rgbHex(0x000000);

  const Color surface = pick({"view_bg_color", "theme_base_color", "content_view_bg"}, defaultSurface);
  const Color windowBg = pick({"window_bg_color", "theme_bg_color"}, defaultWindow);
  const Color fg = pick({"window_fg_color", "theme_fg_color"}, defaultFg);
  const Color accent = pick({"accent_bg_color", "theme_selected_bg_color", "accent_color"}, accentPreset(accentName));
  const Color error = pick({"error_color", "destructive_bg_color", "error_bg_color"}, rgbHex(0xed5f5d));
  const Color tertiary = pick({"purple_3", "purple_2"}, mixColor(accent, rgbHex(0xa664b0), 0.65F));
  const Color secondary = mixColor(accent, fg, 0.22F);
  const Color contrastTarget = dark ? white : black;
  const Color onAccent = luminance(accent) > 0.55F ? rgbHex(0x111111) : white;
  const Color onError = luminance(error) > 0.55F ? rgbHex(0x111111) : white;

  return Palette{
      .primary = accent,
      .onPrimary = onAccent,
      .primaryContainer = mixColor(surface, accent, dark ? 0.36F : 0.22F),
      .onPrimaryContainer = mixColor(fg, accent, dark ? 0.20F : 0.45F),
      .secondary = secondary,
      .onSecondary = luminance(secondary) > 0.55F ? rgbHex(0x111111) : white,
      .secondaryContainer = mixColor(surface, secondary, dark ? 0.28F : 0.18F),
      .onSecondaryContainer = fg,
      .tertiary = tertiary,
      .onTertiary = luminance(tertiary) > 0.55F ? rgbHex(0x111111) : white,
      .tertiaryContainer = mixColor(surface, tertiary, dark ? 0.32F : 0.18F),
      .onTertiaryContainer = fg,
      .error = error,
      .onError = onError,
      .errorContainer = mixColor(surface, error, dark ? 0.30F : 0.18F),
      .onErrorContainer = dark ? mixColor(error, white, 0.65F) : mixColor(error, black, 0.55F),
      .surface = surface,
      .onSurface = fg,
      .onSurfaceVariant = mixColor(fg, surface, 0.34F),
      .surfaceContainerLow = mixColor(surface, windowBg, 0.35F),
      .surfaceContainer = mixColor(surface, windowBg, 0.72F),
      .surfaceContainerHigh = mixColor(windowBg, contrastTarget, dark ? 0.06F : 0.03F),
      .surfaceContainerHighest = mixColor(windowBg, contrastTarget, dark ? 0.13F : 0.08F),
      .outlineVariant = mixColor(surface, contrastTarget, dark ? 0.24F : 0.18F),
      .shadow = black,
      .scrim = black,
      .hover = mixColor(windowBg, contrastTarget, dark ? 0.12F : 0.08F),
      .onHover = fg,
  };
}
