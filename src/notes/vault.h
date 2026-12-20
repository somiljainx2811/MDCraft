// vault.h - the folder that holds your notes. Every note is a plain .md file; pictures live next to them
// (default folder "attachments"). Nothing else is stored: no database, so any other Markdown tool can open it.

#ifndef NOTES_NOTES_VAULT_H
#define NOTES_NOTES_VAULT_H

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace nt::notes {

struct TreeNode {
    std::string rel;   // path relative to the vault, '/' separated ("Projects/Plan.md")
    std::string name;  // shown name ("Plan"; folders keep their name)
    bool is_dir = false;
    int depth = 0;
    long long mtime = 0;   // seconds since 1970
    long long ctime = 0;   // creation time where the file system records it, else the modification time
    long long size = 0;    // bytes (0 for folders)
};

// How siblings are ordered in the file list.
struct SortSpec {
    int mode = 0;               // 0 name, 1 modified, 2 created, 3 size, 4 manual
    bool descending = false;
    bool folders_first = true;
};

struct FileTimes {
    long long mtime = 0, ctime = 0, size = 0;
};
FileTimes StatFile(const std::filesystem::path& p);

class Vault {
public:
    bool Open(const std::string& path, std::string* error);
    const std::filesystem::path& root() const { return root_; }
    std::string attachments_dir = "attachments";

    // File-list ordering. `manual_order` maps a folder ("" = the vault root) to the names of its entries in the
    // order the user dragged them into; used when sort.mode == 4.
    SortSpec sort;
    std::map<std::string, std::vector<std::string>> manual_order;

    // Rebuilds the tree in the order given by `sort` (dot-folders and the attachments folder are hidden).
    void Scan();
    const std::vector<TreeNode>& tree() const { return tree_; }
    const std::vector<std::string>& notes() const { return notes_; }   // every note, relative paths

    std::filesystem::path Abs(const std::string& rel) const { return root_ / std::filesystem::u8path(rel); }
    bool Exists(const std::string& rel) const;
    bool Read(const std::string& rel, std::string* out) const;
    bool Write(const std::string& rel, const std::string& content) const;   // atomic (temp file + rename)
    long long MTime(const std::string& rel) const;

    // File operations. Names are made unique ("Untitled", "Untitled 1"...); results are relative paths.
    std::string NewNote(const std::string& dir_rel, const std::string& name, const std::string& content = "");
    std::string NewFolder(const std::string& dir_rel, const std::string& name);
    std::string Rename(const std::string& rel, const std::string& new_name);   // keeps the folder; returns new rel or ""
    bool Trash(const std::string& rel);                                        // moves into .trash/

    // Pictures
    std::string SaveAttachment(const std::string& bytes, const std::string& ext, const std::string& note_rel);  // -> src to put in the note
    std::filesystem::path ResolveImage(const std::string& src, const std::string& note_rel);  // empty when not found

    // [[Wikilink]] target -> relative path of the note, or "".
    std::string FindNote(const std::string& name) const;

    static std::string DisplayName(const std::string& rel);   // "a/b/Plan.md" -> "Plan"

private:
    void ScanDir(const std::filesystem::path& dir, const std::string& rel, int depth);
    std::string Unique(const std::string& dir_rel, const std::string& stem, const std::string& ext, bool dir) const;

    std::filesystem::path root_;
    std::vector<TreeNode> tree_;
    std::vector<std::string> notes_;
    std::map<std::string, std::filesystem::path> image_index_;  // lower-case file name -> path
};

}  // namespace nt::notes

#endif  // NOTES_NOTES_VAULT_H
