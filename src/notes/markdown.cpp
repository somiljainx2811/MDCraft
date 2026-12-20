// markdown.cpp - .md <-> Doc. See markdown.h for the supported syntax.

#include "notes/markdown.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace nt::notes {

namespace {

// ======================================================================================
// Character classes
// ======================================================================================

bool IsWs(char32_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0 || c == 0x3000; }
bool IsAsciiPunct(char32_t c) { return c < 128 && std::ispunct(static_cast<int>(c)); }
bool IsPunct(char32_t c) {
    return IsAsciiPunct(c) || (c >= 0x2010 && c <= 0x2027) || (c >= 0x3001 && c <= 0x303F) || (c >= 0xFF01 && c <= 0xFF0F);
}
bool IsAlnum(char32_t c) { return c >= 128 ? !IsWs(c) && !IsPunct(c) : std::isalnum(static_cast<int>(c)) != 0; }

std::string Trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}

bool StartsWith(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }

std::string PercentDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out.push_back(static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string PercentEncodePath(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (c == ' ' || c == '(' || c == ')' || c == '%' || c == '<' || c == '>' || c == '"' || c == '\\' || c < 0x20) {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

// ======================================================================================
// Inline parsing: markdown text -> characters with formatting
// ======================================================================================

struct Tok {
    enum Kind { Ch, Delim, Open, Close } kind = Ch;
    char32_t ch = 0;
    uint16_t flags = 0;  // Ch: formatting that is already known (code spans)
    // Delim
    int count = 0, orig = 0;
    bool can_open = false, can_close = false;
    // Open / Close tags
    uint16_t tag_flag = 0;  // a Flag value, or 0
    int tag_size = 0;       // font size tags
    std::string url;        // link tags
    bool is_link = false;
};

struct TagInfo {
    const char* open;
    const char* close;
    uint16_t flag;
};
const TagInfo kTags[] = {
    {"<u>", "</u>", kUnderline},        {"<mark>", "</mark>", kHighlight}, {"<s>", "</s>", kStrike},
    {"<del>", "</del>", kStrike},       {"<strike>", "</strike>", kStrike}, {"<b>", "</b>", kBold},
    {"<strong>", "</strong>", kBold},   {"<i>", "</i>", kItalic},          {"<em>", "</em>", kItalic},
};

bool MatchAt(const std::u32string& s, size_t i, const char* lit) {
    size_t n = std::strlen(lit);
    if (i + n > s.size()) return false;
    for (size_t k = 0; k < n; ++k) {
        char32_t c = s[i + k];
        if (c < 128) c = static_cast<char32_t>(std::tolower(static_cast<int>(c)));
        if (c != static_cast<char32_t>(static_cast<unsigned char>(lit[k]))) return false;
    }
    return true;
}

bool FindLater(const std::u32string& s, size_t from, const char* lit) {
    for (size_t i = from; i < s.size(); ++i) if (MatchAt(s, i, lit)) return true;
    return false;
}

// <span style="font-size: 20px"> at s[i]; returns tag length and the size, or 0.
size_t ParseSpanOpen(const std::u32string& s, size_t i, int* size) {
    if (!MatchAt(s, i, "<span")) return 0;
    size_t end = i;
    while (end < s.size() && s[end] != U'>') ++end;
    if (end >= s.size()) return 0;
    std::string tag;
    for (size_t k = i; k < end; ++k) tag.push_back(s[k] < 128 ? static_cast<char>(std::tolower(static_cast<int>(s[k]))) : '?');
    size_t fs = tag.find("font-size");
    if (fs == std::string::npos) return 0;
    size_t colon = tag.find(':', fs);
    if (colon == std::string::npos) return 0;
    double v = std::atof(tag.c_str() + colon + 1);
    if (tag.find("pt", colon) != std::string::npos && tag.find("pt", colon) < tag.size()) v *= 4.0 / 3.0;
    if (v < 6.0 || v > 120.0) return 0;
    *size = static_cast<int>(v + 0.5);
    return end - i + 1;
}

// [text](url) starting at s[i]: returns the index of ']' and the index just past ')'.
bool FindLink(const std::u32string& s, size_t i, size_t* close_br, size_t* after, std::string* url) {
    int depth = 0;
    size_t j = i;
    for (; j < s.size(); ++j) {
        if (s[j] == U'\\') { ++j; continue; }
        if (s[j] == U'[') ++depth;
        else if (s[j] == U']') { if (--depth == 0) break; }
        else if (s[j] == U'\n') return false;
    }
    if (j >= s.size() || j + 1 >= s.size() || s[j + 1] != U'(') return false;
    size_t k = j + 2;
    int pd = 1;
    std::u32string u;
    for (; k < s.size(); ++k) {
        if (s[k] == U'(') ++pd;
        else if (s[k] == U')') { if (--pd == 0) break; }
        else if (s[k] == U'\n') return false;
        u.push_back(s[k]);
    }
    if (k >= s.size()) return false;
    std::string target = Trim(ToUtf8(u));
    // [text](url "title"): drop the title
    size_t q = target.find(" \"");
    if (q != std::string::npos) target = target.substr(0, q);
    if (target.size() > 1 && target.front() == '<' && target.back() == '>') target = target.substr(1, target.size() - 2);
    *close_br = j;
    *after = k + 1;
    *url = target;
    return true;
}

void ParseInline(const std::u32string& s, Block& out) {
    std::vector<Tok> toks;
    struct LinkEnd { size_t close_br, after; };
    std::vector<LinkEnd> link_stack;
    int open_count[16] = {0};  // per kTags index; span uses slot 15

    auto push_char = [&](char32_t c, uint16_t flags = 0) {
        Tok t;
        t.kind = Tok::Ch;
        t.ch = c;
        t.flags = flags;
        toks.push_back(t);
    };

    size_t i = 0;
    while (i < s.size()) {
        if (!link_stack.empty() && i == link_stack.back().close_br) {
            Tok t;
            t.kind = Tok::Close;
            t.is_link = true;
            toks.push_back(t);
            i = link_stack.back().after;
            link_stack.pop_back();
            continue;
        }
        const char32_t c = s[i];

        if (c == U'\\' && i + 1 < s.size() && s[i + 1] < 128 && IsAsciiPunct(s[i + 1])) {
            push_char(s[i + 1]);
            i += 2;
            continue;
        }
        if (c == U'`') {
            size_t n = 0;
            while (i + n < s.size() && s[i + n] == U'`') ++n;
            size_t j = i + n;
            bool found = false;
            while (j < s.size()) {
                if (s[j] != U'`') { ++j; continue; }
                size_t m = 0;
                while (j + m < s.size() && s[j + m] == U'`') ++m;
                if (m == n) { found = true; break; }
                j += m;
            }
            if (found) {
                std::u32string content = s.substr(i + n, j - (i + n));
                for (char32_t& ch : content) if (ch == U'\n') ch = U' ';
                if (content.size() >= 2 && content.front() == U' ' && content.back() == U' ' &&
                    content.find_first_not_of(U' ') != std::u32string::npos)
                    content = content.substr(1, content.size() - 2);
                for (char32_t ch : content) push_char(ch, kCode);
                i = j + n;
            } else {
                for (size_t k = 0; k < n; ++k) push_char(U'`');
                i += n;
            }
            continue;
        }
        if (c == U'[') {
            if (i + 1 < s.size() && s[i + 1] == U'[') {  // [[wikilink]] stays as plain text
                size_t e = i + 2;
                while (e + 1 < s.size() && !(s[e] == U']' && s[e + 1] == U']') && s[e] != U'\n') ++e;
                if (e + 1 < s.size() && s[e] == U']' && s[e + 1] == U']') {
                    for (size_t k = i; k < e + 2; ++k) push_char(s[k]);
                    i = e + 2;
                    continue;
                }
            } else {
                size_t close_br, after;
                std::string url;
                if (FindLink(s, i, &close_br, &after, &url)) {
                    Tok t;
                    t.kind = Tok::Open;
                    t.is_link = true;
                    t.url = url;
                    toks.push_back(t);
                    link_stack.push_back({close_br, after});
                    ++i;
                    continue;
                }
            }
            push_char(c);
            ++i;
            continue;
        }
        if (c == U'<') {
            bool handled = false;
            if (MatchAt(s, i, "<br>") || MatchAt(s, i, "<br/>") || MatchAt(s, i, "<br />")) {
                push_char(U'\n');
                i += MatchAt(s, i, "<br>") ? 4 : (MatchAt(s, i, "<br/>") ? 5 : 6);
                continue;
            }
            for (size_t t = 0; t < sizeof(kTags) / sizeof(kTags[0]) && !handled; ++t) {
                if (MatchAt(s, i, kTags[t].open) && FindLater(s, i + std::strlen(kTags[t].open), kTags[t].close)) {
                    Tok tk;
                    tk.kind = Tok::Open;
                    tk.tag_flag = kTags[t].flag;
                    toks.push_back(tk);
                    ++open_count[t];
                    i += std::strlen(kTags[t].open);
                    handled = true;
                } else if (MatchAt(s, i, kTags[t].close) && open_count[t] > 0) {
                    Tok tk;
                    tk.kind = Tok::Close;
                    tk.tag_flag = kTags[t].flag;
                    toks.push_back(tk);
                    --open_count[t];
                    i += std::strlen(kTags[t].close);
                    handled = true;
                }
            }
            if (!handled) {
                int sz = 0;
                if (size_t n = ParseSpanOpen(s, i, &sz); n && FindLater(s, i + n, "</span>")) {
                    Tok tk;
                    tk.kind = Tok::Open;
                    tk.tag_size = sz;
                    toks.push_back(tk);
                    ++open_count[15];
                    i += n;
                    handled = true;
                } else if (MatchAt(s, i, "</span>") && open_count[15] > 0) {
                    Tok tk;
                    tk.kind = Tok::Close;
                    tk.tag_size = 1;
                    toks.push_back(tk);
                    --open_count[15];
                    i += 7;
                    handled = true;
                }
            }
            if (handled) continue;
            push_char(c);
            ++i;
            continue;
        }
        if (c == U'*' || c == U'_' || c == U'~' || c == U'=') {
            size_t n = 0;
            while (i + n < s.size() && s[i + n] == c) ++n;
            if ((c == U'~' || c == U'=') && n != 2) {
                for (size_t k = 0; k < n; ++k) push_char(c);
                i += n;
                continue;
            }
            const char32_t prev = i == 0 ? U' ' : s[i - 1];
            const char32_t next = i + n >= s.size() ? U' ' : s[i + n];
            const bool left = !IsWs(next) && (!IsPunct(next) || IsWs(prev) || IsPunct(prev));
            const bool right = !IsWs(prev) && (!IsPunct(prev) || IsWs(next) || IsPunct(next));
            Tok t;
            t.kind = Tok::Delim;
            t.ch = c;
            t.count = t.orig = static_cast<int>(n);
            if (c == U'_') {
                t.can_open = left && (!right || IsPunct(prev));
                t.can_close = right && (!left || IsPunct(next));
            } else {
                t.can_open = left;
                t.can_close = right;
            }
            toks.push_back(t);
            i += n;
            continue;
        }
        push_char(c);
        ++i;
    }
    // ---- resolve emphasis (the CommonMark delimiter-stack algorithm) ----
    struct Match { size_t open, close; uint16_t flag; };
    std::vector<Match> matches;
    std::vector<size_t> openers;
    for (size_t ti = 0; ti < toks.size(); ++ti) {
        Tok& c = toks[ti];
        if (c.kind != Tok::Delim) continue;
        if (c.can_close) {
            while (c.count > 0) {
                int found = -1;
                for (int si = static_cast<int>(openers.size()) - 1; si >= 0; --si) {
                    Tok& o = toks[openers[static_cast<size_t>(si)]];
                    if (o.ch != c.ch || o.count == 0) continue;
                    if (c.ch == U'~' || c.ch == U'=') { found = si; break; }
                    if ((o.can_close || c.can_open) && (o.orig + c.orig) % 3 == 0 && !(o.orig % 3 == 0 && c.orig % 3 == 0)) continue;
                    found = si;
                    break;
                }
                if (found < 0) break;
                Tok& o = toks[openers[static_cast<size_t>(found)]];
                int use = (c.ch == U'*' || c.ch == U'_') ? ((o.count >= 2 && c.count >= 2) ? 2 : 1) : 2;
                uint16_t flag = c.ch == U'~' ? kStrike : c.ch == U'=' ? kHighlight : (use == 2 ? kBold : kItalic);
                matches.push_back({openers[static_cast<size_t>(found)], ti, flag});
                o.count -= use;
                c.count -= use;
                openers.resize(static_cast<size_t>(found) + 1);
                if (o.count == 0) openers.pop_back();
            }
        }
        if (c.count > 0 && c.can_open) openers.push_back(ti);
    }

    // ---- emit characters ----
    out.text.clear();
    out.fmt.clear();
    out.links.clear();
    std::vector<size_t> out_start(toks.size(), 0);
    struct TagRange { size_t start; uint16_t flag; int size; int link; };
    std::vector<TagRange> tag_stack;
    for (size_t ti = 0; ti < toks.size(); ++ti) {
        const Tok& t = toks[ti];
        out_start[ti] = out.text.size();
        switch (t.kind) {
            case Tok::Ch:
                out.text.push_back(t.ch);
                out.fmt.push_back(Fmt{t.flags, 0, 0});
                break;
            case Tok::Delim:
                for (int k = 0; k < t.count; ++k) { out.text.push_back(t.ch); out.fmt.push_back(Fmt{}); }
                break;
            case Tok::Open: {
                TagRange r{out.text.size(), t.tag_flag, t.tag_size, 0};
                if (t.is_link) r.link = static_cast<int>(LinkSlot(out, t.url));
                tag_stack.push_back(r);
                break;
            }
            case Tok::Close:
                // Close the innermost open tag of the same kind.
                for (size_t k = tag_stack.size(); k-- > 0;) {
                    const TagRange& r = tag_stack[k];
                    const bool same = t.is_link ? r.link != 0 : (t.tag_size ? r.size != 0 : (r.flag == t.tag_flag && r.link == 0 && r.size == 0));
                    if (!same) continue;
                    for (size_t p = r.start; p < out.text.size(); ++p) {
                        out.fmt[p].flags |= r.flag;
                        if (r.size) out.fmt[p].size = static_cast<uint8_t>(r.size);
                        if (r.link) out.fmt[p].link = static_cast<uint16_t>(r.link);
                    }
                    tag_stack.erase(tag_stack.begin() + static_cast<std::ptrdiff_t>(k));
                    break;
                }
                break;
        }
    }
    for (const Match& m : matches) {
        size_t a = out_start[m.open] + static_cast<size_t>(toks[m.open].count);
        size_t b = out_start[m.close];
        for (size_t p = a; p < b && p < out.fmt.size(); ++p) out.fmt[p].flags |= m.flag;
    }
}

// ======================================================================================
// Block parsing
// ======================================================================================

int LeadingWidth(const std::string& line) {
    int w = 0;
    for (char c : line) {
        if (c == ' ') ++w;
        else if (c == '\t') w += 4;
        else break;
    }
    return w;
}

bool IsRuleLine(const std::string& t) {
    if (t.size() < 3) return false;
    char c = t[0];
    if (c != '-' && c != '*' && c != '_') return false;
    int n = 0;
    for (char x : t) {
        if (x == c) ++n;
        else if (x != ' ') return false;
    }
    return n >= 3;
}

struct ListLine {
    bool ok = false;
    int width = 0;
    BlockType type = BlockType::Bullet;
    int number = 1;
    bool checked = false;
    std::string content;
};

ListLine ParseListLine(const std::string& line) {
    ListLine r;
    int w = LeadingWidth(line);
    size_t p = 0;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    if (p >= line.size()) return r;
    size_t q = p;
    if (line[p] == '-' || line[p] == '*' || line[p] == '+') {
        q = p + 1;
        r.type = BlockType::Bullet;
    } else if (std::isdigit(static_cast<unsigned char>(line[p]))) {
        while (q < line.size() && std::isdigit(static_cast<unsigned char>(line[q]))) ++q;
        if (q - p > 9 || q >= line.size() || (line[q] != '.' && line[q] != ')')) return r;
        r.number = std::atoi(line.substr(p, q - p).c_str());
        r.type = BlockType::Numbered;
        ++q;
    } else {
        return r;
    }
    if (q < line.size() && line[q] != ' ' && line[q] != '\t') return r;
    if (q >= line.size()) { r.ok = true; r.width = w; return r; }
    while (q < line.size() && (line[q] == ' ' || line[q] == '\t')) ++q;
    std::string rest = line.substr(q);
    if (r.type == BlockType::Bullet && rest.size() >= 3 && rest[0] == '[' && (rest[1] == ' ' || rest[1] == 'x' || rest[1] == 'X') &&
        rest[2] == ']' && (rest.size() == 3 || rest[3] == ' ')) {
        r.type = BlockType::Todo;
        r.checked = rest[1] != ' ';
        rest = rest.size() > 4 ? rest.substr(4) : "";
    }
    r.ok = true;
    r.width = w;
    r.content = rest;
    return r;
}


// ---- GFM pipe tables -----------------------------------------------------------------------------------------------
// Splits one table row into cell strings: optional outer pipes, `\|` is a literal pipe.
std::vector<std::string> SplitTableRow(const std::string& line) {
    std::string t = Trim(line);
    std::vector<std::string> cells;
    std::string cur;
    for (size_t i = 0; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '\\' && i + 1 < t.size() && t[i + 1] == '|') { cur += '|'; ++i; continue; }
        if (c == '|') { cells.push_back(Trim(cur)); cur.clear(); continue; }
        cur += c;
    }
    cells.push_back(Trim(cur));
    if (!t.empty() && t.front() == '|' && !cells.empty()) cells.erase(cells.begin());
    if (!t.empty() && t.back() == '|' && !(t.size() >= 2 && t[t.size() - 2] == '\\') && !cells.empty()) cells.pop_back();
    return cells;
}

// "| :--- | :---: | ---: |" -> alignments; false when the line is not a separator row.
bool ParseTableSeparator(const std::string& line, std::vector<uint8_t>* align) {
    const std::string t = Trim(line);
    if (t.find('-') == std::string::npos) return false;
    for (char c : t) if (c != '|' && c != '-' && c != ':' && c != ' ' && c != '\t') return false;
    const std::vector<std::string> cells = SplitTableRow(t);
    if (cells.empty()) return false;
    align->clear();
    for (const std::string& c : cells) {
        if (c.empty()) return false;
        const bool left = c.front() == ':', right = c.back() == ':';
        size_t dashes = 0;
        for (char ch : c) if (ch == '-') ++dashes;
        if (dashes == 0 || dashes + (left ? 1 : 0) + (right ? 1 : 0) != c.size()) return false;
        align->push_back(left && right ? 2 : right ? 3 : left ? 1 : 0);
    }
    return true;
}

bool IsRawStart(const std::string& t) {
    if (t.empty()) return false;
    if (t[0] == '|') return true;
    if (StartsWith(t, "$$")) return true;
    if (t[0] != '<') return false;
    static const char* names[] = {"<div", "<table", "<details", "<summary", "<p>", "<p ", "<pre", "<!--", "<img", "<iframe",
                                  "<video", "<audio", "<center", "<figure", "<aside", "<section", "<svg", "<hr", "<script", "<style"};
    std::string low;
    for (size_t i = 0; i < t.size() && i < 12; ++i) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(t[i]))));
    for (const char* n : names) if (StartsWith(low, n)) return true;
    return false;
}

