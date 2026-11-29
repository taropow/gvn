#include "gvn/svg.h"
#include "imagegen_metadata.h"
#include <cmath>

extern "C" {
GvnSvgTree *gvn_svg_parse(const uint8_t *, size_t, float *, float *, gvn::ReceiveImageGen, void *);
void gvn_svg_free(GvnSvgTree *);
bool gvn_svg_render(const GvnSvgTree *, uint8_t *, uint32_t, uint32_t,
                    float, float, float, float, float, float);
}

namespace gvn {
Image decode_svg(std::span<const uint8_t> bytes, size_t limit, const CancelCheck &cancel) {
    float svg_width{}, svg_height{};
    Image image;
    std::shared_ptr<const GvnSvgTree> tree(
        gvn_svg_parse(bytes.data(), bytes.size(), &svg_width, &svg_height,
                      receive_imagegen_prompt, &image.metadata.prompt_source), gvn_svg_free);
    if (!tree)
        throw std::runtime_error("Invalid SVG document");
    check_cancelled(cancel);
    const auto width = std::ceil(double(svg_width)), height = std::ceil(double(svg_height));
    if (width > UINT32_MAX || height > UINT32_MAX)
        throw std::runtime_error("SVG dimensions exceed image limit");
    image.width = static_cast<uint32_t>(width);
    image.height = static_cast<uint32_t>(height);
    image.format = L"SVG";
    auto &pixels = image.frames.emplace_back().pixels;
    pixels.resize(checked_pixels(image.width, image.height, 1, limit));
    if (!gvn_svg_render(tree.get(), reinterpret_cast<uint8_t *>(pixels.data()), image.width, image.height,
                        1, 0, 0, 1, 0, 0))
        throw std::runtime_error("SVG could not be rendered");
    check_cancelled(cancel);
    for (auto &pixel : pixels) {
        if (pixel.a > 0 && pixel.a < 255) {
            const auto straight = [alpha = unsigned(pixel.a)](uint8_t channel) {
                return static_cast<uint8_t>((unsigned(channel) * 255 + alpha / 2) / alpha);
            };
            pixel.r = straight(pixel.r);
            pixel.g = straight(pixel.g);
            pixel.b = straight(pixel.b);
        }
    }
    image.metadata.original_width = image.width;
    image.metadata.original_height = image.height;
    image.metadata.source_format = image.format;
    image.metadata.source_bytes = bytes.size();
    image.svg = std::make_shared<SvgDocument>(SvgDocument{std::move(tree), bytes.size()});
    return image;
}

std::optional<DisplayTile> render_svg_tile(const Image &image, const View &view, uint32_t bitmap_limit) {
    const bool actual = std::abs(view.scale - 1) < 1e-9;
    const double left = actual ? std::floor(view.left()) : view.left();
    const double top = actual ? std::floor(view.top()) : view.top();
    const double x = std::floor(std::max(0., left));
    const double y = std::floor(std::max(0., top));
    const double right = std::ceil(std::min(view.width, left + image.width * view.scale));
    const double bottom = std::ceil(std::min(view.height, top + image.height * view.scale));
    if (x >= right || y >= bottom)
        return DisplayTile{};
    const double width = right - x, height = bottom - y;
    if (width > bitmap_limit || height > bitmap_limit || width * height > kDecodeLimit / sizeof(Pixel))
        return std::nullopt;
    DisplayTile tile;
    tile.width = static_cast<uint32_t>(width);
    tile.height = static_cast<uint32_t>(height);
    tile.left = x;
    tile.top = y;
    tile.right = right;
    tile.bottom = bottom;
    tile.bgra.resize(size_t(tile.width) * tile.height * sizeof(Pixel));
    const float scale = static_cast<float>(view.scale);
    const auto quarters = image.svg_quarters;
    const float sx = quarters % 2 ? 0 : quarters == 0 ? scale : -scale;
    const float ky = quarters % 2 ? quarters == 1 ? scale : -scale : 0;
    const float tx = static_cast<float>(left - x + (quarters == 1 || quarters == 2 ? image.width * view.scale : 0));
    const float ty = static_cast<float>(top - y + (quarters >= 2 ? image.height * view.scale : 0));
    if (!gvn_svg_render(image.svg->tree.get(), tile.bgra.data(), tile.width, tile.height, sx, ky, -ky, sx, tx, ty))
        return std::nullopt;
    for (size_t i = 0; i < tile.bgra.size(); i += sizeof(Pixel))
        std::swap(tile.bgra[i], tile.bgra[i + 2]);
    return tile;
}
} // namespace gvn
