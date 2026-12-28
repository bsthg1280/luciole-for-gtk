#include "thumbnails/folder_preview.h"

#include <algorithm>
#include <cairo/cairo.h>
#include <cmath>
#include <cstdint>

namespace {
  struct SurfaceGuard {
    cairo_surface_t* surface = nullptr;
    ~SurfaceGuard() {
      if (surface != nullptr) {
        cairo_surface_destroy(surface);
      }
    }
  };

  struct ContextGuard {
    cairo_t* cr = nullptr;
    ~ContextGuard() {
      if (cr != nullptr) {
        cairo_destroy(cr);
      }
    }
  };

  cairo_surface_t* makePremultipliedSurface(const LoadedImageFile& src) {
    if (src.width <= 0 || src.height <= 0 || src.rgba.size() < static_cast<std::size_t>(src.width) * src.height * 4) {
      return nullptr;
    }
    cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, src.width, src.height);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
      cairo_surface_destroy(surf);
      return nullptr;
    }
    const int stride = cairo_image_surface_get_stride(surf);
    unsigned char* dstBase = cairo_image_surface_get_data(surf);
    for (int y = 0; y < src.height; ++y) {
      auto* dst = reinterpret_cast<std::uint32_t*>(dstBase + y * stride);
      const std::uint8_t* row = src.rgba.data() + static_cast<std::size_t>(y) * src.width * 4;
      for (int x = 0; x < src.width; ++x) {
        const std::uint32_t r = row[x * 4 + 0];
        const std::uint32_t g = row[x * 4 + 1];
        const std::uint32_t b = row[x * 4 + 2];
        const std::uint32_t a = row[x * 4 + 3];
        const std::uint32_t pr = (r * a + 127U) / 255U;
        const std::uint32_t pg = (g * a + 127U) / 255U;
        const std::uint32_t pb = (b * a + 127U) / 255U;
        dst[x] = (a << 24U) | (pr << 16U) | (pg << 8U) | pb;
      }
    }
    cairo_surface_mark_dirty(surf);
    return surf;
  }

  LoadedImageFile extractStraightRgba(cairo_surface_t* surf, int side) {
    cairo_surface_flush(surf);
    const int stride = cairo_image_surface_get_stride(surf);
    const unsigned char* srcBase = cairo_image_surface_get_data(surf);
    LoadedImageFile out;
    out.width = side;
    out.height = side;
    out.rgba.resize(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y) {
      const auto* src = reinterpret_cast<const std::uint32_t*>(srcBase + y * stride);
      std::uint8_t* dst = out.rgba.data() + static_cast<std::size_t>(y) * side * 4;
      for (int x = 0; x < side; ++x) {
        const std::uint32_t px = src[x];
        const std::uint32_t a = (px >> 24U) & 0xFFU;
        std::uint32_t r = (px >> 16U) & 0xFFU;
        std::uint32_t g = (px >> 8U) & 0xFFU;
        std::uint32_t b = px & 0xFFU;
        if (a > 0 && a < 255) {
          r = std::min(255U, (r * 255U + a / 2U) / a);
          g = std::min(255U, (g * 255U + a / 2U) / a);
          b = std::min(255U, (b * 255U + a / 2U) / a);
        }
        dst[x * 4 + 0] = static_cast<std::uint8_t>(r);
        dst[x * 4 + 1] = static_cast<std::uint8_t>(g);
        dst[x * 4 + 2] = static_cast<std::uint8_t>(b);
        dst[x * 4 + 3] = static_cast<std::uint8_t>(a);
      }
    }
    return out;
  }

  void roundedRectPath(cairo_t* cr, double x, double y, double w, double h, double r) {
    const double rad = std::min({r, w * 0.5, h * 0.5});
    cairo_new_path(cr);
    cairo_arc(cr, x + w - rad, y + rad, rad, -M_PI / 2.0, 0.0);
    cairo_arc(cr, x + w - rad, y + h - rad, rad, 0.0, M_PI / 2.0);
    cairo_arc(cr, x + rad, y + h - rad, rad, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + rad, y + rad, rad, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(cr);
  }

  void folderBackPath(cairo_t* cr, double s, double xL, double yTopTab, double xR, double yBot) {
    const double h = yBot - yTopTab;
    const double w = xR - xL;
    const double yTopBody = yTopTab + h * 0.11;
    const double r = std::min(w, h) * 0.088;
    const double rTab = std::min(w, h) * 0.060;
    const double tabEnd = xL + w * 0.38;
    const double shoulderEnd = xL + w * 0.46;

    cairo_new_path(cr);
    cairo_move_to(cr, xL, yTopTab + rTab);
    cairo_arc(cr, xL + rTab, yTopTab + rTab, rTab, M_PI, 3.0 * M_PI / 2.0);
    cairo_line_to(cr, tabEnd - rTab * 0.35, yTopTab);
    cairo_curve_to(cr, tabEnd + 0.02 * s, yTopTab, shoulderEnd - 0.02 * s, yTopBody, shoulderEnd, yTopBody);
    cairo_line_to(cr, xR - r, yTopBody);
    cairo_arc(cr, xR - r, yTopBody + r, r, -M_PI / 2.0, 0.0);
    cairo_line_to(cr, xR, yBot - r);
    cairo_arc(cr, xR - r, yBot - r, r, 0.0, M_PI / 2.0);
    cairo_line_to(cr, xL + r, yBot);
    cairo_arc(cr, xL + r, yBot - r, r, M_PI / 2.0, M_PI);
    cairo_close_path(cr);
  }

  void drawCenteredLabel(cairo_t* cr, const char* text, double cx, double cy, double fontSize) {
    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, fontSize);
    cairo_text_extents_t ext{};
    cairo_text_extents(cr, text, &ext);
    cairo_move_to(cr, cx - ext.width * 0.5 - ext.x_bearing, cy - ext.height * 0.5 - ext.y_bearing);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.98);
    cairo_show_text(cr, text);
  }

  void drawLines(cairo_t* cr, double x, double y, double w, double h, int rows, double r, double g, double b, double a) {
    cairo_set_source_rgba(cr, r, g, b, a);
    const double lh = std::max(1.2, h / (rows * 2.2));
    for (int i = 0; i < rows; ++i) {
      const double ly = y + i * (lh * 2.15);
      const double lw = w * (i == rows - 1 ? 0.52 : (i % 2 == 0 ? 0.90 : 0.72));
      roundedRectPath(cr, x, ly, lw, lh, lh * 0.5);
      cairo_fill(cr);
    }
  }

  void drawBadgeCard(
      cairo_t* cr, int side, double ix, double iy, double iw, double ih, double innerR, bool showText, double hr,
      double hg, double hb, const char* label, luciole::FolderPreviewItemKind kind
  ) {
    (void)side;
    const double headerH = ih * (showText ? 0.44 : 0.38);
    cairo_save(cr);
    roundedRectPath(cr, ix, iy, iw, ih, innerR);
    cairo_clip(cr);

    // Header band.
    cairo_set_source_rgba(cr, hr, hg, hb, 0.98);
    cairo_rectangle(cr, ix, iy, iw, headerH);
    cairo_fill(cr);

    if (showText && label != nullptr) {
      drawCenteredLabel(cr, label, ix + iw * 0.5, iy + headerH * 0.52, std::max(7.0, headerH * 0.58));
    }

    const double bx = ix + iw * 0.12;
    const double by = iy + headerH + ih * 0.11;
    const double bw = iw * 0.76;
    const double bh = ih - headerH - ih * 0.20;

    if (kind == luciole::FolderPreviewItemKind::Sheet) {
      // Crisp 3x2 spreadsheet grid.
      cairo_set_source_rgba(cr, 0.18, 0.52, 0.22, 0.38);
      cairo_set_line_width(cr, std::max(0.8, iw * 0.025));
      for (int r = 0; r <= 2; ++r) {
        const double yy = by + bh * (static_cast<double>(r) / 2.0);
        cairo_move_to(cr, bx, yy);
        cairo_line_to(cr, bx + bw, yy);
      }
      for (int c = 0; c <= 3; ++c) {
        const double xx = bx + bw * (static_cast<double>(c) / 3.0);
        cairo_move_to(cr, xx, by);
        cairo_line_to(cr, xx, by + bh);
      }
      cairo_stroke(cr);
    } else if (kind == luciole::FolderPreviewItemKind::Slide) {
      // Mini presentation slide frame with accent chart dot.
      roundedRectPath(cr, bx, by, bw, bh, std::max(1.0, bh * 0.12));
      cairo_set_source_rgba(cr, 0.96, 0.52, 0.12, 0.24);
      cairo_fill(cr);
      cairo_arc(cr, bx + bw * 0.28, by + bh * 0.50, std::max(1.5, bh * 0.26), 0.0, 2.0 * M_PI);
      cairo_set_source_rgba(cr, 0.94, 0.42, 0.04, 0.72);
      cairo_fill(cr);
      drawLines(cr, bx + bw * 0.52, by + bh * 0.24, bw * 0.38, bh * 0.55, 2, 0.42, 0.32, 0.25, 0.55);
    } else if (kind == luciole::FolderPreviewItemKind::Archive) {
      // Zipper dashes in the middle.
      const double cx = ix + iw * 0.5;
      const double dw = std::max(2.0, iw * 0.10);
      const double dh = std::max(1.2, bh * 0.22);
      cairo_set_source_rgba(cr, 0.76, 0.42, 0.04, 0.80);
      for (int i = 0; i < 3; ++i) {
        const double ox = (i % 2 == 0) ? -dw * 0.65 : -dw * 0.35;
        roundedRectPath(cr, cx + ox, by + i * (dh * 1.45), dw, dh, dh * 0.3);
        cairo_fill(cr);
      }
    } else {
      drawLines(cr, bx, by, bw, bh, 3, 0.44, 0.50, 0.60, 0.58);
    }
    cairo_restore(cr);
  }

  void drawItemTile(
      cairo_t* cr, int side, double s, double cx, double cy, double cw, double ch, double angleDeg,
      const luciole::FolderPreviewItem& item
  ) {
    cairo_save(cr);
    cairo_translate(cr, cx * s, cy * s);
    cairo_rotate(cr, angleDeg * M_PI / 180.0);

    const double w = cw * s;
    const double h = ch * s;
    const double x = -w * 0.5;
    const double y = -h * 0.5;
    const double r = std::min(w, h) * 0.14;
    const bool showText = side >= 64;

    // Soft drop shadow.
    roundedRectPath(cr, x, y + std::max(1.0, 0.012 * s), w, h, r);
    cairo_set_source_rgba(cr, 0.0, 0.06, 0.18, 0.28);
    cairo_fill(cr);

    // Card base.
    roundedRectPath(cr, x, y, w, h, r);
    if (item.kind == luciole::FolderPreviewItemKind::Code) {
      cairo_set_source_rgba(cr, 0.12, 0.15, 0.20, 0.99);
    } else if (item.kind == luciole::FolderPreviewItemKind::Video) {
      cairo_set_source_rgba(cr, 0.11, 0.14, 0.20, 0.99);
    } else if (item.kind == luciole::FolderPreviewItemKind::Audio) {
      cairo_set_source_rgba(cr, 0.38, 0.14, 0.62, 0.99);
    } else if (item.kind == luciole::FolderPreviewItemKind::Subfolder) {
      cairo_set_source_rgba(cr, 0.96, 0.98, 1.0, 0.94);
    } else {
      cairo_set_source_rgba(cr, 0.98, 0.99, 1.0, 0.99);
    }
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.72);
    cairo_set_line_width(cr, std::max(0.8, 0.010 * s));
    cairo_stroke(cr);

    const double pad = std::max(1.0, std::min(w, h) * 0.075);
    const double ix = x + pad;
    const double iy = y + pad;
    const double iw = w - pad * 2.0;
    const double ih = h - pad * 2.0;
    const double innerR = std::max(1.0, r - pad * 0.55);

    switch (item.kind) {
    case luciole::FolderPreviewItemKind::Image:
    case luciole::FolderPreviewItemKind::Video: {
      if (item.image.has_value()) {
        SurfaceGuard imgSurf{makePremultipliedSurface(*item.image)};
        if (imgSurf.surface != nullptr) {
          cairo_save(cr);
          roundedRectPath(cr, ix, iy, iw, ih, innerR);
          cairo_clip(cr);
          const double sx = iw / static_cast<double>(item.image->width);
          const double sy = ih / static_cast<double>(item.image->height);
          const double cover = std::max(sx, sy);
          const double drawW = static_cast<double>(item.image->width) * cover;
          const double drawH = static_cast<double>(item.image->height) * cover;
          cairo_translate(cr, ix + (iw - drawW) * 0.5, iy + (ih - drawH) * 0.5);
          cairo_scale(cr, cover, cover);
          cairo_set_source_surface(cr, imgSurf.surface, 0.0, 0.0);
          cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
          cairo_paint(cr);
          cairo_restore(cr);
        }
      } else if (item.kind == luciole::FolderPreviewItemKind::Video) {
        cairo_pattern_t* vg = cairo_pattern_create_linear(ix, iy, ix + iw, iy + ih);
        cairo_pattern_add_color_stop_rgba(vg, 0.0, 0.14, 0.18, 0.28, 1.0);
        cairo_pattern_add_color_stop_rgba(vg, 1.0, 0.08, 0.10, 0.16, 1.0);
        roundedRectPath(cr, ix, iy, iw, ih, innerR);
        cairo_set_source(cr, vg);
        cairo_fill(cr);
        cairo_pattern_destroy(vg);
      } else {
        roundedRectPath(cr, ix, iy, iw, ih, innerR);
        cairo_set_source_rgba(cr, 0.28, 0.66, 0.96, 0.35);
        cairo_fill(cr);
      }
      if (item.kind == luciole::FolderPreviewItemKind::Video) {
        // Translucent circular Play button overlay.
        const double pr = std::min(iw, ih) * 0.28;
        cairo_arc(cr, ix + iw * 0.5, iy + ih * 0.5, pr, 0.0, 2.0 * M_PI);
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.55);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.85);
        cairo_set_line_width(cr, std::max(0.8, pr * 0.11));
        cairo_stroke(cr);
        // Play triangle.
        const double t = pr * 0.48;
        const double pcx = ix + iw * 0.5 + t * 0.12;
        const double pcy = iy + ih * 0.5;
        cairo_new_path(cr);
        cairo_move_to(cr, pcx - t * 0.72, pcy - t * 0.88);
        cairo_line_to(cr, pcx + t * 0.92, pcy);
        cairo_line_to(cr, pcx - t * 0.72, pcy + t * 0.88);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.96);
        cairo_fill(cr);
      }
      break;
    }
    case luciole::FolderPreviewItemKind::Pdf:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.90, 0.22, 0.21, "PDF", item.kind);
      break;
    case luciole::FolderPreviewItemKind::Word:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.12, 0.53, 0.90, "DOC", item.kind);
      break;
    case luciole::FolderPreviewItemKind::Sheet:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.18, 0.49, 0.20, "XLS", item.kind);
      break;
    case luciole::FolderPreviewItemKind::Slide:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.94, 0.42, 0.02, "PPT", item.kind);
      break;
    case luciole::FolderPreviewItemKind::Archive:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.85, 0.47, 0.04, "ZIP", item.kind);
      break;
    case luciole::FolderPreviewItemKind::Code: {
      const double lh = std::max(1.4, ih * 0.105);
      const double gap = ih * 0.19;
      struct CodeLine { double x0, len, r, g, b; };
      const CodeLine lines[4] = {
          {0.08, 0.44, 0.78, 0.50, 0.98},
          {0.18, 0.66, 0.34, 0.82, 0.98},
          {0.18, 0.50, 0.52, 0.90, 0.52},
          {0.08, 0.34, 0.98, 0.80, 0.34},
      };
      for (int i = 0; i < 4; ++i) {
        roundedRectPath(cr, ix + iw * lines[i].x0, iy + ih * 0.14 + i * gap, iw * lines[i].len, lh, lh * 0.5);
        cairo_set_source_rgba(cr, lines[i].r, lines[i].g, lines[i].b, 0.94);
        cairo_fill(cr);
      }
      break;
    }
    case luciole::FolderPreviewItemKind::Audio: {
      cairo_pattern_t* ag = cairo_pattern_create_linear(ix, iy, ix + iw, iy + ih);
      cairo_pattern_add_color_stop_rgba(ag, 0.0, 0.66, 0.24, 0.92, 1.0);
      cairo_pattern_add_color_stop_rgba(ag, 1.0, 0.38, 0.14, 0.72, 1.0);
      roundedRectPath(cr, ix, iy, iw, ih, innerR);
      cairo_set_source(cr, ag);
      cairo_fill(cr);
      cairo_pattern_destroy(ag);
      // Crisp white equalizer bars.
      const double bars[5] = {0.34, 0.72, 0.92, 0.56, 0.40};
      const double barW = iw * 0.095;
      const double totalW = barW * 5.0 + barW * 0.6 * 4.0;
      const double startX = ix + (iw - totalW) * 0.5;
      cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.95);
      for (int i = 0; i < 5; ++i) {
        const double bh = ih * 0.62 * bars[i];
        roundedRectPath(cr, startX + i * barW * 1.6, iy + (ih - bh) * 0.5, barW, bh, barW * 0.5);
        cairo_fill(cr);
      }
      break;
    }
    case luciole::FolderPreviewItemKind::Subfolder: {
      folderBackPath(cr, s, ix + iw * 0.08, iy + ih * 0.12, ix + iw * 0.92, iy + ih * 0.88);
      cairo_pattern_t* fg = cairo_pattern_create_linear(0.0, iy, 0.0, iy + ih);
      cairo_pattern_add_color_stop_rgba(fg, 0.0, 0.34, 0.80, 1.0, 1.0);
      cairo_pattern_add_color_stop_rgba(fg, 1.0, 0.10, 0.52, 0.92, 1.0);
      cairo_set_source(cr, fg);
      cairo_fill(cr);
      cairo_pattern_destroy(fg);
      break;
    }
    case luciole::FolderPreviewItemKind::Document:
      drawBadgeCard(cr, side, ix, iy, iw, ih, innerR, showText, 0.35, 0.56, 0.78, "FILE", item.kind);
      break;
    }

    cairo_restore(cr);
  }
} // namespace

