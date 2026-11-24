#include "gvn/codecs.h"
#include "gvn/saving.h"
#include "gvn/avif_save_preview.h"
#include <thread>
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
            settings.avif.quality = quality;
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
        settings.avif.level = 0;
        settings.avif.auto_threads = false;
        settings.avif.threads = 1;
        for (bool lossless : {false, true}) {
            for (bool keep : {false, true}) {
                settings.avif.lossless = lossless;
                settings.avif.preserve_alpha = keep;
                settings.avif.skip_patterns = true;
                const auto bytes = encode_for_save(original, 0, SaveFormat::Avif, settings);
                const auto saved = decode(bytes);
                if (!saved.metadata.prompt_source || saved.metadata.prompt_source->text != prompt->text)
                    throw std::runtime_error("AVIF mode lost generation text");
                for (size_t i = 0; i < pixels.size(); ++i) {
                    const auto expected = keep ? pixels[i] : over(pixels[i], Pixel{255, 255, 255, 255});
                    const auto actual = saved.frames.front().pixels[i];
                    if (actual.a != expected.a || (lossless && actual != expected))
                        throw std::runtime_error("AVIF transparency or lossless color changed");
                }
            }
        }
        const auto available = avif_available_threads();
        if (avif_thread_count(AvifSaveOptions{}) != std::min(64u, (available + 1) / 2) ||
            avif_thread_count(settings.avif) != 1)
            throw std::runtime_error("Unexpected AVIF thread allocation");
        AvifSavePreview preview(original, 0, original.metadata);
        preview.request(settings.avif);
        ++settings.avif.level;
        preview.request(settings.avif);
        auto size = preview.ready_size();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!size && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            size = preview.ready_size();
        }
        const auto bytes = preview.matching_bytes(original, 0, settings.avif, original.metadata);
        if (!size || !bytes || *size != bytes->size() || decode(*bytes).frames.front().pixels != pixels ||
            preview.matching_bytes(original, 1, settings.avif, original.metadata) ||
            preview.matching_bytes(original, 0, settings.avif, ImageMetadata{}))
            throw std::runtime_error("Preview source, metadata, pixels or size mismatch");
        preview.request(settings.avif);
        if (preview.matching_bytes(original, 0, settings.avif, original.metadata) != bytes)
            throw std::runtime_error("Completed AVIF was not retained");
        settings.avif.preserve_alpha = false;
        if (preview.matching_bytes(original, 0, settings.avif, original.metadata))
            throw std::runtime_error("Used stale alpha settings");
        preview.request(settings.avif);
        if (!preview.matching_bytes(original, 0, settings.avif, original.metadata))
            throw std::runtime_error("Pending AVIF not available for save");
        if (save_format(L"photo.AVIF") != SaveFormat::Avif ||
            std::wstring(default_save_extension(SaveFormat::Avif, false)) != L"avif")
            throw std::runtime_error("save dialog extension mismatch");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
