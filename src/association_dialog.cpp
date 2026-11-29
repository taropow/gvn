#include "gvn/file_associations.h"
#include "gvn/ui_theme.h"
#include <shellapi.h>
#include <algorithm>

namespace gvn {
namespace {
constexpr int apply_id = 100, windows_id = 101, all_id = 102, none_id = 103, status_id = 104, first_type = 200;

int action_row(size_t format_count) {
    const int rows = static_cast<int>((format_count + 1) / 2);
    return 57 + rows * 14 + 5;
}

struct DialogTemplate {
    DLGTEMPLATE dialog{};
    WORD menu{}, window_class{}, title{}, points{9};
    wchar_t face[13]{L"Yu Gothic UI"};
    explicit DialogTemplate(size_t count) {
        dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT;
        dialog.cx = 354;
        dialog.cy = static_cast<short>(action_row(count) + 65);
    }
};

struct AssociationDialog {
    const FileAssociations &registry;
    const std::filesystem::path &executable;
    HWND window{};
    std::vector<FileAssociation> rows;
    bool ready{};

    void add(int id, const wchar_t *type, const wchar_t *text, DWORD style, int x, int y, int w, int h) const {
        RECT r{x, y, x + w, y + h};
        MapDialogRect(window, &r);
        const HWND control = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style,
            r.left, r.top, r.right - r.left, r.bottom - r.top, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (!control)
            throw std::runtime_error("Cannot create association dialog control");
        SendMessageW(control, WM_SETFONT, SendMessageW(window, WM_GETFONT, 0, 0), FALSE);
    }

    void status(const std::wstring &message) const {
        SetDlgItemTextW(window, status_id, message.c_str());
    }

    bool checked(size_t i) const {
        return IsDlgButtonChecked(window, first_type + static_cast<int>(i)) == BST_CHECKED;
    }

    bool has_edits() const {
        for (size_t i = 0; i < rows.size(); ++i)
            if (checked(i) != rows[i].registered)
                return true;
        return false;
    }

    void set_rows() const {
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto &row = rows[i];
            std::wstring label(row.extension);
            if (label == L".zip")
                label += L"（書庫内の画像）";
            if (row.current_default == FileDefault::Gvn)
                label += L"  ·  GVNが既定";
            const auto id = first_type + static_cast<int>(i);
            SetDlgItemTextW(window, id, label.c_str());
            CheckDlgButton(window, id, row.registered ? BST_CHECKED : BST_UNCHECKED);
            InvalidateRect(GetDlgItem(window, id), nullptr, TRUE);
        }
    }

    void initialize() {
        SetWindowTextW(window, L"ファイルの一括関連付け");
        const int actions = action_row(rows.size());
        add(-1, L"STATIC", L"GVNで開きたい拡張子を選び、候補に登録します。\n"
            L"ダブルクリックで開く既定アプリは、Windowsの設定で選択します。", 0, 12, 10, 330, 27);
        const auto path = L"登録先  " + executable.wstring();
        add(-1, L"STATIC", path.c_str(), SS_PATHELLIPSIS, 12, 40, 330, 12);
        const auto half = (rows.size() + 1) / 2;
        for (size_t i = 0; i < rows.size(); ++i) {
            const int col = static_cast<int>(i / half), row = static_cast<int>(i % half);
            add(first_type + static_cast<int>(i), L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX,
                12 + col * 168, 57 + row * 14, 162, 14);
        }
        add(all_id, L"BUTTON", L"すべて選択", WS_TABSTOP, 12, actions, 67, 17);
        add(none_id, L"BUTTON", L"すべて解除", WS_TABSTOP, 85, actions, 67, 17);
        add(status_id, L"STATIC", L"GVNが既定の形式を外す場合は、先にWindowsで別のアプリを選んでください。",
            0, 12, actions + 23, 330, 20);
        add(apply_id, L"BUTTON", L"登録を反映", WS_TABSTOP, 99, actions + 43, 70, 17);
        add(windows_id, L"BUTTON", L"Windowsの既定設定", WS_TABSTOP, 175, actions + 43, 104, 17);
        add(IDCANCEL, L"BUTTON", L"閉じる", WS_TABSTOP | BS_DEFPUSHBUTTON, 285, actions + 43, 57, 17);
        set_rows();
        apply_ui_theme(window);
        ready = true;
    }

