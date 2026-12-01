#include "gvn/settings.h"
#include "test.h"
#include <array>
#include <thread>

using namespace gvn;
namespace {
struct Profile {
    std::filesystem::path folder, path;
    std::wstring identity;
    Profile() {
        GUID guid{}; CHECK(SUCCEEDED(CoCreateGuid(&guid)));
        wchar_t text[40]{}; CHECK(StringFromGUID2(guid, text, 40));
        identity = text;
        folder = std::filesystem::temp_directory_path() / (L"GVN-settings-merge-" + identity);
        std::filesystem::create_directory(folder);
        path = folder / L"設定.ini";
        Settings{}.save(path);
    }
    ~Profile() { std::error_code error; std::filesystem::remove_all(folder, error); }
    Settings read() const { Settings value; value.load(path); return value; }
};
struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
    operator HANDLE() const { return value; }
};
}

TEST(unchanged_instance_exit_keeps_newer_preferences) {
    Profile p; auto a = p.read(), b = p.read();
    a.toast_duration = 500; a.save(p.path);
    b.save(p.path);
    CHECK(p.read().toast_duration == 500);
}

TEST(unrelated_changes_merge_within_and_across_ini_sections) {
    Profile p; auto a = p.read(), b = p.read();
    a.grid = 7; a.toast_duration = 500; a.save(p.path);
    b.zoom_step = 45; b.ui_density = 1; b.save(p.path);
    auto disk = p.read();
    CHECK(disk.grid == 7 && disk.toast_duration == 500 && disk.zoom_step == 45 && disk.ui_density == 1);
    a.save(p.path);
    disk = p.read();
    CHECK(disk.zoom_step == 45 && disk.ui_density == 1);
}

TEST(temporary_save_copies_update_the_original_persistence_baseline) {
    Profile p; auto a = p.read(), b = p.read();
    auto copy = a; copy.toast_duration = 500; copy.save(p.path);
    a.toast_duration = 500;
    b.toast_duration = 750; b.save(p.path);
    a.ui_density = 1; a.save(p.path);
    CHECK(p.read().toast_duration == 750 && p.read().ui_density == 1);
}

TEST(last_explicit_change_wins_but_later_unchanged_save_does_not_revert_it) {
    Profile p; auto a = p.read(), b = p.read();
    a.toast_duration = 500; a.save(p.path);
    b.toast_duration = 750; b.save(p.path);
    a.save(p.path); CHECK(p.read().toast_duration == 750);
    a.toast_duration = 900; a.save(p.path);
    CHECK(p.read().toast_duration == 900);
}

TEST(unrelated_saves_preserve_collection_edits_and_removals) {
    Profile p; auto a = p.read(), b = p.read();
    a.set_keys(Copy, {L"Ctrl+Shift+C"});
    a.history = {L"C:\\one", L"C:\\two"}; a.save(p.path);
    b.toast_duration = 500; b.save(p.path);
    auto disk = p.read();
    CHECK(disk.keys_for(Copy) == a.keys_for(Copy) && disk.history == a.history);
    a.set_keys(Copy, {}); a.history.clear(); a.save(p.path);
    b.ui_density = 1; b.save(p.path);
    disk = p.read(); CHECK(disk.keys_for(Copy).empty() && disk.history.empty());
}

TEST(saving_to_another_profile_does_not_share_its_baseline) {
    Profile p, other; auto a = p.read(), b = p.read();
    auto exported = a; exported.toast_duration = 500; exported.save(other.path);
    b.toast_duration = 750; b.save(p.path);
    a.ui_density = 1; a.save(p.path);
    CHECK(p.read().toast_duration == 750 && other.read().toast_duration == 500);
}

TEST(simultaneous_shortcut_edits_keep_a_valid_complete_map) {
    Profile p; auto a = p.read(), b = p.read();
    a.set_keys(Copy, {L"Alt+X"}); a.save(p.path);
    b.set_keys(Paste, {L"Alt+X"}); b.save(p.path);
    const auto disk = p.read();
    CHECK(disk.keys_for(Copy) == b.keys_for(Copy) && disk.keys_for(Paste) == b.keys_for(Paste));
}

TEST(simultaneous_processes_preserve_both_preferences) {
    wchar_t exe[32768]{}; CHECK(GetModuleFileNameW(nullptr, exe, 32768));
    for (int attempt = 0; attempt < 3; ++attempt) {
        Profile p;
        const auto prefix = L"Local\\GVN-settings-test-" + p.identity;
        Handle start{CreateEventW(nullptr, TRUE, FALSE, (prefix + L"-start").c_str())}; CHECK(start.value);
        std::array<HANDLE, 2> processes{};
        std::array<Handle, 2> ready;
        try {
            for (int index = 0; index < 2; ++index) {
                const auto signal = prefix + L"-ready-" + std::to_wstring(index);
                ready[index].value = CreateEventW(nullptr, TRUE, FALSE, signal.c_str()); CHECK(ready[index].value);
                std::wstring command = L"\"" + std::wstring(exe) + L"\" --child \"" + p.path.wstring() +
                    L"\" " + std::to_wstring(index) + L" \"" + prefix + L"-start\" \"" + signal + L"\"";
                STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION child{};
                CHECK(CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                     nullptr, nullptr, &startup, &child));
                processes[index] = child.hProcess; CloseHandle(child.hThread);
            }
            for (const auto &event : ready) CHECK(WaitForSingleObject(event, 30000) == WAIT_OBJECT_0);
            CHECK(SetEvent(start));
            CHECK(WaitForMultipleObjects(2, processes.data(), TRUE, 30000) == WAIT_OBJECT_0);
            for (const auto process : processes) {
                DWORD code{}; CHECK(GetExitCodeProcess(process, &code) && code == 0);
            }
            const auto disk = p.read(); CHECK(disk.grid == 7 && disk.zoom_step == 45);
        } catch (...) {
            SetEvent(start);
            for (const auto process : processes) if (process) {
                if (WaitForSingleObject(process, 1000) != WAIT_OBJECT_0) TerminateProcess(process, 99);
                WaitForSingleObject(process, 3000); CloseHandle(process);
            }
            throw;
        }
        for (const auto process : processes) CloseHandle(process);
    }
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 6 && std::wstring(argv[1]) == L"--child") {
        try {
            Settings value; value.load(argv[2]);
            Handle start{OpenEventW(SYNCHRONIZE, FALSE, argv[4])};
            Handle ready{OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[5])};
            CHECK(start.value && ready.value && SetEvent(ready));
            CHECK(WaitForSingleObject(start, 30000) == WAIT_OBJECT_0);
            if (std::wstring(argv[3]) == L"0") value.grid = 7;
            else value.zoom_step = 45;
            value.save(argv[2]);
            return 0;
        } catch (const std::exception &error) { std::cerr << error.what(); return 1; }
    }
    return run_tests();
}
