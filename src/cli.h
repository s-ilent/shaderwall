#pragma once
#include <cmath>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
namespace swcli {
inline bool operand(std::wstring_view a) { return a == L"--config" || a == L"--shader" || a == L"--fps" || a == L"--scale" || a == L"--monitor" || a == L"--seconds" || a == L"--repeat" || a == L"--phase-seconds" || a == L"--warmup" || a == L"--output" || a == L"--gpu-budget" || a == L"--pause-apps"; }
inline bool multi_switch(std::wstring_view a) { return a == L"--multi" || a == L"--all" || a == L"--tray" || a == L"--no-tray" || a == L"--quiet" || a == L"--install-autostart" || a == L"--remove-autostart" || a == L"--autostart-status"; }
inline std::wstring value(int argc, wchar_t* const* argv, int& i, bool allowEmpty = false) {
    if (++i >= argc) throw std::runtime_error("Missing argument value");
    std::wstring v = argv[i];
    // A literal filename starting with -- can be passed with a directory prefix.
    if ((!allowEmpty && v.empty()) || v.rfind(L"--", 0) == 0) throw std::runtime_error("Missing argument value before next option (or empty value)");
    return v;
}
inline bool requests_multi(int argc, wchar_t* const* argv) {
    for (int i = 1; i < argc; ++i) {
        std::wstring_view a = argv[i];
        if (operand(a)) {
            (void)value(argc, argv, i, a == L"--pause-apps");
            continue;
        }
        if (multi_switch(a)) return true;
    }
    return false;
}
// Plain decimal only. MSVC's stream extraction also accepts hexadecimal
// floating literals, so --fps 0x1p4 would silently mean 16.
inline void require_decimal(const std::wstring& v) {
    size_t i = 0;
    const size_t n = v.size();
    if (i < n && (v[i] == L'+' || v[i] == L'-')) ++i;
    bool digits = false;
    while (i < n && v[i] >= L'0' && v[i] <= L'9') {
        ++i;
        digits = true;
    }
    if (i < n && v[i] == L'.') {
        ++i;
        while (i < n && v[i] >= L'0' && v[i] <= L'9') {
            ++i;
            digits = true;
        }
    }
    if (!digits) throw std::runtime_error("Invalid numeric argument");
    if (i < n && (v[i] == L'e' || v[i] == L'E')) {
        ++i;
        if (i < n && (v[i] == L'+' || v[i] == L'-')) ++i;
        bool exponent = false;
        while (i < n && v[i] >= L'0' && v[i] <= L'9') {
            ++i;
            exponent = true;
        }
        if (!exponent) throw std::runtime_error("Invalid numeric argument");
    }
    if (i != n) throw std::runtime_error("Invalid numeric argument");
}
template <class T>
inline T numeric(const std::wstring& v) {
    require_decimal(v);
    std::wistringstream in(v);
    in.imbue(std::locale::classic());
    T n{};
    in >> std::noskipws >> n;
    if (!in || in.peek() != std::char_traits<wchar_t>::eof()) throw std::runtime_error("Invalid numeric argument");
    return n;
}
inline int integer(const std::wstring& v) { return numeric<int>(v); }
inline double number(const std::wstring& v) {
    const double n = numeric<double>(v);
    if (!std::isfinite(n)) throw std::runtime_error("Invalid numeric argument");
    return n;
}
inline bool conflicting_commands(bool save, bool print, bool list) { return int(save) + int(print) + int(list) > 1; }
}
