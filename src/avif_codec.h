#pragma once
#include "gvn/codecs.h"
#include "gvn/saving.h"
namespace gvn {
std::shared_ptr<const PromptSource> avif_prompt(const uint8_t *data, size_t size);
std::string avif_generation_xmp(const std::shared_ptr<const PromptSource> &source);
bool is_avif(std::span<const uint8_t> bytes);
Image decode_avif(std::span<const uint8_t> bytes, size_t limit, const CancelCheck &cancel, unsigned threads = 4);
std::vector<uint8_t> encode_avif(const Image &image, size_t frame, const AvifSaveOptions &options,
                                 const ImageMetadata *metadata);
} // namespace gvn
