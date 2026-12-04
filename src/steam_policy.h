#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
namespace swsteam {
inline char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline bool eq(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}
inline bool digits(std::string_view s) {
    return !s.empty() && s.size() <= 10 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
struct Node {
    std::string key, value;
    std::vector<Node> children;
    bool object = false;
};
class Parser {
    std::string_view s;
    size_t pos = 0, nodes = 0;
    [[noreturn]] static void bad() { throw std::runtime_error("Invalid or unsupported Steam VDF"); }
    void skip() {
        while (pos < s.size()) {
            if (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n') {
                ++pos;
                continue;
            }
            if (s.substr(pos, 2) == "//") {
                while (pos < s.size() && s[pos] != '\n') ++pos;
                continue;
            }
            break;
        }
    }
    std::string token() {
        skip();
        if (pos >= s.size()) bad();
        std::string out;
        if (s[pos] == '"') {
            ++pos;
            bool closed = false;
            while (pos < s.size()) {
                char c = s[pos++];
                if (c == '"') {
                    closed = true;
                    break;
                }
                if (c == '\\' && pos < s.size() && (s[pos] == '\\' || s[pos] == '"')) c = s[pos++];
                if (!c || c == '\r' || c == '\n') bad();
                out += c;
                if (out.size() > 32768) bad();
            }
            if (!closed) bad();
        } else {
            size_t start = pos;
            while (pos < s.size() && s[pos] != '{' && s[pos] != '}' && s[pos] != '"' && s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n') {
                if (!s[pos]) bad();
                ++pos;
            }
            if (start == pos || pos - start > 32768) bad();
            out = std::string(s.substr(start, pos - start));
        }
        return out;
    }
    std::vector<Node> list(unsigned depth) {
        if (depth > 16) bad();
        std::vector<Node> out;
        for (;;) {
            skip();
            if (pos == s.size()) {
                if (depth) bad();
                return out;
            }
            if (s[pos] == '}') {
                if (!depth) bad();
                ++pos;
                return out;
            }
            if (++nodes > 250000) bad();
            Node n;
            n.key = token();
            skip();
            if (pos == s.size()) bad();
            if (s[pos] == '{') {
                ++pos;
                n.object = true;
                n.children = list(depth + 1);
            } else
                n.value = token();
            out.push_back(std::move(n));
        }
    }

  public:
    explicit Parser(std::string_view text) : s(text) {
        if (s.size() > 4u * 1024 * 1024) bad();
        if (s.substr(0, 3) == "\xef\xbb\xbf") pos = 3;
    }
    std::vector<Node> parse() { return list(0); }
};
// Ambiguous keys are ignored instead of guessing which record Steam meant.
inline const Node* unique(const std::vector<Node>& n, std::string_view key) {
    const Node* result = nullptr;
    for (const auto& x : n)
        if (eq(x.key, key)) {
            if (result) return nullptr;
            result = &x;
        }
    return result;
}
inline std::vector<std::string> library_paths(std::string_view text) {
    auto n = Parser(text).parse();
    auto root = unique(n, "libraryfolders");
    std::vector<std::string> out;
    if (!root || !root->object) return out;
    for (const auto& child : root->children) {
        if (!digits(child.key)) continue;
        const Node* p = child.object ? unique(child.children, "path") : &child;
        if (p && !p->object && !p->value.empty()) {
            out.push_back(p->value);
            if (out.size() >= 128) break;
        }
    }
    return out;
}
inline bool safe_component(std::string_view s) { return !s.empty() && s != "." && s != ".." && s.back() != '.' && s.back() != ' ' && s.find_first_of("\\/:*?\"<>|\r\n\t") == std::string_view::npos && s.find('\0') == std::string_view::npos; }
inline std::optional<std::string> installed_dir(std::string_view text, std::string_view expectedId) {
    auto n = Parser(text).parse();
    auto root = unique(n, "AppState");
    if (!root || !root->object) return {};
    auto id = unique(root->children, "appid"), dir = unique(root->children, "installdir"), state = unique(root->children, "StateFlags");
    if (!id || !dir || !state || id->object || dir->object || state->object || id->value != expectedId || !digits(id->value) || id->value == "228980" || !safe_component(dir->value) || !digits(state->value)) return {};
    uint64_t flags = 0;
    for (char c : state->value) flags = flags * 10 + uint64_t(c - '0');
    if (!(flags & 4)) return {};
    return dir->value;
}
inline bool helper(std::wstring_view name) {
    auto eqw = [](std::wstring_view a, std::wstring_view b) { return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) {auto lc=[](wchar_t c){return c>=L'A'&&c<=L'Z'?wchar_t(c-L'A'+L'a'):c;};return lc(x)==lc(y); }); };
    for (auto n : {L"crashreportclient.exe", L"crashpad_handler.exe", L"unitycrashhandler64.exe", L"unitycrashhandler32.exe", L"unins000.exe", L"uninstall.exe", L"vcredist_x64.exe", L"vcredist_x86.exe", L"vc_redist.x64.exe", L"vc_redist.x86.exe", L"dxsetup.exe", L"steam.exe", L"steamwebhelper.exe", L"easyanticheat.exe", L"easyanticheat_eos.exe"})
        if (eqw(name, n)) return true;
    return false;
}
// Paths are normalized by the caller. Component-boundary matching prevents
// Game from matching Game2. Windows caller supplies ordinal Unicode comparison.
template <class Equal>
bool under(std::wstring_view root, std::wstring_view exe, Equal equal) { return exe.size() > root.size() + 1 && exe[root.size()] == L'\\' && equal(root, exe.substr(0, root.size())); }
}
