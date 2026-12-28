<p align="center">
  <img src="assets/icons/dev.noctalia.luciole.svg" alt="Luciole for GTK Logo" width="160" />
</p>

<h1 align="center">Luciole for GTK</h1>

<p align="center">
  <strong>A native Wayland file manager forked from <a href="https://github.com/noctalia-dev/luciole">noctalia-dev/luciole</a>, tailored for GTK desktops (GNOME Wayland, Cinnamon Wayland, etc.) with Liquid Glass UI, modern 4-type folder previews, automatic GTK theme sync, and an ergonomic zoom slider.</strong>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/license-MIT-blue?style=for-the-badge" alt="MIT License" />
  <img src="https://img.shields.io/badge/C%2B%2B-23-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++23" />
  <img src="https://img.shields.io/badge/Wayland-Native-yellow?style=for-the-badge" alt="Native Wayland" />
  <img src="https://img.shields.io/badge/GTK%20DE-GNOME%20%7C%20Cinnamon-4A86CF?style=for-the-badge" alt="GTK Desktops" />
</p>

---

## Screenshots

### Grid View — 4-Type Folder Previews & Liquid Glass Chrome
![Luciole for GTK Grid View Showcase](docs/screenshots/grid-folder-showcase.png)

### List View — Floating Glass Sidebar, Preview Panel & Adaptive macOS Traffic Lights
![Luciole for GTK List View Showcase](docs/screenshots/list-folder-previews.png)

---

## Why Luciole for GTK? (Advantages over Upstream)

Upstream [noctalia-dev/luciole](https://github.com/noctalia-dev/luciole) is built primarily for the Noctalia shell ecosystem and expects a manually managed `colors.toml`. **Luciole for GTK** keeps **100% of Luciole's ultra-fast C++23 / Wayland / OpenGL ES core & UX** while adding desktop integration and visual upgrades designed for GTK users:

| Feature | Upstream `noctalia-dev/luciole` | **Luciole for GTK** |
| :--- | :--- | :--- |
| **GTK Theme Sync (GNOME / Cinnamon)** | Static built-in Noctalia palette unless `colors.toml` is written manually | **Automatic & live-reloading:** listens to `GSettings` (`gtk-theme`, `color-scheme`, `accent-color`) and parses `@define-color` from active GTK3/GTK4 CSS (`colors.toml` still works as override) |
| **Window Controls (`button-layout`)** | Fixed right-side Tabler glyphs | **Adaptive:** follows `button-layout` on standard GTK themes (Adwaita, Mint-Y, Colloid…), and automatically renders **16×16 macOS traffic lights** on the left with hover symbols for macOS-inspired themes (MacTahoe, WhiteSur, Mojave…) |
| **Liquid Glass & Finder-Inspired Chrome** | Flat solid containers | Custom **OpenGL ES SDF specular rim & sheen shader**, rounded floating glass **Sidebar** & **Preview Panel**, pill-shaped breadcrumb/search/tabs/buttons, and rounded transparent outer window corners |
| **Smart 4-Type Folder Content Previews** | Plain folder icon only | **2×2 showcase pocket with a 60% low translucent glass flap** displaying up to **4 diverse file types** per folder (`Image`, `Video ▶`, `PDF`, `DOC`, `XLS`, `PPT`, `Code`, `Audio`, `ZIP`, `Subfolder`, `Document`) — async, non-blocking, works in **Grid View, List View (`≥ 32px`), Preview Panel & Quick Preview (`Space`)** |
| **Ergonomic Zoom Slider** | Keyboard shortcuts / Ctrl+Scroll only | Smooth **`ui::slider` zoom control** with live `%` reset pill right inside the `⋮` menu — works across Grid, List, and Miller views without closing the menu |
| **Core UX & Performance** | C++23, native Wayland, tabs, split view, Miller columns, batch rename, disk usage, `xdg-desktop-portal` | **100% preserved** |

> **Note:** Like upstream Luciole, this is a native **Wayland** application (no X11 backend). It runs smoothly on **GNOME Wayland**, **Cinnamon Wayland**, Hyprland, Sway, Niri, and KDE Wayland.

---

## Build & Installation

### Dependencies

#### Arch / Manjaro
```bash
sudo pacman -S --needed --asdeps meson ninja nlohmann-json stb wayland-protocols
```
Runtime dependencies: `cairo`, `curl`, `dconf`, `fontconfig`, `freetype2`, `gdk-pixbuf2`, `glib2`, `gsettings-desktop-schemas`, `gvfs`, `harfbuzz`, `libarchive`, `libglvnd`, `libpng`, `librsvg`, `libxkbcommon`, `libxml2`, `pango`, `tomlplusplus`, `wayland`, `xz`.

#### Debian / Ubuntu
> Requires a C++23-capable compiler (`g++ >= 13`, e.g., **Ubuntu 24.04+** or **Debian 13 / Trixie**).

```bash
sudo apt update
sudo apt install -y \
  git g++ meson ninja-build pkg-config \
  wayland-protocols libwayland-dev libwayland-egl-backend-dev \
  libxkbcommon-dev libegl-dev libgles-dev \
  libcairo2-dev libfontconfig1-dev libfreetype-dev libharfbuzz-dev libpango1.0-dev \
  libglib2.0-dev libgdk-pixbuf-2.0-dev librsvg2-dev libpng-dev \
  libxml2-dev libcurl4-openssl-dev libarchive-dev liblzma-dev libacl1-dev \
  nlohmann-json3-dev libtomlplusplus-dev libstb-dev
```
Optional runtime packages for thumbnails & network locations:
```bash
sudo apt install -y gvfs gvfs-backends ffmpeg ffmpegthumbnailer poppler-utils bubblewrap 7zip
```

#### Fedora
```bash
sudo dnf install -y \
  git gcc-c++ meson ninja-build pkgconf-pkg-config \
  wayland-protocols-devel wayland-devel libxkbcommon-devel \
  mesa-libEGL-devel mesa-libGLES-devel \
  cairo-devel fontconfig-devel freetype-devel harfbuzz-devel pango-devel \
  glib2-devel gdk-pixbuf2-devel librsvg2-devel libpng-devel \
  libxml2-devel libcurl-devel libarchive-devel xz-devel libacl-devel \
  json-devel tomlplusplus-devel stb_image_resize2-devel
```
Optional runtime packages for thumbnails & network locations:
```bash
sudo dnf install -y gvfs gvfs-smb gvfs-mtp gvfs-afc gvfs-nfs ffmpeg poppler-utils bubblewrap p7zip
```

### Compile & Install
```bash
git clone https://github.com/bsthg1280/luciole-for-gtk.git
cd luciole-for-gtk
meson setup build-release --prefix=/usr --buildtype=release -Db_ndebug=true -Dtests=disabled -Dbuild_revision="$(git rev-parse --short=9 HEAD)"
meson compile -C build-release
sudo meson install -C build-release
```

*(Optional)* Set **Luciole for GTK** as your default file manager:
```bash
xdg-mime default dev.noctalia.luciole.desktop inode/directory
```

### Configuration
- **Automatic GTK theme sync** works out of the box when `~/.config/luciole/colors.toml` is absent.
- Creating `~/.config/luciole/colors.toml` lets you override the palette manually with live reload.
- In `~/.config/luciole/settings.toml`, set `folder_previews = true` (default) or `false` under `[browser]`, or toggle **Folder Previews** directly in **Settings → Thumbnails**.

---

## Attribution & License

Forked from **[noctalia-dev/luciole](https://github.com/noctalia-dev/luciole)** under the **MIT License**. See [LICENSE](LICENSE) for full copyright and license terms.
