#pragma once

#include "render/core/image_decoder.h"

#include <vector>

namespace luciole {
  struct FolderPreviewInput {
    std::vector<LoadedImageFile> previews;
    int subfolderCount = 0;
    int documentCount = 0;
    int totalItems = 0;
  };

  // Composites a 3D angled open folder icon with peeking thumbnails, mini documents,
  // and nested subfolder tabs behind a translucent Liquid Glass front flap.
  // Returns straight (non-premultiplied) RGBA8 pixels sized `side x side`.
  LoadedImageFile renderFolderPreview(int side, const FolderPreviewInput& input);
} // namespace luciole