// ![alt](src) or ![[file|width]] occupying the whole line.
bool ParseImageLine(const std::string& t, Block* b) {
    if (t.size() < 5 || t[0] != '!' || t[1] != '[') return false;
    if (t[2] == '[') {
        if (t.size() < 6 || t.substr(t.size() - 2) != "]]") return false;
        std::string inner = t.substr(3, t.size() - 5);
        if (inner.find("]]") != std::string::npos || inner.find('\n') != std::string::npos) return false;
        size_t bar = inner.find('|');
        b->src = Trim(inner.substr(0, bar));
        b->wiki_embed = true;
        if (bar != std::string::npos) {
            std::string tail = Trim(inner.substr(bar + 1));
            b->width = std::atoi(tail.c_str());
        }
        return !b->src.empty();
    }
    std::u32string u = ToU32(t);
    size_t close_br, after;
    std::string url;
    if (!FindLink(u, 1, &close_br, &after, &url) || after != u.size()) return false;
    std::string alt = ToUtf8(u, 2, close_br);
    size_t bar = alt.rfind('|');
    if (bar != std::string::npos) {
        std::string tail = Trim(alt.substr(bar + 1));
        bool digits = !tail.empty() && tail.find_first_not_of("0123456789") == std::string::npos;
        if (digits) { b->width = std::atoi(tail.c_str()); alt = alt.substr(0, bar); }
    }
    b->alt = alt;
    b->src = PercentDecode(url);
    return !b->src.empty();
}

}  // namespace

