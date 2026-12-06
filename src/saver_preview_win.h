#pragma once
// The settings editor passes an immutable snapshot in an inherited mapping,
// not a temporary path or the saved screensaver configuration. The child owns
// its handle even if the editor exits before the first saver frame.
#include "saver_policy.h"
#include "win_handle.h"
#include <cstring>
namespace swspreview {
struct View {
    void* p = nullptr;
    ~View() {
        if (p) UnmapViewOfFile(p);
    }
};
inline swsaver::Config read(HANDLE inherited, size_t size) {
    swwin::Handle mapping(inherited);
    if (!mapping.valid() || !size || size > swsettings::max_bytes) throw std::runtime_error("Invalid screensaver preview snapshot");
    View view{MapViewOfFile(mapping.h, FILE_MAP_READ, 0, 0, size)};
    if (!view.p) throw std::runtime_error("Cannot map screensaver preview snapshot");
    return swsaver::parse(std::string(static_cast<const char*>(view.p), size));
}
inline void launch(const std::filesystem::path& exe, const swsaver::Config& cfg, swwin::Handle& process) {
    if (process.valid() && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT) throw std::runtime_error("Screensaver preview already running");
    const auto bytes = swsaver::serialize(cfg);
    swwin::Handle mapping(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(bytes.size()), nullptr));
    if (!mapping.valid()) throw std::runtime_error("Cannot create screensaver preview snapshot");
    {
        View view{MapViewOfFile(mapping.h, FILE_MAP_WRITE, 0, 0, bytes.size())};
        if (!view.p) throw std::runtime_error("Cannot write screensaver preview snapshot");
        std::memcpy(view.p, bytes.data(), bytes.size());
    }
    HANDLE readable = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), mapping.h, GetCurrentProcess(), &readable, FILE_MAP_READ, TRUE, 0)) throw std::runtime_error("Cannot share screensaver preview snapshot");
    swwin::Handle inherited(readable);
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    if (!size) throw std::runtime_error("Cannot size screensaver launch attributes");
    std::vector<unsigned char> storage(size);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attrs, 1, 0, &size)) throw std::runtime_error("Cannot initialise screensaver launch attributes");
    struct Cleanup {
        LPPROC_THREAD_ATTRIBUTE_LIST p;
        ~Cleanup() { DeleteProcThreadAttributeList(p); }
    } cleanup{attrs};
    if (!UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &readable, sizeof readable, nullptr, nullptr)) throw std::runtime_error("Cannot restrict screensaver inherited handles");
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.lpAttributeList = attrs;
    PROCESS_INFORMATION pi{};
    auto command = L"\"" + exe.wstring() + L"\" --preview-config " + std::to_wstring(reinterpret_cast<uintptr_t>(readable)) + L" " + std::to_wstring(bytes.size());
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, exe.parent_path().c_str(), &si.StartupInfo, &pi)) throw std::runtime_error("Cannot launch screensaver preview");
    CloseHandle(pi.hThread);
    process.reset(pi.hProcess);
}
}
