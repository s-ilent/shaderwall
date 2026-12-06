#pragma once
#include "session_log_model.h"
#include "win_handle.h"
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <cstdint>
#include <utility>
namespace swlog {
// Transfer the Win32 handle into the CRT so stdout and stderr can share the
// same file position, while another process can open it for reading.
inline int open_writer(const std::filesystem::path& path) {
    swwin::Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) throw std::runtime_error("Cannot open ShaderWall session log");
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(file.h), _O_WRONLY | _O_TEXT);
    if (fd < 0) throw std::runtime_error("Cannot open session log descriptor");
    file.h = nullptr; // CRT owns the handle after successful conversion.
    return fd;
}
inline void redirect(const std::filesystem::path& path) {
    FILE* stream = nullptr;
    // Reserve both CRT descriptors before opening the log. Detached processes
    // may have no valid inherited stdout or stderr.
    if (_wfreopen_s(&stream, L"NUL", L"w", stdout) != 0 || _wfreopen_s(&stream, L"NUL", L"w", stderr) != 0) throw std::runtime_error("Cannot initialise session log streams");
    const int fd = open_writer(path);
    const bool ok = _dup2(fd, _fileno(stdout)) == 0 && _dup2(fd, _fileno(stderr)) == 0;
    _close(fd);
    if (!ok) throw std::runtime_error("Cannot redirect ShaderWall session log");
}
inline std::string utf8_log(const std::string& text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0)) return text;
    // CRT output may use the current Windows code page. Preserve readable text
    // rather than sending invalid UTF-8 to ImGui or the clipboard.
    const int n = MultiByteToWideChar(CP_ACP, 0, text.data(), length, nullptr, 0);
    if (!n) throw std::runtime_error("Cannot decode session log");
    std::wstring wide(static_cast<size_t>(n), L'\0');
    if (!MultiByteToWideChar(CP_ACP, 0, text.data(), length, wide.data(), n)) throw std::runtime_error("Cannot decode session log");
    const int m = WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, nullptr, 0, nullptr, nullptr);
    if (!m) throw std::runtime_error("Cannot encode session log");
    std::string result(static_cast<size_t>(m), '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, wide.data(), n, result.data(), m, nullptr, nullptr)) throw std::runtime_error("Cannot encode session log");
    return result;
}
inline std::optional<Tail> read_tail(const std::filesystem::path& path) {
    swwin::Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return {};
        throw std::runtime_error("Cannot open session log for reading: " + std::to_string(error));
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.h, &size) || size.QuadPart < 0) throw std::runtime_error("Cannot measure session log");
    const bool truncated = size.QuadPart > static_cast<LONGLONG>(maxBytes);
    const DWORD count = truncated ? static_cast<DWORD>(maxBytes + 1) : static_cast<DWORD>(size.QuadPart);
    LARGE_INTEGER offset{};
    offset.QuadPart = size.QuadPart - count;
    if (!SetFilePointerEx(file.h, offset, nullptr, FILE_BEGIN)) throw std::runtime_error("Cannot seek session log");
    std::string bytes(count, '\0');
    DWORD read = 0;
    if (count && !ReadFile(file.h, bytes.data(), count, &read, nullptr)) throw std::runtime_error("Cannot read session log");
    bytes.resize(read);
    auto result = tail(std::move(bytes), truncated);
    result.text = utf8_log(result.text);
    return result;
}
}
