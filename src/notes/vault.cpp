#include "notes/vault.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>
#include <unordered_map>

#if defined(__linux__)
#include <fcntl.h>
#include <sys/stat.h>
#endif

namespace nt::notes {

namespace fs = std::filesystem;

namespace {

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string Generic(const fs::path& p) { return p.generic_u8string(); }
bool IsImageExt(const std::string& e) { return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".gif" || e == ".bmp" || e == ".webp"; }

// File names must not carry path separators or control characters.
std::string CleanName(std::string name) {
    for (char& c : name) if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || static_cast<unsigned char>(c) < 0x20) c = '-';
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    size_t b = 0;
    while (b < name.size() && name[b] == ' ') ++b;
    name = name.substr(b);
    if (name.size() > 3 && Lower(name.substr(name.size() - 3)) == ".md") name.resize(name.size() - 3);
    return name;
}

long long ToEpochSeconds(fs::file_time_type t) {
    // file_clock -> system_clock without C++20: compare "now" on both clocks
    const auto sys_now = std::chrono::system_clock::now();
    const auto file_now = fs::file_time_type::clock::now();
    const auto delta = std::chrono::duration_cast<std::chrono::system_clock::duration>(t - file_now);
    return std::chrono::duration_cast<std::chrono::seconds>((sys_now + delta).time_since_epoch()).count();
}

}  // namespace

FileTimes StatFile(const fs::path& p) {
    FileTimes out;
#if defined(__linux__) && defined(STATX_BTIME)
    struct statx sx;
    if (statx(AT_FDCWD, p.c_str(), AT_STATX_SYNC_AS_STAT, STATX_MTIME | STATX_BTIME | STATX_SIZE, &sx) == 0) {
        out.mtime = static_cast<long long>(sx.stx_mtime.tv_sec);
        out.ctime = (sx.stx_mask & STATX_BTIME) ? static_cast<long long>(sx.stx_btime.tv_sec) : out.mtime;
        out.size = (sx.stx_mask & STATX_SIZE) ? static_cast<long long>(sx.stx_size) : 0;
        return out;
    }
#endif
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (!ec) out.mtime = out.ctime = ToEpochSeconds(t);
    const auto sz = fs::is_regular_file(p, ec) ? fs::file_size(p, ec) : 0;
    if (!ec) out.size = static_cast<long long>(sz);
    return out;
}

bool Vault::Open(const std::string& path, std::string* error) {
    std::error_code ec;
    fs::path p = fs::u8path(path);
    fs::create_directories(p, ec);
    if (ec || !fs::is_directory(p, ec)) {
        if (error) *error = "cannot open the folder " + path;
        return false;
    }
    root_ = fs::weakly_canonical(p, ec);
    if (ec) root_ = p;
    Scan();
    return true;
}

void Vault::Scan() {
    tree_.clear();
    notes_.clear();
    image_index_.clear();
    ScanDir(root_, "", 0);
}

