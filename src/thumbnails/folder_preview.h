#pragma once

#include "render/core/image_decoder.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace luciole {
  enum class FolderPreviewItemKind : std::uint8_t {
    Image,
    Video,
    Pdf,
    Word,
    Sheet,
    Slide,
    Code,
    Audio,
    Archive,
    Subfolder,
    Document,
  };

  struct FolderPreviewItem {
    FolderPreviewItemKind kind = FolderPreviewItemKind::Document;
    std::optional<LoadedImageFile> image;
  };

  struct FolderPreviewInput {
    std::vector<FolderPreviewItem> items; // up to 4 diverse representative items
    int subfolderCount = 0;
    int totalItems = 0;
  };

  // Composites a modern front-facing macOS Tahoe folder icon with a low (~60% open)
  // translucent Liquid Glass pocket showcasing up to 4 distinct file-type preview cards.
  // Returns straight (non-premultiplied) RGBA8 pixels sized `side x side`.
  LoadedImageFile renderFolderPreview(int side, const FolderPreviewInput& input);
} // namespace luciole
