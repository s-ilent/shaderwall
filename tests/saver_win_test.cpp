// Hidden parent only; no /s, input injection, registry writes or foreground changes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <iostream>
#include <string>
#include <stdexcept>
#include <filesystem>
struct Handle {
    HANDLE h = nullptr;
    ~Handle() {
        if (h) CloseHandle(h);
    }
};
struct Window {
    HWND w = nullptr;
    ~Window() {
        if (w) DestroyWindow(w);
    }
};
static void require(bool b, const char* text) {
    if (!b) throw std::runtime_error(text);
}
static void pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
struct Child {
    Handle process, thread;
    ~Child() {
        if (process.h && WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT) {
            TerminateProcess(process.h, 1);
            WaitForSingleObject(process.h, 5000);
        }
    }
};
static void launch(Child& c, const std::filesystem::path& path, const std::wstring& args) {
    auto command = L"\"" + path.wstring() + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    require(CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != FALSE, "CreateProcess preview");
    c.process.h = pi.hProcess;
    c.thread.h = pi.hThread;
}
static bool wait(Child& c, DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms;
    while (GetTickCount64() < end) {
        pump();
        if (WaitForSingleObject(c.process.h, 0) == WAIT_OBJECT_0) return true;
        Sleep(10);
    }
    return false;
}
static HWND find(HWND parent) { return FindWindowExW(parent, nullptr, L"ShaderWallSaverWindow", nullptr); }
int wmain(int argc, wchar_t** argv) {
    try {
        require(argc == 2, "expected isolated test .scr");
        auto path = std::filesystem::absolute(argv[1]);
        {
            Child bad;
            launch(bad, path, L"/p:0");
            require(wait(bad, 5000), "invalid args timeout");
            DWORD code = 0;
            require(GetExitCodeProcess(bad.process.h, &code) && code != 0, "invalid args accepted");
        }
        Window parent;
        parent.w = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"private preview test", WS_POPUP, 0, 0, 320, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        require(parent.w != nullptr, "hidden parent");
        Child preview;
        launch(preview, path, L"/p " + std::to_wstring(reinterpret_cast<uintptr_t>(parent.w)));
        HWND child = nullptr;
        auto until = GetTickCount64() + 15000;
        while (GetTickCount64() < until) {
            pump();
            child = find(parent.w);
            if (child && (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) break;
            require(WaitForSingleObject(preview.process.h, 0) == WAIT_TIMEOUT, "preview exited before ready");
            Sleep(10);
        }
        require(child && (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE), "preview child missing");
        require(GetParent(child) == parent.w, "preview parent");
        require(!IsWindowVisible(parent.w), "parent became visible");
        require(SetWindowPos(parent.w, nullptr, 0, 0, 410, 240, SWP_NOACTIVATE | SWP_NOZORDER) != FALSE, "resize hidden parent");
        bool sized = false;
        until = GetTickCount64() + 10000;
        while (GetTickCount64() < until) {
            pump();
            RECT a{}, b{};
            if (GetClientRect(parent.w, &a) && GetClientRect(child, &b) && a.right == b.right && a.bottom == b.bottom) {
                sized = true;
                break;
            }
            require(WaitForSingleObject(preview.process.h, 0) == WAIT_TIMEOUT, "preview exited on resize");
            Sleep(10);
        }
        require(sized, "preview resize timeout");
        // Cross-process parent teardown can detach/destroy the child; request close if still present.
        DestroyWindow(parent.w);
        parent.w = nullptr;
        require(wait(preview, 10000), "preview did not exit after parent destruction");
        DWORD code = 1;
        require(GetExitCodeProcess(preview.process.h, &code) && code == 0, "preview nonzero exit");
        std::cout << "PASS private preview argument, parent, resize and teardown checks\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
