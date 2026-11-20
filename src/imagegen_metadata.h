#pragma once
#include "gvn/core.h"

namespace gvn {
enum class ImageGenStatus : uint32_t { Valid, Duplicate, TooLarge, Invalid, Unsupported, Dtd };
using ReceiveImageGen = void (*)(void *, ImageGenStatus, const char *, size_t, const char *, size_t);

void receive_imagegen_prompt(void *, ImageGenStatus, const char *, size_t, const char *, size_t) noexcept;
}
