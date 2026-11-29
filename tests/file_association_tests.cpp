#include "gvn/file_associations.h"
#include "gvn/core.h"
#include "gvn/ui_theme.h"
#include "test.h"
#include "test_desktop.h"
#include <sddl.h>
#include <exception>
#include <optional>
#include <string_view>

using namespace gvn;
namespace {
constexpr wchar_t open_with[] = L"Software\\Classes\\.png\\OpenWithProgids";
constexpr wchar_t png_key[] = L"Software\\Classes\\.png";
constexpr wchar_t user_choice[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.png\\UserChoice";
constexpr wchar_t command_key[] = L"Software\\Classes\\GVN.ImageViewer.1\\shell\\open\\command";
constexpr wchar_t file_types[] = L"Software\\GVN\\Associations\\Capabilities\\FileAssociations";

FileDefault png_default = FileDefault::Other;
FileDefault gif_default = FileDefault::Other;
FileDefault query(const wchar_t *extension) {
    if (std::wstring_view(extension) == L".png") return png_default;
    if (std::wstring_view(extension) == L".gif") return gif_default;
    return FileDefault::Other;
}

struct TestHive {
    HKEY handle{};
    std::wstring path;
    TestHive() {
        GUID id{};
        wchar_t name[40]{};
        CHECK(SUCCEEDED(CoCreateGuid(&id)) && StringFromGUID2(id, name, 40));
        path = std::wstring(L"Software\\GVN.AssociationTest.") + name;
        DWORD disposition{};
        CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr,
                              &handle, &disposition) == ERROR_SUCCESS);
        CHECK(disposition == REG_CREATED_NEW_KEY);
        png_default = gif_default = FileDefault::Other;
    }
    ~TestHive() {
        if (handle) RegCloseKey(handle);
        RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
    }
};

void put(HKEY root, const wchar_t *path, const wchar_t *name, const std::wstring &text) {
    HKEY key{};
    CHECK(RegCreateKeyExW(root, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS);
    const auto status = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(text.c_str()),
                                      static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    CHECK(status == ERROR_SUCCESS);
}

std::optional<std::wstring> get(HKEY root, const wchar_t *path, const wchar_t *name) {
    wchar_t value[1024]{};
    DWORD length = sizeof(value);
    const auto status = RegGetValueW(root, path, name, RRF_RT_REG_SZ, nullptr, value, &length);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)
        return {};
    CHECK(status == ERROR_SUCCESS);
    return value;
}

bool has_candidate(HKEY root, const wchar_t *path) {
    DWORD type{}, length{};
    return RegGetValueW(root, path, FileAssociations::program_id, RRF_RT_ANY, &type, nullptr, &length) == ERROR_SUCCESS &&
           type == REG_NONE && length == 0;
}

std::filesystem::path executable() {
    std::wstring path(32768, L'\0');
    const auto len = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    CHECK(len && len < path.size());
    path.resize(len);
    return path;
}

bool enabled(const FileAssociations &registry, std::wstring_view extension) {
    const auto rows = registry.read();
    const auto found = std::ranges::find_if(rows, [&](const auto &row) { return row.extension == extension; });
    return found != rows.end() && found->registered;
}
}

TEST(batch_registration_preserves_extension_default_and_other_app_values) {
    TestHive hive;
    FileAssociations registry(hive.handle, query);
    put(hive.handle, png_key, nullptr, L"Other.Image");
    put(hive.handle, open_with, L"Other.Image", L"");
    put(hive.handle, user_choice, L"ProgId", L"Other.Image");
    put(hive.handle, user_choice, L"Hash", L"preserve");
    put(hive.handle, L"Software\\RegisteredApplications", L"OtherApp", L"Other.Capabilities");
    std::vector<AssociationEdit> edits;
    for (const auto &row : registry.read()) {
        CHECK(!row.registered);
        CHECK(std::wstring_view(row.extension) == L".zip" ||
              supported(std::filesystem::path(L"sample" + std::wstring(row.extension))));
        edits.push_back({row.extension, true});
    }
    CHECK(edits.size() == supported_image_extensions.size() + 1);
    const auto exe = executable();
    const auto result = registry.apply(exe, edits);
    CHECK(result.error == 0 && result.changed && registry.listed_in_settings());
    for (const auto &row : registry.read()) CHECK(row.registered);
    CHECK(has_candidate(hive.handle, open_with));
    CHECK(get(hive.handle, command_key, nullptr) == L"\"" + exe.wstring() + L"\" \"%1\"");
    CHECK(get(hive.handle, png_key, nullptr) == L"Other.Image");
    CHECK(get(hive.handle, open_with, L"Other.Image") == L"");
    CHECK(get(hive.handle, user_choice, L"ProgId") == L"Other.Image");
    CHECK(get(hive.handle, user_choice, L"Hash") == L"preserve");
    CHECK(get(hive.handle, L"Software\\RegisteredApplications", L"OtherApp") == L"Other.Capabilities");
    CHECK(!registry.apply(exe, edits).changed);
    const auto moved_command = exe.parent_path() / L"." / exe.filename();
    CHECK(registry.apply(moved_command, edits).changed);
    CHECK(get(hive.handle, command_key, nullptr) == L"\"" + moved_command.wstring() + L"\" \"%1\"");
}

