// Test actual notification and blocking-wait plumbing using only private hidden windows.
// Does not touch Progman, WorkerW, Explorer, foreground focus or the physical display state.
#define wmain shaderwall_unused_entry
#include "main.cpp"
#undef wmain
#include <cassert>
int main() {
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(stopEvent);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    assert(taskbarCreated);
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.lpszClassName = L"ShaderWallRecoveryPrivateTest";
    assert(RegisterClassW(&wc));
    auto control = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Private hidden test", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, instance, nullptr);
    assert(control && owned_window(control));
    assert(!IsWindowVisible(control));
    assert(!owned_window(nullptr));
    changed = false;
    assert(PostMessageW(control, taskbarCreated, 0, 0));
    assert(recovery_wait(Clock::now() + std::chrono::milliseconds(50)));
    assert(changed);
    // A display change raises its own signal. Reattachment follows only when the
    // monitor inventory actually differs, so the same display sets nothing else.
    // recovery_wait pumps messages; it does not run the loop that clears the flag.
    changed = displayChanged = false;
    proc(control, WM_DISPLAYCHANGE, 0, 0);
    assert(displayChanged && !changed);
    displayChanged = false;
    assert(PostMessageW(control, WM_DISPLAYCHANGE, 0, 0));
    assert(recovery_wait(Clock::now() + std::chrono::milliseconds(50)));
    assert(displayChanged && !changed);
    auto icons = CreateWindowExW(0, wc.lpszClassName, L"Mock icons", WS_CHILD, 0, 0, 16, 16, control, nullptr, instance, nullptr);
    assert(icons);
    auto wall = CreateWindowExW(0, wc.lpszClassName, L"Mock wallpaper", WS_CHILD, 0, 0, 16, 16, control, nullptr, instance, nullptr);
    assert(wall && owned_window(wall));
    Host mock{control, icons, true, control, GetCurrentProcessId()};
    assert(SetWindowPos(wall, icons, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    assert(safe_order(mock, wall));
    assert(SetWindowPos(wall, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    assert(!safe_order(mock, wall));
    assert(PostMessageW(control, WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, 0));
    pump_messages();
    assert(locked);
    assert(PostMessageW(control, WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0));
    pump_messages();
    assert(!locked);
    struct PowerPacket {
        GUID setting;
        DWORD length;
        DWORD value;
    };
    PowerPacket packet{displayState, sizeof(DWORD), 0};
    // Send only to our own WndProc; this is not a real OS power-state transition.
    SendMessageW(control, WM_POWERBROADCAST, PBT_POWERSETTINGCHANGE, reinterpret_cast<LPARAM>(&packet));
    assert(!displayOn);
    packet.value = 1;
    SendMessageW(control, WM_POWERBROADCAST, PBT_POWERSETTINGCHANGE, reinterpret_cast<LPARAM>(&packet));
    assert(displayOn);
    assert(PostMessageW(control, WM_CLOSE, 0, 0));
    assert(!recovery_wait(Clock::now() + std::chrono::seconds(5)));
    assert(DestroyWindow(control));
    assert(!owned_window(wall));
    CloseHandle(stopEvent);
    std::cout << "PASS: private-window notifications, safe z-order checks, blocking wait and cancellation\n";
}
