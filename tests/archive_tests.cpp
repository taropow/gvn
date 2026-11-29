#include "gvn/archive.h"
#include "test.h"
using namespace gvn;
const auto fixtures = std::filesystem::path(GVN_FIXTURES);
TEST(zip_entries_and_pixels) {
    Archive archive(read_file(fixtures / L"images.zip"));
    const auto entries = archive.entries();
    CHECK(entries.size() == 3);
    CHECK(entries[0].name == L"画像/2.png");
    CHECK(archive.read(entries[0].index).frames[0].pixels ==
          load_image(fixtures / L"alpha.png").frames[0].pixels);
    CHECK(archive.read(entries[1].index).width == 3);
    CHECK(archive.read(entries[2].index).height == 2);
    THROWS(archive.read(999));
    THROWS(archive.read(2));
}
TEST(zip_file_reader_matches_memory_and_respects_source_limits) {
    const auto path = fixtures / L"images.zip";
    Archive file(path), memory(read_file(path));
    const auto entries = file.entries();
    const auto expected = memory.entries();
    CHECK(!entries.empty() && entries.size() == expected.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto &entry = entries[i];
        CHECK(entry.name == expected[i].name && entry.index == expected[i].index);
        CHECK(entry.bytes == expected[i].bytes && entry.time == expected[i].time);
        const auto actual = file.read(entry.index);
        const auto reference = memory.read(entry.index);
        CHECK(actual.width == reference.width && actual.height == reference.height);
        CHECK(actual.frames.size() == reference.frames.size());
        for (size_t frame = 0; frame < actual.frames.size(); ++frame)
            CHECK(actual.frames[frame].pixels == reference.frames[frame].pixels);
        CHECK(actual.file_bytes == reference.file_bytes);
        CHECK(actual.metadata.source_format == reference.metadata.source_format);
        CHECK(actual.metadata.original_bpp == reference.metadata.original_bpp);
        CHECK(actual.metadata.original_color_type == reference.metadata.original_color_type);
        CHECK(actual.metadata.dpi_x == reference.metadata.dpi_x && actual.metadata.dpi_y == reference.metadata.dpi_y);
    }
    CHECK(file.entries([] { return true; }).empty());
    unsigned cancellation_checks{};
    bool cancelled{};
    try {
        file.read(entries[0].index, {}, kDecodeLimit, kSourceLimit, [&] { return ++cancellation_checks >= 2; });
    } catch (const OperationCancelled &) {
        cancelled = true;
    }
    CHECK(cancelled);
    THROWS(file.read(entries[0].index, {}, kDecodeLimit, std::filesystem::file_size(path) - 1));
}

TEST(zip_source_and_corruption) {
    auto path = fixtures / L"images.zip";
    const std::filesystem::path virtual_path(path.wstring() + L"|0");
    CHECK(source_file(virtual_path) == path);
    CHECK(load_source(virtual_path).width == 3);
    THROWS(load_source(path.wstring() + L"|invalid"));
    THROWS(Archive(std::vector<uint8_t>{1, 2, 3}).entries());
    auto bytes = read_file(path);
    bytes.resize(30);
    THROWS(Archive(bytes).entries());
}
int main() {
    return run_tests();
}
