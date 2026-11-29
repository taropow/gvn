#include "gvn/avif_save_preview.h"
#include "avif_codec.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace gvn {
namespace {
using Task = std::packaged_task<std::vector<uint8_t>()>;
// A codec call already in progress must finish. Keep only live requests behind it,
// even if the dialog is cancelled and immediately reopened.
class EncoderQueue {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::weak_ptr<Task>> pending;
    bool stopping{};
    std::thread worker{[this] { run(); }};
    void run() {
        for (;;) {
            std::shared_ptr<Task> next;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stopping || !pending.empty(); });
                if (stopping)
                    return;
                next = pending.front().lock();
                pending.pop_front();
            }
            if (next)
                (*next)();
        }
    }

  public:
    ~EncoderQueue() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_one();
        worker.join();
    }
    void add(const std::shared_ptr<Task> &task) {
        {
            std::lock_guard lock(mutex);
            std::erase_if(pending, [](const auto &entry) { return entry.expired(); });
            pending.emplace_back(task);
        }
        changed.notify_one();
    }
};
} // namespace
void AvifSavePreview::discard() {
    recipe.reset();
    task.reset();
    result = {};
    std::vector<uint8_t>().swap(completed);
}
void AvifSavePreview::request(const AvifSaveOptions &options) {
    if (recipe == options)
        return;
    discard();
    if (!snapshot) {
        auto still = std::make_shared<Image>();
        still->width = source.width;
        still->height = source.height;
        still->frames.emplace_back().pixels = source.frames.at(frame).pixels;
        still->metadata.prompt_source = metadata.prompt_source;
        snapshot = std::move(still);
    }
    static EncoderQueue queue;
    task = std::make_shared<Task>(
        [still = snapshot, options] { return encode_avif(*still, 0, options, nullptr); });
    result = task->get_future();
    queue.add(task);
    recipe = options;
}
std::optional<size_t> AvifSavePreview::ready_size() {
    if (!completed.empty())
        return completed.size();
    if (!result.valid() || result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return {};
    completed = result.get();
    return completed.size();
}
const std::vector<uint8_t> *AvifSavePreview::matching_bytes(const Image &image, size_t index,
                                                            const AvifSaveOptions &options,
                                                            const ImageMetadata &saved) {
    if (&source != &image || index != frame || recipe != options ||
        saved.prompt_source != metadata.prompt_source)
        return nullptr;
    if (completed.empty() && result.valid())
        completed = result.get();
    return completed.empty() ? nullptr : &completed;
}
} // namespace gvn
