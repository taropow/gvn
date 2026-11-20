#pragma once
#include "cancellation.h"
#include "resample.h"
#include <optional>

struct GvnSvgTree;

namespace gvn {
struct SvgDocument {
    std::shared_ptr<const GvnSvgTree> tree;
    size_t input_bytes{};
};

Image decode_svg(std::span<const uint8_t>, size_t limit, const CancelCheck &cancel);
std::optional<DisplayTile> render_svg_tile(const Image &, const View &, uint32_t bitmap_limit);
} // namespace gvn