void Vault::ScanDir(const fs::path& dir, const std::string& rel, int depth) {
    std::error_code ec;
    struct Entry {
        fs::path path;
        std::string name, lower;
        bool is_dir = false;
        FileTimes t;
    };
    std::vector<Entry> entries;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().u8string();
        if (name.empty() || name[0] == '.') continue;
        std::error_code e2;
        Entry e;
        e.path = it->path();
        e.name = name;
        e.lower = Lower(name);
        if (it->is_directory(e2)) e.is_dir = true;
        else if (!it->is_regular_file(e2)) continue;
        e.t = StatFile(e.path);
        entries.push_back(std::move(e));
    }

    std::unordered_map<std::string, int> manual_index;
    if (sort.mode == 4) {
        auto it = manual_order.find(rel);
        if (it != manual_order.end())
            for (size_t i = 0; i < it->second.size(); ++i) manual_index.emplace(it->second[i], static_cast<int>(i));
    }
    auto order = [&](const Entry& a, const Entry& b) {
        if (sort.folders_first && a.is_dir != b.is_dir) return a.is_dir;
        long long c = 0;
        switch (sort.mode) {
            case 1: c = a.t.mtime - b.t.mtime; break;
            case 2: c = a.t.ctime - b.t.ctime; break;
            case 3: c = a.t.size - b.t.size; break;
            case 4: {
                const auto ia = manual_index.find(a.name), ib = manual_index.find(b.name);
                const long long xa = ia == manual_index.end() ? 1000000 : ia->second, xb = ib == manual_index.end() ? 1000000 : ib->second;
                c = xa - xb;
                break;
            }
            default: c = a.lower.compare(b.lower); break;
        }
        if (c != 0) return sort.mode == 4 ? c < 0 : (sort.descending ? c > 0 : c < 0);
        return a.lower < b.lower;
    };
    std::sort(entries.begin(), entries.end(), order);

    for (const Entry& e : entries) {
        if (e.is_dir) {
            const std::string r = rel.empty() ? e.name : rel + "/" + e.name;
            if (rel.empty() && e.name == attachments_dir) {
                for (fs::recursive_directory_iterator it(e.path, ec), end; !ec && it != end; it.increment(ec)) {
                    std::error_code e2;
                    if (it->is_regular_file(e2) && IsImageExt(Lower(it->path().extension().string())))
                        image_index_.emplace(Lower(it->path().filename().u8string()), it->path());
                }
                continue;
            }
            TreeNode n{r, e.name, true, depth};
            n.mtime = e.t.mtime; n.ctime = e.t.ctime;
            tree_.push_back(n);
            ScanDir(e.path, r, depth + 1);
        } else {
            const std::string ext = Lower(e.path.extension().string());
            if (ext == ".md") {
                const std::string r = rel.empty() ? e.name : rel + "/" + e.name;
                TreeNode n{r, e.path.stem().u8string(), false, depth};
                n.mtime = e.t.mtime; n.ctime = e.t.ctime; n.size = e.t.size;
                tree_.push_back(n);
                notes_.push_back(r);
            } else if (IsImageExt(ext)) {
                image_index_.emplace(Lower(e.name), e.path);
            }
        }
    }
}

bool Vault::Exists(const std::string& rel) const {
    std::error_code ec;
    return fs::exists(Abs(rel), ec);
}

