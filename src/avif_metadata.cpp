#include "avif_codec.h"
#include "../third_party/picojson/picojson.h"

namespace gvn {
using Entry = bool (*)(void *, const char *, size_t, const char *, size_t);
extern "C" bool gvn_avif_prompt_entries(const uint8_t *, size_t, Entry, void *);

std::shared_ptr<const PromptSource> avif_prompt(const uint8_t *data, size_t size) {
    if (!size)
        return {};
    auto result = std::make_shared<PromptSource>();
    auto receive = [](void *ctx, const char *key, size_t n, const char *value, size_t m) noexcept {
        try {
            auto &source = *static_cast<PromptSource *>(ctx);
            source.text.emplace_back(std::string(key, n), std::string(value, m));
            source.byte_size += n + m;
            return true;
        } catch (...) {
            return false;
        }
    };
    if (!gvn_avif_prompt_entries(data, size, receive, result.get()))
        result->issue = "AVIFの生成情報を読み取れませんでした。";
    return result->text.empty() && result->issue.empty() ? nullptr : result;
}
std::string avif_generation_xmp(const std::shared_ptr<const PromptSource> &source) {
    if (!source)
        return {};
    if (!source->issue.empty() || source->byte_size > 2 * 1024 * 1024)
        throw std::runtime_error("Cannot preserve AVIF generation metadata");
    if (source->text.empty())
        return {};
    picojson::object fields, record;
    picojson::value original;
    for (const auto &[key, value] : source->text) {
        if (key == "ImageGen JSON")
            original = picojson::value(value);
        else if (!fields.emplace(key, picojson::value(value)).second)
            throw std::runtime_error("Duplicate AVIF generation metadata key");
    }
    record["text"] = picojson::value(fields);
    record["original_json"] = original;
    const auto json = picojson::value(record).serialize();
    if (json.size() > 2 * 1024 * 1024)
        throw std::runtime_error("AVIF generation metadata too large");
    std::string xml =
        R"(<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"><rdf:Description xmlns:aigle="https://github.com/amenohimo/Aigle/ns/generation/1.0/"><aigle:generation>)";
    for (const char c : json) {
        if (c == '&')
            xml += "&amp;";
        else if (c == '<')
            xml += "&lt;";
        else if (c == '>')
            xml += "&gt;";
        else
            xml += c;
    }
    xml += "</aigle:generation></rdf:Description></rdf:RDF></x:xmpmeta>";
    return xml;
}
} // namespace gvn