LoadedImageFile luciole::renderFolderPreview(int side, const FolderPreviewInput& input) {
  const int safeSide = std::clamp(side, 32, 512);
  const double s = static_cast<double>(safeSide);

  SurfaceGuard surf{cairo_image_surface_create(CAIRO_FORMAT_ARGB32, safeSide, safeSide)};
  ContextGuard ctx{cairo_create(surf.surface)};
  cairo_t* cr = ctx.cr;
  cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);

  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

  // 1. Soft bottom contact shadow.
  cairo_save(cr);
  cairo_translate(cr, 0.50 * s, 0.89 * s);
  cairo_scale(cr, 0.41 * s, 0.045 * s);
  cairo_pattern_t* shadow = cairo_pattern_create_radial(0.0, 0.0, 0.05, 0.0, 0.0, 1.0);
  cairo_pattern_add_color_stop_rgba(shadow, 0.0, 0.0, 0.05, 0.16, 0.38);
  cairo_pattern_add_color_stop_rgba(shadow, 1.0, 0.0, 0.05, 0.16, 0.0);
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * M_PI);
  cairo_set_source(cr, shadow);
  cairo_fill(cr);
  cairo_pattern_destroy(shadow);
  cairo_restore(cr);

  // 2. Modern front-facing macOS Tahoe back plate.
  folderBackPath(cr, s, 0.07 * s, 0.10 * s, 0.93 * s, 0.875 * s);
  cairo_pattern_t* backGrad = cairo_pattern_create_linear(0.0, 0.10 * s, 0.0, 0.875 * s);
  cairo_pattern_add_color_stop_rgba(backGrad, 0.0, 0.14, 0.56, 0.96, 0.98);
  cairo_pattern_add_color_stop_rgba(backGrad, 1.0, 0.05, 0.38, 0.78, 1.0);
  cairo_set_source(cr, backGrad);
  cairo_fill_preserve(cr);
  cairo_pattern_destroy(backGrad);
  cairo_set_source_rgba(cr, 0.65, 0.88, 1.0, 0.36);
  cairo_set_line_width(cr, std::max(0.8, 0.010 * s));
  cairo_stroke(cr);

  // 3. Up to 4 diverse preview tiles in the wide ~60% open showcase window (y = 0.17..0.63).
  const std::size_t n = std::min<std::size_t>(input.items.size(), 4);
  if (n > 0) {
    cairo_save(cr);
    cairo_rectangle(cr, 0.05 * s, 0.0, 0.90 * s, 0.85 * s);
    cairo_clip(cr);

    if (n == 1) {
      drawItemTile(cr, safeSide, s, 0.50, 0.39, 0.56, 0.43, -1.5, input.items[0]);
    } else if (n == 2) {
      drawItemTile(cr, safeSide, s, 0.68, 0.40, 0.39, 0.40, 3.0, input.items[1]);
      drawItemTile(cr, safeSide, s, 0.32, 0.40, 0.39, 0.40, -3.0, input.items[0]);
    } else {
      // Crisp 2x2 showcase grid so all 4 distinct file types stay large & readable above the 60% low flap.
      struct Slot { double cx, cy, angle; };
      const Slot slots[4] = {
          {0.305, 0.295, -1.8},
          {0.695, 0.295, 1.8},
          {0.305, 0.525, 1.2},
          {0.695, 0.525, -1.2},
      };
      for (std::size_t i = 0; i < n; ++i) {
        drawItemTile(cr, safeSide, s, slots[i].cx, slots[i].cy, 0.37, 0.22, slots[i].angle, input.items[i]);
      }
    }
    cairo_restore(cr);
  }

  // 4. Low front Liquid Glass pocket flap: lowered to ~60% from top when populated (classic height when empty).
  const double flapTop = input.totalItems > 0 ? 0.58 * s : 0.275 * s;
  const double flapH = 0.875 * s - flapTop;
  const double flapAlpha = input.totalItems > 0 ? 0.88 : 0.99;

  roundedRectPath(cr, 0.07 * s, flapTop, 0.86 * s, flapH, std::min(0.068 * s, flapH * 0.24));
  cairo_pattern_t* frontGrad = cairo_pattern_create_linear(0.0, flapTop, 0.0, 0.875 * s);
  cairo_pattern_add_color_stop_rgba(frontGrad, 0.0, 0.38, 0.85, 1.0, flapAlpha);
  cairo_pattern_add_color_stop_rgba(frontGrad, 0.55, 0.16, 0.66, 0.98, flapAlpha);
  cairo_pattern_add_color_stop_rgba(frontGrad, 1.0, 0.09, 0.50, 0.90, std::min(1.0, flapAlpha + 0.08));
  cairo_set_source(cr, frontGrad);
  cairo_fill_preserve(cr);
  cairo_pattern_destroy(frontGrad);

  // Subtle translucent glass rim stroke.
  cairo_set_source_rgba(cr, 0.90, 0.97, 1.0, 0.45);
  cairo_set_line_width(cr, std::max(0.8, 0.011 * s));
  cairo_stroke(cr);

  // Bright crisp specular sheen line along the top edge of the front flap.
  cairo_new_path(cr);
  cairo_move_to(cr, 0.14 * s, flapTop + 0.012 * s);
  cairo_line_to(cr, 0.86 * s, flapTop + 0.012 * s);
  cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.60);
  cairo_set_line_width(cr, std::max(0.8, 0.013 * s));
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_stroke(cr);

  // Subtle bottom crease matching McMojave-circle depth.
  cairo_new_path(cr);
  cairo_move_to(cr, 0.13 * s, 0.84 * s);
  cairo_line_to(cr, 0.87 * s, 0.84 * s);
  cairo_set_source_rgba(cr, 0.02, 0.22, 0.48, 0.20);
  cairo_set_line_width(cr, std::max(0.8, 0.013 * s));
  cairo_stroke(cr);

  return extractStraightRgba(surf.surface, safeSide);
}