Doc ParseMarkdown(const std::string& source) {
    Doc doc;
    std::string src;
    src.reserve(source.size());
    for (size_t i = 0; i < source.size(); ++i) {
        if (source[i] == '\r') { if (i + 1 < source.size() && source[i + 1] == '\n') continue; src.push_back('\n'); }
        else src.push_back(source[i]);
    }
    if (src.size() >= 3 && src.compare(0, 3, "\xEF\xBB\xBF") == 0) src.erase(0, 3);

    std::vector<std::string> lines;
    {
        size_t start = 0;
        while (start <= src.size()) {
            size_t nl = src.find('\n', start);
            if (nl == std::string::npos) { if (start < src.size()) lines.push_back(src.substr(start)); break; }
            lines.push_back(src.substr(start, nl - start));
            start = nl + 1;
        }
    }

    size_t li = 0;
    // YAML front matter
    if (!lines.empty() && Trim(lines[0]) == "---") {
        for (size_t k = 1; k < lines.size() && k < 400; ++k) {
            std::string t = Trim(lines[k]);
            if (t == "---" || t == "...") {
                for (size_t m = 0; m <= k; ++m) doc.frontmatter += lines[m] + "\n";
                li = k + 1;
                break;
            }
        }
    }

    std::vector<std::string> para;  // accumulating paragraph lines
    std::vector<int> indent_stack;  // leading widths of the open list nesting
    bool last_was_list_line = false;

    auto parse_text_block = [&](Block& b, const std::string& text) {
        ParseInline(ToU32(text), b);
        if (b.fmt.size() != b.text.size()) b.fmt.resize(b.text.size());
    };

    auto flush_para = [&]() {
        if (para.empty()) return;
        std::string joined;
        for (size_t i = 0; i < para.size(); ++i) {
            std::string l = para[i];
            size_t b0 = 0;
            while (b0 < l.size() && (l[b0] == ' ' || l[b0] == '\t')) ++b0;
            l = l.substr(b0);
            size_t e = l.size();
            while (e > 0 && l[e - 1] == ' ') --e;
            l = l.substr(0, e);
            if (!l.empty() && l.back() == '\\' && (l.size() < 2 || l[l.size() - 2] != '\\')) l.pop_back();
            if (i) joined += '\n';
            joined += l;
        }
        Block b;
        if (joined == "<br>" || joined == "<br/>") {
            doc.blocks.push_back(MakeParagraph());
        } else {
            parse_text_block(b, joined);
            doc.blocks.push_back(std::move(b));
        }
        para.clear();
    };

    for (; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        const std::string t = Trim(line);

        if (t.empty()) {
            flush_para();
            last_was_list_line = false;
            continue;
        }

        // fenced code
        if (StartsWith(t, "```") || StartsWith(t, "~~~")) {
            flush_para();
            const char fence = t[0];
            size_t n = 0;
            while (n < t.size() && t[n] == fence) ++n;
            Block b;
            b.type = BlockType::Code;
            b.lang = Trim(t.substr(n));
            std::string body;
            bool first = true;
            for (++li; li < lines.size(); ++li) {
                std::string tt = Trim(lines[li]);
                size_t m = 0;
                while (m < tt.size() && tt[m] == fence) ++m;
                if (m >= n && m == tt.size()) break;
                if (!first) body += '\n';
                body += lines[li];
                first = false;
            }
            b.text = ToU32(body);
            b.fmt.assign(b.text.size(), Fmt{});
            doc.blocks.push_back(std::move(b));
            last_was_list_line = false;
            continue;
        }

        // heading
        if (t[0] == '#') {
            size_t n = 0;
            while (n < t.size() && t[n] == '#') ++n;
            if (n <= 6 && (n == t.size() || t[n] == ' ' || t[n] == '\t')) {
                flush_para();
                std::string content = Trim(t.substr(n));
                size_t e = content.size();
                while (e > 0 && content[e - 1] == '#') --e;
                if (e < content.size() && (e == 0 || content[e - 1] == ' ')) content = Trim(content.substr(0, e));
                Block b;
                b.type = BlockType::Heading;
                b.level = static_cast<int>(n);
                parse_text_block(b, content);
                doc.blocks.push_back(std::move(b));
                last_was_list_line = false;
                continue;
            }
        }

        if (IsRuleLine(t)) {
            flush_para();
            Block b;
            b.type = BlockType::Rule;
            doc.blocks.push_back(std::move(b));
            last_was_list_line = false;
            continue;
        }

        // image on its own line
        if (t[0] == '!') {
            Block img;
            img.type = BlockType::Image;
            if (ParseImageLine(t, &img)) {
                flush_para();
                doc.blocks.push_back(std::move(img));
                last_was_list_line = false;
                continue;
            }
        }

        // quote
        if (t[0] == '>' && LeadingWidth(line) < 4) {
            flush_para();
            std::string content = t.substr(1);
            if (!content.empty() && content[0] == ' ') content = content.substr(1);
            Block b;
            b.type = BlockType::Quote;
            parse_text_block(b, content);
            doc.blocks.push_back(std::move(b));
            last_was_list_line = false;
            continue;
        }

        // list item
        if (ListLine ll = ParseListLine(line); ll.ok) {
            flush_para();
            while (!indent_stack.empty() && ll.width < indent_stack.back()) indent_stack.pop_back();
            if (indent_stack.empty() || ll.width > indent_stack.back()) indent_stack.push_back(ll.width);
            Block b;
            b.type = ll.type;
            b.checked = ll.checked;
            b.level = ll.type == BlockType::Numbered ? std::max(1, ll.number) : 1;
            b.indent = std::min(static_cast<int>(indent_stack.size()) - 1, 8);
            parse_text_block(b, ll.content);
            doc.blocks.push_back(std::move(b));
            last_was_list_line = true;
            continue;
        }

        // GFM table: a header row followed by a separator row
        if (t.find('|') != std::string::npos && li + 1 < lines.size()) {
            std::vector<uint8_t> align;
            const std::vector<std::string> head = SplitTableRow(t);
            if (ParseTableSeparator(lines[li + 1], &align) && head.size() == align.size() && !head.empty() && head.size() <= 30) {
                flush_para();
                Block b = MakeTable(1, static_cast<int>(head.size()));
                b.align = align;
                for (size_t c = 0; c < head.size(); ++c) b.cells[0][c] = ToU32(head[c]);
                li += 1;
                while (li + 1 < lines.size() && !Trim(lines[li + 1]).empty() && lines[li + 1].find('|') != std::string::npos) {
                    ++li;
                    std::vector<std::string> row = SplitTableRow(lines[li]);
                    row.resize(head.size());
                    std::vector<std::u32string> cells;
                    for (const std::string& c : row) cells.push_back(ToU32(c));
                    b.cells.push_back(std::move(cells));
                }
                doc.blocks.push_back(std::move(b));
                last_was_list_line = false;
                continue;
            }
        }

        // raw html / table / math
        if (IsRawStart(t)) {
            flush_para();
            Block b;
            b.type = BlockType::Raw;
            std::string body = lines[li];
            const bool comment = StartsWith(t, "<!--");
            const bool math = StartsWith(t, "$$");
            bool closed = comment ? t.find("-->") != std::string::npos : (math && t.size() > 2 && t.find("$$", 2) != std::string::npos);
            while (!closed && li + 1 < lines.size()) {
                const std::string& nx = lines[li + 1];
                const std::string nt_ = Trim(nx);
                if (!comment && !math && nt_.empty()) break;
                ++li;
                body += "\n" + nx;
                if (comment && nx.find("-->") != std::string::npos) closed = true;
                if (math && nt_.find("$$") != std::string::npos) closed = true;
            }
            b.text = ToU32(body);
            b.fmt.assign(b.text.size(), Fmt{});
            doc.blocks.push_back(std::move(b));
            last_was_list_line = false;
            continue;
        }

        // an indented line right after a list item continues that item
        if (para.empty() && last_was_list_line && LeadingWidth(line) >= 2 && !doc.blocks.empty() && doc.blocks.back().IsList()) {
            Block& prev = doc.blocks.back();
            Block extra;
            parse_text_block(extra, t);
            prev.text.push_back(U'\n');
            prev.fmt.push_back(Fmt{});
            for (size_t k = 0; k < extra.text.size(); ++k) {
                prev.text.push_back(extra.text[k]);
                Fmt f = extra.fmt[k];
                if (f.link) f.link = LinkSlot(prev, extra.links[f.link - 1]);
                prev.fmt.push_back(f);
            }
            continue;
        }

        indent_stack.clear();
        last_was_list_line = false;
        para.push_back(line);
    }
    flush_para();

    // The caret needs somewhere to sit after a trailing divider / image / code block.
    if (doc.blocks.empty() || doc.blocks.back().IsAtomic() || doc.blocks.back().type == BlockType::Code ||
        doc.blocks.back().type == BlockType::Raw)
        doc.blocks.push_back(MakeParagraph());
    return doc;
}

