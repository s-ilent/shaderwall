#pragma once
#include <cstddef>
#include <string>
namespace swlog {
inline constexpr std::size_t maxBytes = 65536;
struct Tail {
    std::string text;
    bool truncated = false;
};
// The caller reads one preceding byte when the snapshot exceeds maxBytes.
// Preserve a complete first line when the read starts at its boundary.
inline Tail tail(std::string bytes, bool hasPrecedingByte) {
    Tail result;
    result.truncated = hasPrecedingByte;
    if (hasPrecedingByte && !bytes.empty()) {
        const bool boundary = bytes.front() == '\n';
        bytes.erase(0, 1);
        if (!boundary) {
            const auto newline = bytes.find('\n');
            if (newline != std::string::npos && newline + 1 < bytes.size()) bytes.erase(0, newline + 1);
        }
    }
    for (char c : bytes) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '\r') continue;
        result.text.push_back(byte < 32 && c != '\n' && c != '\t' ? '?' : c);
    }
    return result;
}
}
