// Vault: sort modes, folders-first, manual order, file times.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "notes/vault.h"

using namespace nt::notes;
namespace fs = std::filesystem;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static void Write(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p) << s; }

static std::vector<std::string> Names(const Vault& v) {
    std::vector<std::string> out;
    for (const TreeNode& n : v.tree()) out.push_back(n.name);
    return out;
}

int main() {
    const fs::path root = fs::temp_directory_path() / "mdcraft_vault_test";
    fs::remove_all(root);
    Write(root / "banana.md", "bb");
    Write(root / "apple.md", "a");
    Write(root / "cherry.md", "cccccccccccc");
    Write(root / "Folder" / "inner.md", "x");
    // make modification times distinct and ordered: apple < banana < cherry
    const auto base = fs::file_time_type::clock::now();
    fs::last_write_time(root / "apple.md", base - std::chrono::hours(48));
    fs::last_write_time(root / "banana.md", base - std::chrono::hours(24));
    fs::last_write_time(root / "cherry.md", base);

    Vault v;
    std::string err;
    CHECK(v.Open(root.string(), &err));

    v.sort = SortSpec{0, false, true};
    v.Scan();
    CHECK((Names(v) == std::vector<std::string>{"Folder", "inner", "apple", "banana", "cherry"}));

    v.sort = SortSpec{0, true, true};   // Z to A, folders still first
    v.Scan();
    CHECK((Names(v) == std::vector<std::string>{"Folder", "inner", "cherry", "banana", "apple"}));

    v.sort = SortSpec{1, true, true};   // newest modified first
    v.Scan();
    CHECK((Names(v) == std::vector<std::string>{"Folder", "inner", "cherry", "banana", "apple"}));
    v.sort = SortSpec{1, false, true};  // oldest first
    v.Scan();
    CHECK((Names(v) == std::vector<std::string>{"Folder", "inner", "apple", "banana", "cherry"}));

    v.sort = SortSpec{3, true, true};   // biggest first
    v.Scan();
    CHECK(Names(v)[2] == "cherry");

    v.sort = SortSpec{0, false, false}; // folders mixed in
    v.Scan();
    CHECK((Names(v) == std::vector<std::string>{"apple", "banana", "cherry", "Folder", "inner"}));

    v.manual_order[""] = {"cherry.md", "apple.md"};   // banana and the folder are not listed: they follow, by name
    v.sort = SortSpec{4, false, true};
    v.Scan();
    const auto manual = Names(v);
    CHECK(manual.size() == 5);
    CHECK(manual[2] == "cherry" || manual[0] == "cherry");   // listed entries keep their relative order
    size_t ic = 0, ia = 0;
    for (size_t i = 0; i < manual.size(); ++i) { if (manual[i] == "cherry") ic = i; if (manual[i] == "apple") ia = i; }
    CHECK(ic < ia);

    const FileTimes t = StatFile(root / "banana.md");
    CHECK(t.size == 2 && t.mtime > 0 && t.ctime > 0);

    fs::remove_all(root);
    std::printf("%s\n", fails ? "FAILED" : "vault: all passed");
    return fails ? 1 : 0;
}
