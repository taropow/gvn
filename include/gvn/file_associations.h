#pragma once
#include <windows.h>
#include <filesystem>
#include <span>
#include <vector>

namespace gvn {
enum class FileDefault { Other, Gvn, Unknown };

struct FileAssociation {
    const wchar_t *extension;
    bool registered;
    FileDefault current_default;
};

struct AssociationEdit {
    const wchar_t *extension;
    bool enable;
};

struct AssociationResult {
    LSTATUS error{};
    LSTATUS restore_error{};
    size_t kept_default{};
    size_t kept_unknown{};
    bool changed{};
};

class FileAssociations {
public:
    using DefaultQuery = FileDefault (*)(const wchar_t *);

    static constexpr wchar_t program_id[] = L"GVN.ImageViewer.1";
    static constexpr wchar_t registered_name[] = L"GVN.ImageViewer";

    explicit FileAssociations(HKEY user = HKEY_CURRENT_USER, DefaultQuery query = nullptr);
    std::vector<FileAssociation> read() const;
    AssociationResult apply(const std::filesystem::path &executable, std::span<const AssociationEdit> edits) const;
    bool listed_in_settings() const;

private:
    HKEY user;
    DefaultQuery query_default;
};

void show_file_associations(HWND owner, const std::filesystem::path &executable, const FileAssociations &registry);
}
