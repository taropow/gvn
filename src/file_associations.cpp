#include "gvn/file_associations.h"
#include "gvn/core.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <cstring>
#include <optional>
#include <string_view>

namespace gvn {
namespace {
constexpr wchar_t capabilities[] = L"Software\\GVN\\Associations\\Capabilities";
constexpr wchar_t file_types[] = L"Software\\GVN\\Associations\\Capabilities\\FileAssociations";
constexpr wchar_t registered_apps[] = L"Software\\RegisteredApplications";
constexpr wchar_t classes[] = L"Software\\Classes\\";
constexpr auto extensions = [] {
    std::array<const wchar_t *, supported_image_extensions.size() + 1> list{};
    std::ranges::copy(supported_image_extensions, list.begin());
    list.back() = L".zip";
    return list;
}();

struct RegistryError { LSTATUS code; };

bool missing(LSTATUS status) {
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
}

struct Value {
    DWORD type{};
    std::vector<BYTE> data;
    bool operator==(const Value &) const = default;
};

Value string_value(const std::wstring &text) {
    Value value{REG_SZ, std::vector<BYTE>((text.size() + 1) * sizeof(wchar_t))};
    std::memcpy(value.data.data(), text.c_str(), value.data.size());
    return value;
}

struct RegistryKey {
    HKEY handle{};
    ~RegistryKey() { if (handle) RegCloseKey(handle); }
};

std::optional<Value> read_value(HKEY user, const std::wstring &key, const wchar_t *name) {
    RegistryKey opened;
    auto status = RegOpenKeyExW(user, key.c_str(), 0, KEY_QUERY_VALUE, &opened.handle);
    if (missing(status))
        return {};
    if (status != ERROR_SUCCESS)
        throw RegistryError{status};
    Value value;
    DWORD size{};
    status = RegQueryValueExW(opened.handle, name, nullptr, &value.type, nullptr, &size);
    if (missing(status))
        return {};
    if (status != ERROR_SUCCESS)
        throw RegistryError{status};
    value.data.resize(size);
    status = RegQueryValueExW(opened.handle, name, nullptr, &value.type, value.data.data(), &size);
    if (status != ERROR_SUCCESS || size > value.data.size())
        throw RegistryError{status != ERROR_SUCCESS ? status : ERROR_MORE_DATA};
    value.data.resize(size);
    return value;
}

LSTATUS set_value(HKEY user, const std::wstring &key, const wchar_t *name, const std::optional<Value> &value) {
    RegistryKey opened;
    if (!value) {
        const auto status = RegOpenKeyExW(user, key.c_str(), 0, KEY_SET_VALUE, &opened.handle);
        if (status != ERROR_SUCCESS)
            return missing(status) ? ERROR_SUCCESS : status;
        const auto removed = RegDeleteValueW(opened.handle, name);
        return missing(removed) ? ERROR_SUCCESS : removed;
    }
    const auto status = RegCreateKeyExW(user, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                                        &opened.handle, nullptr);
    if (status != ERROR_SUCCESS)
        return status;
    return RegSetValueExW(opened.handle, name, 0, value->type, value->data.data(),
                          static_cast<DWORD>(value->data.size()));
}

struct ValueChange {
    std::wstring key;
    const wchar_t *name;
    std::optional<Value> before;
    std::optional<Value> after;
};

std::wstring open_with_key(const wchar_t *extension) {
    return std::wstring(classes) + extension + L"\\OpenWithProgids";
}

bool is_registered(HKEY user, const wchar_t *extension) {
    return read_value(user, file_types, extension) == string_value(FileAssociations::program_id) ||
           read_value(user, open_with_key(extension), FileAssociations::program_id).has_value();
}

FileDefault windows_default(IApplicationAssociationRegistration *app, const wchar_t *extension) {
    if (!app)
        return FileDefault::Unknown;
    PWSTR progid{};
    const HRESULT result = app->QueryCurrentDefault(extension, AT_FILEEXTENSION, AL_EFFECTIVE, &progid);
    FileDefault state = FileDefault::Unknown;
    if (result == S_OK && progid && *progid) {
        // Explorer's manual selection uses the executable name, including the daily-use build.
        const bool gvn = _wcsicmp(progid, FileAssociations::program_id) == 0 ||
                         _wcsicmp(progid, L"Applications\\GVN.exe") == 0 ||
                         _wcsicmp(progid, L"Applications\\gvd.exe") == 0;
        state = gvn ? FileDefault::Gvn : FileDefault::Other;
    } else if (result == HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION)) {
        state = FileDefault::Other;
    }
    CoTaskMemFree(progid);
    return state;
}

struct DefaultReader {
    FileAssociations::DefaultQuery override_query;
    Microsoft::WRL::ComPtr<IApplicationAssociationRegistration> app;
    explicit DefaultReader(FileAssociations::DefaultQuery query) : override_query(query) {
        if (!query)
            CoCreateInstance(CLSID_ApplicationAssociationRegistration, nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(app.GetAddressOf()));
    }
    FileDefault operator()(const wchar_t *extension) const {
        return override_query ? override_query(extension) : windows_default(app.Get(), extension);
    }
};

struct ApplyLock {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\GVN.ImageViewer.FileAssociations");
    bool held{};
    ~ApplyLock() {
        if (held) ReleaseMutex(mutex);
        if (mutex) CloseHandle(mutex);
    }
    LSTATUS acquire() {
        if (!mutex)
            return static_cast<LSTATUS>(GetLastError());
        const auto result = WaitForSingleObject(mutex, 0);
        held = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED_0;
        return held ? ERROR_SUCCESS : result == WAIT_TIMEOUT ? ERROR_BUSY : static_cast<LSTATUS>(GetLastError());
    }
};
}