TEST(removal_preserves_an_active_or_unconfirmed_default_and_only_removes_gvn_candidates) {
    TestHive hive;
    FileAssociations registry(hive.handle, query);
    const auto exe = executable();
    const AssociationEdit add[]{{L".png", true}, {L".gif", true}, {L".zip", true}};
    const AssociationEdit remove[]{{L".png", false}, {L".gif", false}, {L".zip", false}};
    CHECK(registry.apply(exe, add).error == 0);
    put(hive.handle, open_with, L"Other.Image", L"");
    png_default = FileDefault::Gvn;
    gif_default = FileDefault::Unknown;
    const auto blocked = registry.apply(exe, remove);
    CHECK(blocked.error == 0 && blocked.kept_default == 1 && blocked.kept_unknown == 1);
    CHECK(enabled(registry, L".png") && enabled(registry, L".gif") && !enabled(registry, L".zip"));
    CHECK(registry.listed_in_settings());
    png_default = gif_default = FileDefault::Other;
    const auto removed = registry.apply(exe, remove);
    CHECK(removed.error == 0 && removed.kept_default == 0 && removed.kept_unknown == 0);
    CHECK(!enabled(registry, L".png") && !enabled(registry, L".gif") && !registry.listed_in_settings());
    CHECK(!has_candidate(hive.handle, open_with) && get(hive.handle, open_with, L"Other.Image") == L"");
    CHECK(get(hive.handle, command_key, nullptr).has_value());
    const AssociationEdit unsupported[]{{L".pdf", true}};
    CHECK(registry.apply(exe, unsupported).error == ERROR_INVALID_PARAMETER);
}

TEST(access_failure_rolls_back_entries_written_earlier_in_the_batch) {
    TestHive hive;
    FileAssociations registry(hive.handle, query);
    HKEY denied{};
    CHECK(RegCreateKeyExW(hive.handle, L"Software\\Classes\\.gif\\OpenWithProgids", 0, nullptr, 0,
                         KEY_ALL_ACCESS, nullptr, &denied, nullptr) == ERROR_SUCCESS);
    PSECURITY_DESCRIPTOR lock{}, unlock{};
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(D;;0x2;;;WD)(A;;KA;;;WD)",
                                                               SDDL_REVISION_1, &lock, nullptr));
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;KA;;;WD)",
                                                               SDDL_REVISION_1, &unlock, nullptr));
    CHECK(RegSetKeySecurity(denied, DACL_SECURITY_INFORMATION, lock) == ERROR_SUCCESS);
    const AssociationEdit edits[]{{L".png", true}, {L".gif", true}};
    const auto result = registry.apply(executable(), edits);
    const auto reset = RegSetKeySecurity(denied, DACL_SECURITY_INFORMATION, unlock);
    RegCloseKey(denied);
    LocalFree(lock);
    LocalFree(unlock);
    CHECK(reset == ERROR_SUCCESS);
    CHECK(result.error == ERROR_ACCESS_DENIED && result.restore_error == 0 && !result.changed);
    CHECK(!get(hive.handle, command_key, nullptr) && !get(hive.handle, file_types, L".gif"));
    CHECK(!has_candidate(hive.handle, open_with) && !registry.listed_in_settings());
}

namespace {
HWND find_text(HWND parent, std::wstring_view text) {
    wchar_t caption[128];
    for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        GetWindowTextW(child, caption, 128);
        if (caption == text) return child;
    }
    return nullptr;
}

