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

  // Converts straight RGBA8 pixels to a Cairo ARGB32 surface (native-endian premultiplied BGRA on LE).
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

  // Converts a Cairo ARGB32 surface back to straight RGBA8 pixels.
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

  // Modern front-facing macOS back folder silhouette with a smooth top-left tab.
  void folderBackPath(cairo_t* cr, double s) {
    const double xL = 0.08 * s;
    const double xR = 0.92 * s;
    const double yTopTab = 0.14 * s;
    const double yTopBody = 0.22 * s;
    const double yBot = 0.87 * s;
    const double r = 0.072 * s;
    const double rTab = 0.050 * s;
    const double tabEnd = 0.40 * s;
    const double shoulderEnd = 0.47 * s;

    cairo_new_path(cr);
    cairo_move_to(cr, xL, yTopTab + rTab);
    cairo_arc(cr, xL + rTab, yTopTab + rTab, rTab, M_PI, 3.0 * M_PI / 2.0);
    cairo_line_to(cr, tabEnd - rTab * 0.4, yTopTab);
    cairo_curve_to(cr, tabEnd + 0.02 * s, yTopTab, shoulderEnd - 0.02 * s, yTopBody, shoulderEnd, yTopBody);
    cairo_line_to(cr, xR - r, yTopBody);
    cairo_arc(cr, xR - r, yTopBody + r, r, -M_PI / 2.0, 0.0);
    cairo_line_to(cr, xR, yBot - r);
    cairo_arc(cr, xR - r, yBot - r, r, 0.0, M_PI / 2.0);
    cairo_line_to(cr, xL + r, yBot);
    cairo_arc(cr, xL + r, yBot - r, r, M_PI / 2.0, M_PI);
    cairo_close_path(cr);
  }

  // Draws a peeking modern card (real image thumbnail or minimalist document sheet) rotated slightly.
  void drawPeekingCard(
      cairo_t* cr, double s, double cx, double cy, double cw, double ch, double angleDeg,
      const LoadedImageFile* image, int docVariant
  ) {
    cairo_save(cr);
    cairo_translate(cr, cx * s, cy * s);
    cairo_rotate(cr, angleDeg * M_PI / 180.0);

    const double w = cw * s;
    const double h = ch * s;
    const double x = -w * 0.5;
    const double y = -h * 0.5;
    const double r = 0.042 * s;

    // Soft card drop shadow.
    roundedRectPath(cr, x, y + 0.014 * s, w, h, r);
    cairo_set_source_rgba(cr, 0.0, 0.08, 0.24, 0.26);
    cairo_fill(cr);

    // Clean white card body + subtle border.
    roundedRectPath(cr, x, y, w, h, r);
    cairo_set_source_rgba(cr, 0.98, 0.99, 1.0, 0.98);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.72, 0.84, 0.96, 0.75);
    cairo_set_line_width(cr, std::max(1.0, 0.010 * s));
    cairo_stroke(cr);

    const double pad = 0.022 * s;
    const double ix = x + pad;
    const double iy = y + pad;
    const double iw = w - pad * 2.0;
    const double ih = h - pad * 2.0;

    if (image != nullptr) {
      SurfaceGuard imgSurf{makePremultipliedSurface(*image)};
      if (imgSurf.surface != nullptr) {
        cairo_save(cr);
        roundedRectPath(cr, ix, iy, iw, ih, std::max(1.0, r - pad * 0.6));
        cairo_clip(cr);
        const double sx = iw / static_cast<double>(image->width);
        const double sy = ih / static_cast<double>(image->height);
        const double cover = std::max(sx, sy);
        const double drawW = static_cast<double>(image->width) * cover;
        const double drawH = static_cast<double>(image->height) * cover;
        cairo_translate(cr, ix + (iw - drawW) * 0.5, iy + (ih - drawH) * 0.5);
        cairo_scale(cr, cover, cover);
        cairo_set_source_surface(cr, imgSurf.surface, 0.0, 0.0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
        cairo_paint(cr);
        cairo_restore(cr);
      }
    } else {
      // Minimalist modern document preview card.
      roundedRectPath(cr, ix, iy, iw, ih * 0.24, std::max(1.0, r * 0.4));
      if (docVariant % 2 == 0) {
        cairo_set_source_rgba(cr, 0.20, 0.64, 1.0, 0.90);
      } else {
        cairo_set_source_rgba(cr, 0.36, 0.74, 1.0, 0.85);
      }
      cairo_fill(cr);

      cairo_set_source_rgba(cr, 0.52, 0.60, 0.72, 0.55);
      const double lh = std::max(1.2, 0.022 * s);
      for (int i = 0; i < 4; ++i) {
        const double ly = iy + ih * 0.34 + i * (lh * 2.4);
        const double lw = iw * (i == 3 ? 0.50 : (i % 2 == 0 ? 0.84 : 0.68));
        roundedRectPath(cr, ix + iw * 0.06, ly, lw, lh, lh * 0.5);
        cairo_fill(cr);
      }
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

  // Clear transparent background.
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

  // 1. Subtle modern contact shadow directly beneath the base.
  cairo_save(cr);
  cairo_translate(cr, 0.50 * s, 0.885 * s);
  cairo_scale(cr, 0.40 * s, 0.045 * s);
  cairo_pattern_t* shadow = cairo_pattern_create_radial(0.0, 0.0, 0.05, 0.0, 0.0, 1.0);
  cairo_pattern_add_color_stop_rgba(shadow, 0.0, 0.0, 0.05, 0.16, 0.36);
  cairo_pattern_add_color_stop_rgba(shadow, 1.0, 0.0, 0.05, 0.16, 0.0);
  cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * M_PI);
  cairo_set_source(cr, shadow);
  cairo_fill(cr);
  cairo_pattern_destroy(shadow);
  cairo_restore(cr);

  // 2. Back plate matching McMojave-circle / macOS Tahoe sky-blue palette.
  folderBackPath(cr, s);
  cairo_pattern_t* backGrad = cairo_pattern_create_linear(0.0, 0.14 * s, 0.0, 0.87 * s);
  cairo_pattern_add_color_stop_rgba(backGrad, 0.0, 0.16, 0.63, 0.98, 1.0);
  cairo_pattern_add_color_stop_rgba(backGrad, 1.0, 0.06, 0.42, 0.84, 1.0);
  cairo_set_source(cr, backGrad);
  cairo_fill_preserve(cr);
  cairo_pattern_destroy(backGrad);
  cairo_set_source_rgba(cr, 0.62, 0.86, 1.0, 0.38);
  cairo_set_line_width(cr, std::max(0.8, 0.010 * s));
  cairo_stroke(cr);

  // 3. Peeking modern content cards tucked inside the top opening.
  if (input.totalItems > 0) {
    cairo_save(cr);
    // Clip cleanly so cards never protrude past the bottom or sides of the folder.
    cairo_rectangle(cr, 0.0, 0.0, s, 0.86 * s);
    cairo_clip(cr);

    // Optional soft cyan inner subfolder sheet peeking behind cards when subfolders exist.
    if (input.subfolderCount > 0) {
      roundedRectPath(cr, 0.16 * s, 0.23 * s, 0.68 * s, 0.38 * s, 0.045 * s);
      cairo_pattern_t* subGrad = cairo_pattern_create_linear(0.0, 0.23 * s, 0.0, 0.56 * s);
      cairo_pattern_add_color_stop_rgba(subGrad, 0.0, 0.55, 0.89, 1.0, 0.95);
      cairo_pattern_add_color_stop_rgba(subGrad, 1.0, 0.28, 0.72, 0.98, 0.95);
      cairo_set_source(cr, subGrad);
      cairo_fill_preserve(cr);
      cairo_pattern_destroy(subGrad);
      cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.45);
      cairo_set_line_width(cr, std::max(0.8, 0.008 * s));
      cairo_stroke(cr);
    }

    if (input.previews.size() >= 2) {
      drawPeekingCard(cr, s, 0.61, 0.41, 0.42, 0.40, 5.5, &input.previews[1], 1);
      drawPeekingCard(cr, s, 0.39, 0.43, 0.44, 0.42, -4.5, &input.previews[0], 0);
    } else if (input.previews.size() == 1) {
      drawPeekingCard(cr, s, 0.50, 0.42, 0.52, 0.42, -2.0, &input.previews[0], 0);
    } else if (input.documentCount >= 2) {
      drawPeekingCard(cr, s, 0.60, 0.42, 0.40, 0.39, 5.0, nullptr, 1);
      drawPeekingCard(cr, s, 0.39, 0.44, 0.42, 0.40, -4.0, nullptr, 0);
    } else if (input.documentCount == 1) {
      drawPeekingCard(cr, s, 0.50, 0.43, 0.48, 0.40, -2.0, nullptr, 0);
    }

    cairo_restore(cr);
  }

  // 4. Front folder flap (modern flat rounded macOS Tahoe sky-blue with top glass highlight).
  const double flapTop = input.totalItems > 0 ? 0.345 * s : 0.275 * s;
  const double flapH = 0.87 * s - flapTop;
  const double flapAlpha = input.totalItems > 0 ? 0.90 : 0.99;

  roundedRectPath(cr, 0.08 * s, flapTop, 0.84 * s, flapH, 0.068 * s);
  cairo_pattern_t* frontGrad = cairo_pattern_create_linear(0.0, flapTop, 0.0, 0.87 * s);
  cairo_pattern_add_color_stop_rgba(frontGrad, 0.0, 0.38, 0.85, 1.0, flapAlpha);
  cairo_pattern_add_color_stop_rgba(frontGrad, 0.55, 0.17, 0.67, 0.98, flapAlpha);
  cairo_pattern_add_color_stop_rgba(frontGrad, 1.0, 0.10, 0.53, 0.92, flapAlpha + 0.05 > 1.0 ? 1.0 : flapAlpha + 0.05);
  cairo_set_source(cr, frontGrad);
  cairo_fill_preserve(cr);
  cairo_pattern_destroy(frontGrad);

  // Subtle translucent specular edge around the flap.
  cairo_set_source_rgba(cr, 0.88, 0.97, 1.0, 0.42);
  cairo_set_line_width(cr, std::max(0.8, 0.011 * s));
  cairo_stroke(cr);

  // Bright crisp specular sheen line along the top lip of the front flap.
  cairo_new_path(cr);
  cairo_move_to(cr, 0.15 * s, flapTop + 0.012 * s);
  cairo_line_to(cr, 0.85 * s, flapTop + 0.012 * s);
  cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.52);
  cairo_set_line_width(cr, std::max(0.8, 0.012 * s));
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_stroke(cr);

  // Subtle bottom crease matching McMojave-circle folder depth.
  cairo_new_path(cr);
  cairo_move_to(cr, 0.13 * s, 0.835 * s);
  cairo_line_to(cr, 0.87 * s, 0.835 * s);
  cairo_set_source_rgba(cr, 0.02, 0.22, 0.48, 0.20);
  cairo_set_line_width(cr, std::max(0.8, 0.014 * s));
  cairo_stroke(cr);

  return extractStraightRgba(surf.surface, safeSide);
}
