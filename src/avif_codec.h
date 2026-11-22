#pragma once
#include "gvn/codecs.h"
namespace gvn {
std::shared_ptr<const PromptSource> avif_prompt(const uint8_t *data, size_t size);
std::string avif_generation_xmp(const std::shared_ptr<const PromptSource> &source);
bool is_avif(std::span<const uint8_t> bytes);
Image decode_avif(std::span<const uint8_t> bytes, size_t limit, const CancelCheck &cancel);
std::vector<uint8_t> encode_avif(const Image &image, size_t frame, unsigned quality,
                                 const ImageMetadata *metadata);
} // namespace gvn