FileAssociations::FileAssociations(HKEY user, DefaultQuery query) : user(user), query_default(query) {}

std::vector<FileAssociation> FileAssociations::read() const {
    const DefaultReader defaults(query_default);
    std::vector<FileAssociation> rows;
    rows.reserve(extensions.size());
    try {
        for (const auto extension : extensions)
            rows.push_back({extension, is_registered(user, extension), defaults(extension)});
    } catch (const RegistryError &) {
        throw std::runtime_error("Cannot read GVN file associations");
    }
    return rows;
}

bool FileAssociations::listed_in_settings() const {
    try {
        return read_value(user, registered_apps, registered_name) == string_value(capabilities);
    } catch (const RegistryError &) {
        return false;
    }
}

AssociationResult FileAssociations::apply(const std::filesystem::path &executable,
                                          std::span<const AssociationEdit> edits) const {
    AssociationResult result;
    ApplyLock lock;
    result.error = lock.acquire();
    if (result.error)
        return result;

    try {
        std::array<std::optional<bool>, extensions.size()> changes{};
        for (const auto &edit : edits) {
            if (!edit.extension)
                return {ERROR_INVALID_PARAMETER};
            const auto found = std::ranges::find(extensions, std::wstring_view(edit.extension));
            if (found == extensions.end())
                return {ERROR_INVALID_PARAMETER};
            auto &change = changes[static_cast<size_t>(found - extensions.begin())];
            if (change.has_value())
                return {ERROR_INVALID_PARAMETER};
            change = edit.enable;
        }
        std::vector<ValueChange> writes;
        const auto plan = [&](std::wstring key, const wchar_t *name, std::optional<Value> after) {
            auto before = read_value(user, key, name);
            if (before != after)
                writes.push_back({std::move(key), name, std::move(before), std::move(after)});
        };
        const auto progid = string_value(program_id);
        // Keep this handler even after the last candidate is removed, in case Windows selects it concurrently.
        if (std::ranges::find(changes, std::optional<bool>(true)) != changes.end()) {
            const auto attributes = GetFileAttributesW(executable.c_str());
            if (!executable.is_absolute() || attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
                return {ERROR_FILE_NOT_FOUND};
            const std::wstring quoted = L"\"" + executable.wstring() + L"\"";
            const std::wstring handler = std::wstring(classes) + program_id;
            plan(handler, nullptr, string_value(L"GVN 画像ビューア"));
            plan(handler + L"\\shell\\open\\command", nullptr, string_value(quoted + L" \"%1\""));
            plan(handler + L"\\DefaultIcon", nullptr, string_value(quoted + L",0"));
            plan(capabilities, L"ApplicationName", string_value(L"GVN Image Viewer"));
            plan(capabilities, L"ApplicationDescription", string_value(L"画像ファイルや画像入りのZIPを表示します。"));
            plan(capabilities, L"ApplicationIcon", string_value(quoted + L",0"));
        }

        const DefaultReader defaults(query_default);
        bool any_registered{};
        for (size_t i = 0; i < extensions.size(); ++i) {
            const auto extension = extensions[i];
            const auto selected = changes[i];
            if (selected == true) {
                plan(file_types, extension, progid);
                plan(open_with_key(extension), program_id, Value{REG_NONE, {}});
                any_registered = true;
            } else if (is_registered(user, extension)) {
                if (!selected.has_value()) {
                    any_registered = true;
                    continue;
                }
                switch (defaults(extension)) {
                case FileDefault::Gvn:
                    ++result.kept_default;
                    any_registered = true;
                    break;
                case FileDefault::Unknown:
                    ++result.kept_unknown;
                    any_registered = true;
                    break;
                case FileDefault::Other:
                    if (read_value(user, file_types, extension) == progid)
                        plan(file_types, extension, {});
                    plan(open_with_key(extension), program_id, {});
                    break;
                }
            }
        }
        if (any_registered)
            plan(registered_apps, registered_name, string_value(capabilities));
        else if (listed_in_settings())
            plan(registered_apps, registered_name, {});

        const auto notify = [&] {
            if (result.changed && user == HKEY_CURRENT_USER)
                SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
        };
        size_t applied{};
        for (const auto &write : writes) {
            result.error = set_value(user, write.key, write.name, write.after);
            if (result.error != ERROR_SUCCESS) {
                while (applied) {
                    const auto &undo = writes[--applied];
                    const auto status = set_value(user, undo.key, undo.name, undo.before);
                    if (status != ERROR_SUCCESS)
                        result.restore_error = status;
                }
                result.changed = result.restore_error != ERROR_SUCCESS;
                notify();
                return result;
            }
            ++applied;
        }
        result.changed = applied != 0;
        notify();
        return result;
    } catch (const RegistryError &failure) {
        result.error = failure.code;
        return result;
    }
}
}
