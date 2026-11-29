#pragma once
#include "saving.h"
#include <future>
#include <optional>

namespace gvn {
// One Save As session. Only the visible frame is snapshotted, on first demand.
class AvifSavePreview {
    using Task = std::packaged_task<std::vector<uint8_t>()>;
    const Image &source;
    size_t frame;
    ImageMetadata metadata;
    std::shared_ptr<const Image> snapshot;
    std::optional<AvifSaveOptions> recipe;
    std::shared_ptr<Task> task;
    std::future<std::vector<uint8_t>> result;
    std::vector<uint8_t> completed;

  public:
    AvifSavePreview(const Image &source, size_t frame, const ImageMetadata &metadata)
        : source(source), frame(frame), metadata(metadata) {}
    uint64_t original_bytes() const {
        return source.file_bytes;
    }
    void request(const AvifSaveOptions &options);
    void discard();
    std::optional<size_t> ready_size();
    const std::vector<uint8_t> *matching_bytes(const Image &image, size_t index,
                                               const AvifSaveOptions &options, const ImageMetadata &saved);
};
} // namespace gvn