bool Vault::Read(const std::string& rel, std::string* out) const {
    std::ifstream f(Abs(rel), std::ios::binary);
    if (!f) return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool Vault::Write(const std::string& rel, const std::string& content) const {
    const fs::path target = Abs(rel);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    const fs::path tmp = target.parent_path() / (".~" + target.filename().u8string() + ".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!f) return false;
    }
    fs::rename(tmp, target, ec);
    if (ec) { fs::remove(tmp, ec); return false; }
    return true;
}

long long Vault::MTime(const std::string& rel) const {
    std::error_code ec;
    auto t = fs::last_write_time(Abs(rel), ec);
    if (ec) return 0;
    return static_cast<long long>(t.time_since_epoch().count());
}

std::string Vault::Unique(const std::string& dir_rel, const std::string& stem, const std::string& ext, bool dir) const {
    (void)dir;
    for (int i = 0;; ++i) {
        const std::string name = stem + (i ? " " + std::to_string(i) : "") + ext;
        const std::string rel = dir_rel.empty() ? name : dir_rel + "/" + name;
        if (!Exists(rel)) return rel;
        if (i > 9999) return rel;
    }
}

std::string Vault::NewNote(const std::string& dir_rel, const std::string& name, const std::string& content) {
    std::string stem = CleanName(name);
    if (stem.empty()) stem = "Untitled";
    const std::string rel = Unique(dir_rel, stem, ".md", false);
    if (!Write(rel, content)) return "";
    Scan();
    return rel;
}

std::string Vault::NewFolder(const std::string& dir_rel, const std::string& name) {
    std::string stem = CleanName(name);
    if (stem.empty()) stem = "New folder";
    const std::string rel = Unique(dir_rel, stem, "", true);
    std::error_code ec;
    fs::create_directories(Abs(rel), ec);
    if (ec) return "";
    Scan();
    return rel;
}

std::string Vault::Rename(const std::string& rel, const std::string& new_name) {
    std::string stem = CleanName(new_name);
    if (stem.empty()) return "";
    const fs::path from = Abs(rel);
    std::error_code ec;
    const bool dir = fs::is_directory(from, ec);
    const std::string ext = dir ? "" : ".md";
    const size_t slash = rel.rfind('/');
    const std::string parent = slash == std::string::npos ? "" : rel.substr(0, slash);
    const std::string to_rel = parent.empty() ? stem + ext : parent + "/" + stem + ext;
    if (to_rel == rel) return rel;
    if (Exists(to_rel) && Lower(to_rel) != Lower(rel)) return "";
    fs::rename(from, Abs(to_rel), ec);
    if (ec) return "";
    Scan();
    return to_rel;
}

bool Vault::Trash(const std::string& rel) {
    std::error_code ec;
    const fs::path trash = root_ / ".trash";
    fs::create_directories(trash, ec);
    std::string name = Abs(rel).filename().u8string();
    fs::path dest = trash / fs::u8path(name);
    for (int i = 1; fs::exists(dest, ec); ++i) dest = trash / fs::u8path(std::to_string(i) + " " + name);
    fs::rename(Abs(rel), dest, ec);
    Scan();
    return !ec;
}

std::string Vault::SaveAttachment(const std::string& bytes, const std::string& ext, const std::string& note_rel) {
    std::time_t t = std::time(nullptr);
    std::tm tmv{};
    localtime_r(&t, &tmv);
    char stamp[40];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmv);
    std::error_code ec;
    const fs::path dir = root_ / fs::u8path(attachments_dir);
    fs::create_directories(dir, ec);
    fs::path file;
    for (int i = 0;; ++i) {
        file = dir / (std::string("Pasted-image-") + stamp + (i ? "-" + std::to_string(i) : "") + "." + ext);
        if (!fs::exists(file, ec)) break;
    }
    {
        std::ofstream f(file, std::ios::binary);
        if (!f) return "";
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!f) return "";
    }
    image_index_[Lower(file.filename().u8string())] = file;
    fs::path note_dir = Abs(note_rel).parent_path();
    fs::path rel = fs::relative(file, note_dir, ec);
    if (ec || rel.empty()) return attachments_dir + "/" + file.filename().u8string();
    return Generic(rel);
}

fs::path Vault::ResolveImage(const std::string& src, const std::string& note_rel) {
    std::error_code ec;
    if (src.empty() || src.find("://") != std::string::npos) return {};
    const fs::path s = fs::u8path(src);
    if (s.is_absolute() && fs::exists(s, ec)) return s;
    const fs::path candidates[] = {Abs(note_rel).parent_path() / s, root_ / s, root_ / fs::u8path(attachments_dir) / s};
    for (const fs::path& c : candidates) if (fs::is_regular_file(c, ec)) return c;
    auto it = image_index_.find(Lower(s.filename().u8string()));
    if (it != image_index_.end()) return it->second;
    return {};
}

std::string Vault::FindNote(const std::string& name) const {
    std::string n = name;
    if (n.size() > 3 && Lower(n.substr(n.size() - 3)) == ".md") n.resize(n.size() - 3);
    const std::string want = Lower(n);
    for (const std::string& rel : notes_) if (Lower(rel.substr(0, rel.size() - 3)) == want) return rel;
    for (const std::string& rel : notes_) if (Lower(DisplayName(rel)) == want) return rel;
    return "";
}

std::string Vault::DisplayName(const std::string& rel) {
    size_t slash = rel.rfind('/');
    std::string f = slash == std::string::npos ? rel : rel.substr(slash + 1);
    if (f.size() > 3 && Lower(f.substr(f.size() - 3)) == ".md") f.resize(f.size() - 3);
    return f;
}

}  // namespace nt::notes
