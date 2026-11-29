#include "avif_codec.h"
#include <avif/avif.h>
#include <algorithm>
#include <memory>
#include <bit>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace gvn {
namespace {
void check(avifResult result) {
    if (result != AVIF_RESULT_OK)
        throw std::runtime_error(avifResultToString(result));
}
avifRGBImage rgb(const avifImage *image, Pixel *pixels) {
    avifRGBImage result{};
    avifRGBImageSetDefaults(&result, image);
    result.depth = 8;
    result.format = AVIF_RGB_FORMAT_RGBA;
    result.rowBytes = image->width * sizeof(Pixel);
    result.pixels = reinterpret_cast<uint8_t *>(pixels);
    return result;
}
} // namespace
bool is_avif(std::span<const uint8_t> bytes) {
    const avifROData header{bytes.data(), bytes.size()};
    return avifPeekCompatibleFileType(&header) != AVIF_FALSE;
}
Image decode_avif(std::span<const uint8_t> bytes, size_t limit, const CancelCheck &cancel, unsigned threads) {
    std::unique_ptr<avifDecoder, decltype(&avifDecoderDestroy)> decoder(avifDecoderCreate(),
                                                                        avifDecoderDestroy);
    if (!decoder)
        throw std::bad_alloc();
    decoder->maxThreads = static_cast<int>(threads);
    decoder->imageSizeLimit =
        static_cast<uint32_t>(std::min<size_t>(limit / sizeof(Pixel), AVIF_DEFAULT_IMAGE_SIZE_LIMIT));
    if (!decoder->imageSizeLimit)
        throw std::runtime_error("AVIF exceeds image limit");
    check(avifDecoderSetIOMemory(decoder.get(), bytes.data(), bytes.size()));
    check(avifDecoderParse(decoder.get()));
    if (decoder->imageCount != 1 || decoder->imageSequenceTrackPresent)
        throw std::runtime_error("Animated AVIF is not supported");
    const auto &src = *decoder->image;
    const auto count = checked_pixels(src.width, src.height, 1, limit);
    check_cancelled(cancel);
    check(avifDecoderNextImage(decoder.get()));
    std::vector<Pixel> decoded(count);
    auto rgba = rgb(&src, decoded.data());
    check(avifImageYUVToRGB(&src, &rgba));
    check_cancelled(cancel);
    avifCropRect area{0, 0, src.width, src.height};
    if ((src.transformFlags & AVIF_TRANSFORM_CLAP) &&
        !avifCropRectFromCleanApertureBox(&area, &src.clap, src.width, src.height, nullptr))
        throw std::runtime_error("Invalid AVIF clean aperture");
    const unsigned angle = src.transformFlags & AVIF_TRANSFORM_IROT ? src.irot.angle : 0;
    const bool mirror = (src.transformFlags & AVIF_TRANSFORM_IMIR) != 0;
    Image image;
    image.width = angle % 2 ? area.height : area.width;
    image.height = angle % 2 ? area.width : area.height;
    auto &out = image.frames.emplace_back().pixels;
    if (!angle && !mirror && area.width == src.width && area.height == src.height) {
        out = std::move(decoded);
    } else {
        out.resize(checked_pixels(image.width, image.height, 1, limit));
        for (uint32_t y = 0; y < area.height; ++y) {
            check_cancelled(cancel);
            for (uint32_t x = 0; x < area.width; ++x) {
                uint32_t dx = x, dy = y;
                switch (angle) {
                case 1:
                    dx = y;
                    dy = area.width - 1 - x;
                    break;
                case 2:
                    dx = area.width - 1 - x;
                    dy = area.height - 1 - y;
                    break;
                case 3:
                    dx = area.height - 1 - y;
                    dy = x;
                    break;
                }
                if (mirror) {
                    if (src.imir.axis == 0)
                        dy = image.height - 1 - dy;
                    else
                        dx = image.width - 1 - dx;
                }
                out[size_t(dy) * image.width + dx] = decoded[size_t(y + area.y) * src.width + x + area.x];
            }
        }
    }
    image.format = L"AVIF";
    image.metadata.original_width = image.width;
    image.metadata.original_height = image.height;
    image.metadata.original_bpp = src.depth * (src.alphaPlane ? 4 : 3);
    image.metadata.source_format = image.format;
    image.metadata.source_bytes = bytes.size();
    image.metadata.prompt_source = avif_prompt(src.xmp.data, src.xmp.size);
    return image;
}
unsigned avif_available_threads() {
    DWORD_PTR process{}, system{};
    // Respect a restricted process affinity mask. On multi-group machines the
    // system count can exceed one group when the process is not restricted.
    const auto total = std::max<DWORD>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && process && process != system)
        return static_cast<unsigned>(std::popcount(process));
    return total;
}
unsigned avif_thread_count(const AvifSaveOptions &options) {
    const auto logical = avif_available_threads();
    return std::clamp(options.auto_threads ? (logical + 1) / 2 : options.threads, 1u, std::min(64u, logical));
}
std::vector<uint8_t> encode_avif(const Image &image, size_t frame, const AvifSaveOptions &options,
                                 const ImageMetadata *metadata) {
    if (frame >= image.frames.size() || options.quality > 100 || options.level > 10 ||
        image.frames[frame].pixels.size() != checked_image_pixels(image.width, image.height))
        throw std::invalid_argument("Invalid AVIF frame or quality");
    std::unique_ptr<avifImage, decltype(&avifImageDestroy)> dst(
        avifImageCreate(image.width, image.height, 8, AVIF_PIXEL_FORMAT_YUV444), avifImageDestroy);
    std::unique_ptr<avifEncoder, decltype(&avifEncoderDestroy)> encoder(avifEncoderCreate(),
                                                                        avifEncoderDestroy);
    if (!dst || !encoder)
        throw std::bad_alloc();
    dst->matrixCoefficients =
        options.lossless ? AVIF_MATRIX_COEFFICIENTS_IDENTITY : AVIF_MATRIX_COEFFICIENTS_BT601;
    dst->yuvRange = AVIF_RANGE_FULL;
    dst->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB;
    dst->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
    const auto xmp = avif_generation_xmp((metadata ? *metadata : image.metadata).prompt_source);
    if (!xmp.empty())
        check(avifImageSetMetadataXMP(dst.get(), reinterpret_cast<const uint8_t *>(xmp.data()), xmp.size()));
    const auto &pixels = image.frames[frame].pixels;
    std::vector<Pixel> opaque;
    if (!options.preserve_alpha) {
        opaque.reserve(pixels.size());
        for (const auto pixel : pixels)
            opaque.push_back(over(pixel, Pixel{255, 255, 255, 255}));
    }
    const auto &input = options.preserve_alpha ? pixels : opaque;
    auto rgba = rgb(dst.get(), const_cast<Pixel *>(input.data()));
    rgba.ignoreAlpha = !options.preserve_alpha;
    check(avifImageRGBToYUV(dst.get(), &rgba));
    encoder->maxThreads = static_cast<int>(avif_thread_count(options));
    encoder->speed = 10 - static_cast<int>(options.level);
    encoder->autoTiling = AVIF_FALSE;
    if (options.skip_patterns && !options.lossless)
        check(avifEncoderSetCodecSpecificOption(encoder.get(), "enable-intrabc", "0"));
    encoder->quality = options.lossless ? AVIF_QUALITY_LOSSLESS : static_cast<int>(options.quality);
    encoder->qualityAlpha = 100;
    avifRWData data = AVIF_DATA_EMPTY;
    std::unique_ptr<avifRWData, decltype(&avifRWDataFree)> allocation(&data, avifRWDataFree);
    check(avifEncoderWrite(encoder.get(), dst.get(), &data));
    if (!data.size || data.size > 512ull * 1024 * 1024)
        throw std::runtime_error("Invalid AVIF output size");
    if (options.lossless) {
        auto restored =
            decode_avif({data.data, data.size}, input.size() * sizeof(Pixel), {}, encoder->maxThreads);
        if (restored.frames.front().pixels != input)
            throw std::runtime_error("Lossless AVIF pixel verification failed");
    }
    return {data.data, data.data + data.size};
}
} // namespace gvn