    void apply() {
        std::vector<AssociationEdit> edits;
        for (size_t i = 0; i < rows.size(); ++i) {
            const bool selected = checked(i);
            if (selected || rows[i].registered)
                edits.push_back({rows[i].extension, selected});
        }
        const auto result = registry.apply(executable, edits);
        if (result.error) {
            status(L"登録を変更できませんでした（エラー " + std::to_wstring(result.error) + L"）。" +
                   (result.restore_error ? L"一部の登録を戻せなかったため、現在の状態を再読み込みします。" : L""));
            if (!result.restore_error)
                return;
        }
        rows = registry.read();
        set_rows();
        if (result.restore_error)
            return;
        if (result.kept_default || result.kept_unknown) {
            std::wstring message;
            if (result.kept_default)
                message = L"GVNが既定の " + std::to_wstring(result.kept_default) + L" 件は保持しました。Windowsで変更してから解除してください。";
            if (result.kept_unknown)
                message += L"既定を確認できない " + std::to_wstring(result.kept_unknown) + L" 件も保持しました。";
            status(message);
        } else {
            const auto count = std::ranges::count_if(rows, [](const auto &row) { return row.registered; });
            status(count ? std::to_wstring(count) + L" 件を登録中です。既定アプリは「Windowsの既定設定」で変更できます。"
                         : L"GVNの候補登録はありません。");
        }
    }

    void open_settings() const {
        if (has_edits()) {
            status(L"チェックの変更を先に「登録を反映」で保存してください。");
            return;
        }
        constexpr wchar_t general[] = L"ms-settings:defaultapps";
        const auto specific = std::wstring(general) + L"?registeredAppUser=" + FileAssociations::registered_name;
        const auto open = [&](const wchar_t *uri) {
            return reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
        };
        if (registry.listed_in_settings() && open(specific.c_str()))
            return;
        if (!open(general))
            status(L"Windowsの設定を開けませんでした。「設定 → アプリ → 既定のアプリ」を開いてください。");
    }

    INT_PTR message(UINT msg, WPARAM w) {
        switch (msg) {
        case WM_INITDIALOG:
            initialize();
            return TRUE;
        case WM_CLOSE:
            EndDialog(window, IDCANCEL);
            return TRUE;
        case WM_ACTIVATE:
            if (LOWORD(w) != WA_INACTIVE && ready && !has_edits()) {
                rows = registry.read();
                set_rows();
            }
            break;
        case WM_COMMAND:
            switch (LOWORD(w)) {
            case IDCANCEL:
                EndDialog(window, IDCANCEL);
                return TRUE;
            case all_id:
            case none_id:
                for (size_t i = 0; i < rows.size(); ++i)
                    CheckDlgButton(window, first_type + static_cast<int>(i), LOWORD(w) == all_id ? BST_CHECKED : BST_UNCHECKED);
                return TRUE;
            case apply_id:
                apply();
                return TRUE;
            case windows_id:
                open_settings();
                return TRUE;
            }
            break;
        }
        return FALSE;
    }

    static INT_PTR CALLBACK procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto self = reinterpret_cast<AssociationDialog *>(GetWindowLongPtrW(hwnd, DWLP_USER));
        if (msg == WM_INITDIALOG) {
            self = reinterpret_cast<AssociationDialog *>(l);
            self->window = hwnd;
            SetWindowLongPtrW(hwnd, DWLP_USER, l);
        }
        if (!self)
            return FALSE;
        try {
            return self->message(msg, w);
        } catch (...) {
            if (msg == WM_INITDIALOG)
                EndDialog(hwnd, -1);
            else
                self->status(L"現在の登録を読み取れませんでした。画面を開き直してください。");
            return TRUE;
        }
    }
};
}

void show_file_associations(HWND owner, const std::filesystem::path &executable, const FileAssociations &registry) {
    AssociationDialog dialog{registry, executable};
    dialog.rows = registry.read();
    DialogTemplate layout(dialog.rows.size());
    if (DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.dialog, owner, AssociationDialog::procedure,
                                reinterpret_cast<LPARAM>(&dialog)) == -1)
        throw std::runtime_error("Cannot open file association dialog");
}
}
