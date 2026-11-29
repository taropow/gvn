#include "imagegen_metadata.h"
#include "gvn/prompt_metadata.h"

extern "C" void gvn_gif_prompt(const uint8_t *, size_t, gvn::ReceiveImageGen, void *);

namespace gvn {
void receive_imagegen_prompt(void *context, ImageGenStatus status, const char *raw, size_t raw_size,
                             const char *prompt, size_t prompt_size) noexcept {
    try {
        auto source = std::make_shared<PromptSource>();
        if (status == ImageGenStatus::Valid)
            source->text.emplace_back("ImageGen Prompt", std::string(prompt, prompt_size));
        if (raw_size)
            source->text.emplace_back("ImageGen JSON", std::string(raw, raw_size));
        switch (status) {
        case ImageGenStatus::Valid: break;
        case ImageGenStatus::Duplicate: source->issue = "ImageGenのレコードが重複しています。"; break;
        case ImageGenStatus::TooLarge: source->issue = "ImageGenのレコードが1 MiBを超えています。"; break;
        case ImageGenStatus::Invalid: source->issue = "ImageGenの生成レコードが不正です。"; break;
        case ImageGenStatus::Unsupported: source->issue = "未対応のImageGenレコード版です。"; break;
        case ImageGenStatus::Dtd: source->issue = "DTDを含むSVGの埋込情報は読み込みません。"; break;
        }
        source->byte_size = source->issue.size();
        for (const auto &[key, value] : source->text)
            source->byte_size += key.size() + value.size();
        *static_cast<std::shared_ptr<const PromptSource> *>(context) = std::move(source);
    } catch (...) {
        // Optional metadata must never unwind across the Rust callback.
    }
}

std::shared_ptr<const PromptSource> read_gif_prompt_source(std::span<const uint8_t> bytes) {
    std::shared_ptr<const PromptSource> result;
    gvn_gif_prompt(bytes.data(), bytes.size(), receive_imagegen_prompt, &result);
    return result;
}
}
