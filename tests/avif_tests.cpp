#include "gvn/codecs.h"
#include "gvn/saving.h"
#include <chrono>
#include <iostream>

using namespace gvn;
int wmain(int argc, wchar_t **argv) {
    try {
        if (argc == 4) {
            const auto input = load_image(argv[1]);
            const auto start = std::chrono::steady_clock::now();
            save_image(input, 0, argv[2], SaveOptions{}, true);
            const auto written = std::chrono::steady_clock::now();
            const auto reopened = load_image(argv[2]);
            const auto read = std::chrono::steady_clock::now();
            save_image(reopened, 0, argv[3], SaveOptions{}, true);
            if (reopened.width != input.width || reopened.height != input.height)
                throw std::runtime_error("round-trip dimension mismatch");
            std::cout << "encode_ms=" << std::chrono::duration<double, std::milli>(written - start).count()
                      << " decode_ms=" << std::chrono::duration<double, std::milli>(read - written).count()
                      << "\n";
            return 0;
        }
        Image original;
        original.width = 35;
        original.height = 17;
        auto &pixels = original.frames.emplace_back().pixels;
        for (unsigned y = 0; y < original.height; ++y)
            for (unsigned x = 0; x < original.width; ++x)
                pixels.push_back(
                    {uint8_t(x * 5), uint8_t(y * 10), uint8_t(x + y), uint8_t((x + 7 * y) % 256)});
        SaveOptions settings;
        auto prompt = std::make_shared<PromptSource>();
        prompt->text.emplace_back("parameters", "夕景 <薄い雲> & 光\nSteps: 20");
        prompt->byte_size = prompt->text[0].first.size() + prompt->text[0].second.size();
        original.metadata.prompt_source = prompt;
        for (const auto quality : {40u, 85u, 100u}) {
            settings.avif_quality = quality;
            const auto bytes = encode_for_save(original, 0, SaveFormat::Avif, settings);
            const auto img = decode(bytes);
            if (img.width != original.width || img.height != original.height || img.format != L"AVIF")
                throw std::runtime_error("format or dimensions changed");
            if (!img.metadata.prompt_source || img.metadata.prompt_source->text != prompt->text)
                throw std::runtime_error("AVIF generation text changed");
            for (size_t i = 0; i < pixels.size(); ++i)
                if (img.frames[0].pixels[i].a != pixels[i].a)
                    throw std::runtime_error("alpha changed");
            bool rejected = false;
            try {
                (void)decode(std::span(bytes).first(20), L"broken.avif");
            } catch (const std::exception &) {
                rejected = true;
            }
            if (!rejected)
                throw std::runtime_error("truncation accepted");
            rejected = false;
            try {
                (void)decode(bytes, L"limit.avif", 64);
            } catch (const std::exception &) {
                rejected = true;
            }
            if (!rejected)
                throw std::runtime_error("image limit ignored");
        }
        if (save_format(L"photo.AVIF") != SaveFormat::Avif ||
            std::wstring(default_save_extension(SaveFormat::Avif, false)) != L"avif")
            throw std::runtime_error("save dialog extension mismatch");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
