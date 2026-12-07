#include "console_output.h"
#include "utf8_path.h"
#include <cstdio>
#include <cstdlib>
#include <print>
#include <string>
// Verifies the two properties the console fix depends on:
//   1. from_wide() reproduces UTF-8 for text that must survive a round trip,
//      including non-BMP code points and the text that follows them.
//   2. std::print reaches stdout and stderr without truncation. The harness
//      compares the redirected files against these expectations.
int main() {
    unsigned checks = 0;
    auto expect = [&](bool b) {
        if (!b) {
            std::fprintf(stderr, "console assertion failed: %u\n", checks + 1);
            std::exit(1);
        }
        ++checks;
    };
    // --- ASCII ---
    expect(swcon::narrow(L"plain ascii") == "plain ascii");
    // --- accented Latin: U+00E9, U+00EF, U+00FC, U+00C5, U+00F6 ---
    const std::string accentsExpected = "caf"
                                        "\xC3\xA9"
                                        " na"
                                        "\xC3\xAF"
                                        "ve "
                                        "\xC3\xBC"
                                        "ber "
                                        "\xC3\x85"
                                        "ngstr"
                                        "\xC3\xB6"
                                        "m";
    expect(swcon::narrow(L"caf\u00e9 na\u00efve \u00fcber \u00c5ngstr\u00f6m") == accentsExpected);
    // --- Japanese, Chinese and Korean ---
    const std::string cjkExpected = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E "
                                    "\xE4\xB8\xAD\xE6\x96\x87 "
                                    "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4";
    expect(swcon::narrow(L"\u65e5\u672c\u8a9e \u4e2d\u6587 \ud55c\uad6d\uc5b4") == cjkExpected);
    // --- supplementary plane, with text after it ---
    // U+2B50 is BMP and only three UTF-8 bytes; U+1F30C is supplementary and is
    // a surrogate pair in UTF-16. Testing the star alone once hid a defect.
    expect(static_cast<unsigned long>(L'\u2B50') <= 0xFFFFul);  // U+2B50 is BMP
    expect(sizeof(wchar_t) != 2 || L"\U0001F30C"[0] >= 0xD800); // U+1F30C is a surrogate pair
    expect(sizeof(wchar_t) != 2 || L"\U0001F30C"[0] <= 0xDBFF); // high surrogate
    expect(sizeof(wchar_t) != 2 || L"\U0001F30C"[1] >= 0xDC00); // low surrogate
    const std::wstring nonBmp = L"C:\\tmp\\\u2B50\\dir\\\U0001F30C.toml tail-after";
    const std::string nonBmpUtf8 = swcon::narrow(nonBmp);
    expect(nonBmpUtf8.find("\xE2\xAD\x90") != std::string::npos);     // U+2B50, 3 bytes
    expect(nonBmpUtf8.find("\xF0\x9F\x8C\x8C") != std::string::npos); // U+1F30C, 4 bytes
    expect(nonBmpUtf8.find("tail-after") != std::string::npos);       // survives the supplementary run
    expect(nonBmpUtf8.rfind("tail-after") == nonBmpUtf8.size() - 10);
    // --- empty input stays empty ---
    expect(swcon::narrow(L"").empty());
    // --- a lone surrogate degrades to replacement bytes instead of aborting ---
    const std::wstring lone(1, static_cast<wchar_t>(0xD800));
    expect(!swcon::narrow(lone).empty());
    // --- a Unicode filesystem path round-trips through both conversions ---
    const std::filesystem::path unicodePath = std::filesystem::path(u8"\u661f\U0001f30c/\u65e5.hlsl");
    expect(swcon::narrow(unicodePath.wstring()) == swutf8::path(unicodePath));
    // --- std::print must emit the identical UTF-8 bytes on both streams ---
    std::print("{}\n", nonBmpUtf8);
    std::print(stderr, "{}\n", nonBmpUtf8);
    std::printf("console assertions: %u\n", checks);
    return 0;
}