void run_dialog(const FileAssociations &registry, const std::function<void(HWND)> &drive) {
    struct Driver {
        const std::function<void(HWND)> &drive;
        std::exception_ptr error;
        bool ran{};
    } state{drive};
    static thread_local Driver *current{};
    current = &state;
    const auto timer = SetTimer(nullptr, 0, 20, [](HWND, UINT, UINT_PTR timer, DWORD) {
        HWND dialog = FindWindowW(L"#32770", L"ファイルの一括関連付け");
        if (!dialog) return;
        KillTimer(nullptr, timer);
        try {
            current->drive(dialog);
            current->ran = true;
        } catch (...) {
            current->error = std::current_exception();
        }
        SendMessageW(dialog, WM_CLOSE, 0, 0);
    });
    CHECK(timer);
    show_file_associations(nullptr, executable(), registry);
    KillTimer(nullptr, timer);
    current = nullptr;
    if (state.error) std::rethrow_exception(state.error);
    CHECK(state.ran);
}
}

TEST(native_dialog_controls_stage_changes_and_apply_in_an_isolated_hive) {
    TestHive hive;
    FileAssociations registry(hive.handle, query);
    set_ui_theme(2);
    run_dialog(registry, [&](HWND dialog) {
        const auto png = find_text(dialog, L".png"), zip = find_text(dialog, L".zip（書庫内の画像）");
        const auto all = find_text(dialog, L"すべて選択");
        CHECK(png && zip && all);
        const auto svg = find_text(dialog, L".svg");
        const auto avif = find_text(dialog, L".avif");
        CHECK(avif && IsWindowEnabled(avif) && SendMessageW(avif, BM_GETCHECK, 0, 0) == BST_UNCHECKED);
        CHECK(svg && IsWindowEnabled(svg));
        CHECK(SendMessageW(svg, BM_GETCHECK, 0, 0) == BST_UNCHECKED);
        RECT actions{};
        CHECK(GetWindowRect(all, &actions));
        for (const auto &entry : registry.read()) {
            const auto control = std::wstring_view(entry.extension) == L".zip"
                ? zip : find_text(dialog, entry.extension);
            RECT bounds{}, client{};
            CHECK(control && GetWindowRect(control, &bounds) && GetClientRect(dialog, &client));
            CHECK(bounds.bottom <= actions.top);
            MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT *>(&bounds), 2);
            POINT center{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
            CHECK(bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right &&
                  bounds.bottom <= client.bottom && ChildWindowFromPoint(dialog, center) == control);
        }
        CHECK(SendMessageW(png, BM_GETCHECK, 0, 0) == BST_UNCHECKED);
        SendMessageW(all, BM_CLICK, 0, 0);
        CHECK(SendMessageW(png, BM_GETCHECK, 0, 0) == BST_CHECKED);
        CHECK(SendMessageW(zip, BM_GETCHECK, 0, 0) == BST_CHECKED);
        CHECK(!enabled(registry, L".png"));
    });
    CHECK(!enabled(registry, L".png") && !registry.listed_in_settings());
    run_dialog(registry, [&](HWND dialog) {
        const auto png = find_text(dialog, L".png"), jpg = find_text(dialog, L".jpg");
        const auto none = find_text(dialog, L"すべて解除"), apply = find_text(dialog, L"登録を反映");
        CHECK(png && jpg && none && apply);
        CHECK(SendMessageW(png, BM_GETCHECK, 0, 0) == BST_UNCHECKED);
        SendMessageW(png, BM_CLICK, 0, 0);
        SendMessageW(jpg, BM_CLICK, 0, 0);
        SendMessageW(apply, BM_CLICK, 0, 0);
        CHECK(enabled(registry, L".png") && enabled(registry, L".jpg") && !enabled(registry, L".zip"));
        png_default = FileDefault::Gvn;
        SendMessageW(none, BM_CLICK, 0, 0);
        SendMessageW(apply, BM_CLICK, 0, 0);
        CHECK(SendMessageW(png, BM_GETCHECK, 0, 0) == BST_CHECKED);
        CHECK(SendMessageW(jpg, BM_GETCHECK, 0, 0) == BST_UNCHECKED);
        CHECK(enabled(registry, L".png") && !enabled(registry, L".jpg"));
    });
}

int main() {
    gvn_test::ClipboardLock lock;
    if (!lock) return 2;
    const auto station = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
    if (!station || !gvn_test::noninteractive(station) || !SetProcessWindowStation(station)) return 2;
    const auto desktop = CreateDesktopW(L"GVN-association-test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop) || FAILED(OleInitialize(nullptr))) return 3;
    const int result = run_tests();
    OleUninitialize();
    return result;
}
