#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <stdexcept>

namespace gvn::detail {
using SettingsSections = std::map<std::wstring, std::map<std::wstring, std::wstring>>;
struct SettingsPersistence {
    std::filesystem::path path;
    SettingsSections local;
    bool saved{};
};

// Cover the complete read/merge/write, including concurrent processes. A named
// Windows mutex is recursive, so a save can read the latest settings under it.
class SettingsFileLock {
    HANDLE mutex{};
  public:
    const std::filesystem::path path;
    explicit SettingsFileLock(const std::filesystem::path &source)
        : path(std::filesystem::absolute(source).lexically_normal().make_preferred()) {
        auto identity = path.wstring();
        CharUpperBuffW(identity.data(), static_cast<DWORD>(identity.size()));
        uint64_t hash = 14695981039346656037ull;
        for (const auto character : identity)
            hash = (hash ^ static_cast<uint16_t>(character)) * 1099511628211ull;
        const auto name = L"Local\\GVN.Settings." + std::to_wstring(hash);
        mutex = CreateMutexW(nullptr, FALSE, name.c_str());
        if (!mutex) throw std::runtime_error("Cannot lock settings");
        const auto result = WaitForSingleObject(mutex, 30000);
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) {
            CloseHandle(mutex); mutex = nullptr;
            throw std::runtime_error("Cannot acquire settings lock");
        }
    }
    ~SettingsFileLock() { ReleaseMutex(mutex); CloseHandle(mutex); }
    SettingsFileLock(const SettingsFileLock &) = delete;
    SettingsFileLock &operator=(const SettingsFileLock &) = delete;
};

inline bool same_settings_path(const std::filesystem::path &a, const std::filesystem::path &b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

inline SettingsSections merge_settings(const SettingsSections &local, const SettingsSections &before,
                                      const SettingsSections &latest) {
    auto merged = local;
    for (auto &[section, values] : merged) {
        const auto old = before.find(section), disk = latest.find(section);
        if (old == before.end() || disk == latest.end()) continue;
        if (values == old->second) {
            values = disk->second;
            continue;
        }
        // Keep row counts and global shortcut uniqueness valid. Empty lists are
        // explicit removals, not a request to resurrect the old rows.
        if (section == L"History" || section == L"MouseBindings" || section == L"ContextMenu" ||
            section == L"KeyBindings")
            continue;
        for (auto &[key, value] : values) {
            const auto initial = old->second.find(key), current = disk->second.find(key);
            if (initial != old->second.end() && current != disk->second.end() && value == initial->second)
                value = current->second;
        }
    }
    return merged;
}
} // namespace gvn::detail