// ======================================================================================
// Writing
// ======================================================================================

namespace {

struct Layer {
    int kind;  // 0 link, 1 size, 2 underline, 3 highlight, 4 strike, 5 bold, 6 italic
    int val;
    char marker = '*';
    bool operator==(const Layer& o) const { return kind == o.kind && val == o.val; }
};

bool LitAt(const std::u32string& t, size_t i, const char* lit) { return MatchAt(t, i, lit); }

bool NeedsEscapeInline(const std::u32string& t, size_t i) {
    const char32_t c = t[i];
    const char32_t prev = i == 0 ? U'\n' : t[i - 1];
    const char32_t next = i + 1 >= t.size() ? U'\n' : t[i + 1];
    switch (c) {
        case U'\\': return next < 128 && (IsAsciiPunct(next) || next == U'\n');
        case U'`': return true;
        case U'*': return !(IsWs(prev) && IsWs(next));
        case U'_': return !(IsAlnum(prev) && IsAlnum(next));
        case U'~': return prev == U'~' || next == U'~';
        case U'=': return prev == U'=' || next == U'=';
        case U'<': {
            static const char* ours[] = {"<u>", "</u>", "<span", "</span>", "<mark>", "</mark>", "<br", "<s>", "</s>", "<b>", "</b>",
                                         "<i>", "</i>", "<em>", "</em>", "<strong>", "</strong>", "<del>", "</del>"};
            for (const char* o : ours) if (LitAt(t, i, o)) return true;
            return false;
        }
        default: return false;
    }
}

// Index of a character at the start of the line (given by [ls, le)) that must be escaped so the line is
// not read back as another kind of block, or npos.
size_t LineStartEscape(const std::u32string& t, size_t ls, size_t le) {
    size_t p = ls;
    if (p >= le) return std::u32string::npos;
    const char32_t c = t[p];
    auto at = [&](size_t k) { return k < le ? t[k] : U'\0'; };
    if (c == U'#') {
        size_t n = 0;
        while (p + n < le && t[p + n] == U'#') ++n;
        if (n <= 6 && (p + n == le || at(p + n) == U' ')) return p;
    }
    if (c == U'>' || c == U'|') return p;
    if ((c == U'-' || c == U'+') && (p + 1 == le || at(p + 1) == U' ')) return p;
    if (c == U'-' || c == U'_') {
        bool all = true;
        size_t n = 0;
        for (size_t k = p; k < le; ++k) { if (t[k] == c) ++n; else if (t[k] != U' ') all = false; }
        if (all && n >= 3) return p;
    }
    if (c == U'$' && at(p + 1) == U'$') return p;
    if (c >= U'0' && c <= U'9') {
        size_t k = p;
        while (k < le && t[k] >= U'0' && t[k] <= U'9') ++k;
        if (k < le && (t[k] == U'.' || t[k] == U')') && (k + 1 == le || at(k + 1) == U' ')) return k;
    }
    if (c == U'<') {
        std::string head;
        for (size_t k = p; k < le && k < p + 12; ++k) head.push_back(t[k] < 128 ? static_cast<char>(t[k]) : '?');
        if (IsRawStart(head)) return p;
    }
    if (c == U'!' && at(p + 1) == U'[') return p;
    return std::u32string::npos;
}

std::string EscapeUrl(const std::string& s) { return PercentEncodePath(s); }

void Marker(const Layer& l, bool open, const Block& b, std::string& out) {
    switch (l.kind) {
        case 0: if (open) out += "["; else out += "](" + EscapeUrl(l.val >= 1 && l.val <= static_cast<int>(b.links.size()) ? b.links[static_cast<size_t>(l.val) - 1] : "") + ")"; break;
        case 1: if (open) out += "<span style=\"font-size:" + std::to_string(l.val) + "px\">"; else out += "</span>"; break;
        case 2: out += open ? "<u>" : "</u>"; break;
        case 3: out += "=="; break;
        case 4: out += "~~"; break;
        case 5: out += "**"; break;
        case 6: out += l.marker; break;
    }
}

// Inline markdown for a text block's characters (soft line breaks stay '\n').
std::string WriteInline(const Block& b) {
    const size_t n = b.text.size();
    if (n == 0) return "";
    std::vector<uint16_t> ef(n);
    for (size_t i = 0; i < n; ++i) ef[i] = b.fmt[i].flags;

    // Emphasis markers must touch a non-space character: pull spaces at the edges of a run out of it.
    const uint16_t kTrim = kBold | kItalic | kStrike | kHighlight;
    for (uint16_t flag : {static_cast<uint16_t>(kBold), static_cast<uint16_t>(kItalic), static_cast<uint16_t>(kStrike), static_cast<uint16_t>(kHighlight)}) {
        if (!(kTrim & flag)) continue;
        size_t i = 0;
        while (i < n) {
            if (!(ef[i] & flag)) { ++i; continue; }
            size_t j = i;
            while (j < n && (ef[j] & flag)) ++j;
            size_t a = i, e = j;
            while (a < e && IsWs(b.text[a])) { ef[a] &= static_cast<uint16_t>(~flag); ++a; }
            while (e > a && IsWs(b.text[e - 1])) { ef[e - 1] &= static_cast<uint16_t>(~flag); --e; }
            i = j;
        }
    }

    // Which characters need a backslash (inline specials + line-start specials).
    std::vector<uint8_t> esc(n, 0);
    for (size_t i = 0; i < n; ++i) if (!(ef[i] & kCode) && NeedsEscapeInline(b.text, i)) esc[i] = 1;
    std::vector<uint8_t> nbsp(n, 0);
    for (size_t ls = 0; ls <= n;) {
        size_t le = ls;
        while (le < n && b.text[le] != U'\n') ++le;
        size_t k = ls;
        while (k < le && b.text[k] == U' ') { nbsp[k] = 1; ++k; }
        if (k < le && !(ef[k] & kCode)) {
            size_t p = LineStartEscape(b.text, k, le);
            if (p != std::u32string::npos) esc[p] = 1;
        }
        if (le >= n) break;
        ls = le + 1;
    }

    auto desired_for = [&](size_t i) {
        std::vector<Layer> d;
        const Fmt& f = b.fmt[i];
        if (f.link) d.push_back({0, f.link});
        if (f.size) d.push_back({1, f.size});
        if (ef[i] & kUnderline) d.push_back({2, 0});
        if (ef[i] & kHighlight) d.push_back({3, 0});
        if (ef[i] & kStrike) d.push_back({4, 0});
        if (ef[i] & kBold) d.push_back({5, 0});
        if (ef[i] & kItalic) d.push_back({6, 0});
        return d;
    };

    std::string out;
    std::vector<Layer> stack;

    size_t i = 0;
    while (i < n) {
        std::vector<Layer> want = desired_for(i);
        const bool code = (ef[i] & kCode) != 0;
        size_t common = 0;
        while (common < stack.size() && common < want.size() && stack[common] == want[common]) ++common;
        const bool closing = stack.size() > common;
        for (size_t k = stack.size(); k-- > common;) Marker(stack[k], false, b, out);
        stack.resize(common);
        // "*a*" directly followed by an italic "*b*" would read as one run of asterisks: use _ for the second.
        const bool star_closed = closing && !out.empty() && out.back() == '*';
        for (size_t k = common; k < want.size(); ++k) {
            Layer l = want[k];
            if (l.kind == 6 && star_closed && k == common) l.marker = '_';
            Marker(l, true, b, out);
            stack.push_back(l);
        }
        if (code) {
            size_t j = i;
            while (j < n && (ef[j] & kCode) && desired_for(j) == want) ++j;
            std::string body = ToUtf8(b.text, i, j);
            size_t longest = 0, run = 0;
            for (char ch : body) { if (ch == '`') { ++run; longest = std::max(longest, run); } else run = 0; }
            std::string fence(longest + 1, '`');
            const bool pad = !body.empty() && (body.front() == '`' || body.back() == '`' || (body.front() == ' ' && body.back() == ' '));
            out += fence + (pad ? " " : "") + body + (pad ? " " : "") + fence;
            i = j;
            continue;
        }
        char32_t c = b.text[i];
        if (c == U'\n') {
            // a soft line break must not leave trailing spaces behind
            while (!out.empty() && out.back() == ' ') out.pop_back();
            out += '\n';
        } else if (nbsp[i]) {
            AppendUtf8(0xA0, out);
        } else {
            if (esc[i]) out += '\\';
            if (c == U']' && !stack.empty() && stack.front().kind == 0) out += '\\';
            AppendUtf8(c, out);
        }
        ++i;
    }
    for (size_t k = stack.size(); k-- > 0;) Marker(stack[k], false, b, out);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string Indented(const std::string& text, const std::string& first, const std::string& rest) {
    std::string out;
    size_t start = 0;
    bool firstline = true;
    while (true) {
        size_t nl = text.find('\n', start);
        std::string l = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        out += (firstline ? first : rest) + l;
        firstline = false;
        if (nl == std::string::npos) break;
        out += '\n';
        start = nl + 1;
    }
    return out;
}

}  // namespace

std::string WriteMarkdown(const Doc& doc) {
    std::string out = doc.frontmatter;
    std::vector<std::string> chunks;  // one per block
    std::vector<bool> tight;          // no blank line before this chunk
    const std::vector<int> numbers = NumberingFor(doc);

    // Ignore a run of empty paragraphs at the very end (they only exist so the caret has somewhere to go).
    size_t count = doc.blocks.size();
    while (count > 0 && doc.blocks[count - 1].type == BlockType::Paragraph && doc.blocks[count - 1].text.empty()) --count;

    for (size_t i = 0; i < count; ++i) {
        const Block& b = doc.blocks[i];
        std::string s;
        bool is_tight = false;
        const Block* prev = i > 0 ? &doc.blocks[i - 1] : nullptr;
        switch (b.type) {
            case BlockType::Paragraph:
                s = b.text.empty() ? "<br>" : WriteInline(b);
                break;
            case BlockType::Heading: {
                Block copy = b;
                for (char32_t& c : copy.text) if (c == U'\n') c = U' ';
                s = std::string(static_cast<size_t>(std::clamp(b.level, 1, 6)), '#') + " " + WriteInline(copy);
                break;
            }
            case BlockType::Bullet:
            case BlockType::Numbered:
            case BlockType::Todo: {
                std::string tabs(static_cast<size_t>(std::clamp(b.indent, 0, 12)), '\t');
                std::string marker = b.type == BlockType::Bullet ? "- " : b.type == BlockType::Todo ? (b.checked ? "- [x] " : "- [ ] ") : std::to_string(numbers[i]) + ". ";
                s = Indented(WriteInline(b), tabs + marker, tabs + "    ");
                // a bullet list and a numbered list at the same depth stay visually separate
                is_tight = prev && prev->IsList() && (b.indent > 0 || prev->indent > 0 || (prev->type == BlockType::Numbered) == (b.type == BlockType::Numbered));
                break;
            }
            case BlockType::Quote:
                s = Indented(WriteInline(b), "> ", "> ");
                is_tight = prev && prev->type == BlockType::Quote;
                break;
            case BlockType::Code: {
                std::string body = ToUtf8(b.text);
                size_t longest = 0, run = 0;
                for (size_t k = 0; k < body.size(); ++k) {
                    if (body[k] == '`' && (k == 0 || body[k - 1] == '\n' || run > 0)) ++run; else run = 0;
                    longest = std::max(longest, run);
                }
                std::string fence(std::max<size_t>(3, longest + 1), '`');
                s = fence + b.lang + "\n" + body + (body.empty() ? "" : "\n") + fence;
                break;
            }
            case BlockType::Table: {
                const size_t cols = b.align.size();
                std::vector<std::vector<std::string>> txt;
                std::vector<size_t> width(cols, 3);
                for (const auto& row : b.cells) {
                    std::vector<std::string> r;
                    for (size_t c = 0; c < cols; ++c) {
                        std::string cell = c < row.size() ? ToUtf8(row[c]) : std::string();
                        std::string esc;
                        for (char ch : cell) { if (ch == '|') esc += "\\|"; else if (ch == '\n') esc += "<br>"; else esc += ch; }
                        width[c] = std::max(width[c], ToU32(esc).size());
                        r.push_back(std::move(esc));
                    }
                    txt.push_back(std::move(r));
                }
                auto pad = [&](const std::string& cell, size_t c) {
                    const size_t len = ToU32(cell).size();
                    std::string out = cell;
                    const size_t gap = width[c] > len ? width[c] - len : 0;
                    if (b.align[c] == 3) out = std::string(gap, ' ') + cell;
                    else if (b.align[c] == 2) out = std::string(gap / 2, ' ') + cell + std::string(gap - gap / 2, ' ');
                    else out = cell + std::string(gap, ' ');
                    return out;
                };
                std::string out;
                for (size_t r = 0; r < txt.size(); ++r) {
                    out += "|";
                    for (size_t c = 0; c < cols; ++c) out += " " + pad(txt[r][c], c) + " |";
                    out += "\n";
                    if (r == 0) {
                        out += "|";
                        for (size_t c = 0; c < cols; ++c) {
                            const uint8_t a = b.align[c];
                            std::string d(width[c], '-');
                            if (a == 1 || a == 2) d[0] = ':';
                            if (a == 2 || a == 3) d[d.size() - 1] = ':';
                            out += " " + d + " |";
                        }
                        out += "\n";
                    }
                }
                if (!out.empty()) out.pop_back();
                s = out;
                break;
            }
            case BlockType::Rule: s = "---"; break;
            case BlockType::Raw: s = ToUtf8(b.text); break;
            case BlockType::Image: {
                if (b.wiki_embed) {
                    s = "![[" + b.src + (b.width > 0 ? "|" + std::to_string(b.width) : "") + "]]";
                } else {
                    std::string alt = b.alt;
                    if (b.width > 0) alt += "|" + std::to_string(b.width);
                    s = "![" + alt + "](" + PercentEncodePath(b.src) + ")";
                }
                break;
            }
        }
        chunks.push_back(std::move(s));
        tight.push_back(is_tight);
    }

    if (!out.empty() && !chunks.empty()) out += "\n";
    for (size_t i = 0; i < chunks.size(); ++i) {
        if (i > 0) out += tight[i] ? "\n" : "\n\n";
        out += chunks[i];
    }
    if (!chunks.empty()) out += "\n";
    return out;
}

bool SameContent(const Doc& a, const Doc& b) {
    if (a.frontmatter != b.frontmatter || a.blocks.size() != b.blocks.size()) return false;
    for (size_t i = 0; i < a.blocks.size(); ++i) {
        const Block& x = a.blocks[i];
        const Block& y = b.blocks[i];
        if (x.type != y.type || x.text != y.text || x.src != y.src || x.width != y.width || x.lang != y.lang) return false;
        if (x.type == BlockType::Heading && x.level != y.level) return false;
        if (x.IsList() && (x.indent != y.indent || x.checked != y.checked)) return false;
        if (x.type == BlockType::Image && x.alt != y.alt) return false;
        if (x.type == BlockType::Table && (x.cells != y.cells || x.align != y.align)) return false;
        for (size_t k = 0; k < x.text.size(); ++k) {
            const Fmt &f = x.fmt[k], &g = y.fmt[k];
            if (f.flags != g.flags || f.size != g.size) return false;
            const std::string lx = f.link ? x.links[f.link - 1] : "";
            const std::string ly = g.link ? y.links[g.link - 1] : "";
            if (lx != ly) return false;
        }
    }
    return true;
}

}  // namespace nt::notes
