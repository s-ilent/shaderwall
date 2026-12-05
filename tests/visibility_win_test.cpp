#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "occlusion_win.h"
#include "steam_win.h"
#include "steam_appinfo_fixture.h"
#include <cassert>
#include <iostream>
namespace fs = std::filesystem;
int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--fixture-child") {
        HANDLE event = OpenEventW(SYNCHRONIZE, FALSE, argv[2]);
        if (!event) return 2;
        DWORD result = WaitForSingleObject(event, 15000);
        CloseHandle(event);
        return result == WAIT_OBJECT_0 ? 0 : 3;
    }
    // Pure synthetic Z-order snapshots: no visible windows or foreground changes.
    auto h = [](uintptr_t n) { return reinterpret_cast<HWND>(n); };
    swocclusion::Snapshot snapshot;
    snapshot.complete = true;
    snapshot.order = {{h(1), true, {0, 0, 50, 100}}, {h(2), true, {50, 0, 100, 100}}, {h(3), false, {}}, {h(4), true, {0, 0, 100, 100}}};
    assert(snapshot.covered(h(3), {0, 0, 100, 100}));
    assert(!snapshot.covered(h(2), {0, 0, 100, 100}));
    assert(!snapshot.covered(h(9), {0, 0, 100, 100}));
    snapshot.order[1].opaque = false;
    assert(!snapshot.covered(h(3), {0, 0, 100, 100}));
    snapshot.complete = false;
    assert(!snapshot.covered(h(4), {0, 0, 100, 100}));
    // A temporary local fake Steam installation and a child of this very test.
    // No Steam API, registry modifications, game launches or other process termination.
    auto temp = fs::temp_directory_path() / (L"ShaderWall-SteamFixture-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } cleanup{temp};
    auto steam = temp / L"Steam", library = temp / L"Library", game = library / L"steamapps" / L"common" / L"Test Game";
    fs::create_directories(steam / L"steamapps");
    fs::create_directories(game / L"bin");
    auto readProbe = temp / L"read-probe.acf";
    {
        std::ofstream out(readProbe, std::ios::binary);
        out << "abcd";
        assert(out.good());
    }
    assert(swsteam::read(readProbe, 4) == "abcd");
    assert(swsteam::read(readProbe, 3).empty());
    assert(swsteam::read(temp / L"missing.acf", 4).empty());
    assert(swsteam::classify({steam}, {}, nullptr).empty());
    fs::create_directories(library / L"steamapps" / L"common" / L"Not Installed");
    {
        std::ofstream out(steam / L"steamapps" / L"libraryfolders.vdf");
        out << "libraryfolders { 0 { path \"" << library.generic_u8string() << "\" } }";
        assert(out.good());
    }
    {
        std::ofstream out(library / L"steamapps" / L"appmanifest_123.acf");
        out << "AppState { appid 123 installdir \"Test Game\" StateFlags 4 }";
        assert(out.good());
    }
    {
        std::ofstream out(library / L"steamapps" / L"appmanifest_124.acf");
        out << "AppState { appid 124 installdir \"Not Installed\" StateFlags 2 }";
        assert(out.good());
    }
    {
        std::ofstream out(library / L"steamapps" / L"appmanifest_125.acf");
        out << "AppState { appid 125 installdir \"../Steam\" StateFlags 4 }";
        assert(out.good());
    }
    fs::create_directories(steam / L"appcache");
    for (const auto* name : {L"Software", L"Unknown"}) fs::create_directories(game.parent_path() / name);
    {
        std::ofstream out(library / L"steamapps" / L"appmanifest_126.acf");
        out << "AppState { appid 126 installdir Software StateFlags 4 }";
    }
    {
        std::ofstream out(library / L"steamapps" / L"appmanifest_127.acf");
        out << "AppState { appid 127 installdir Unknown StateFlags 4 }";
    }
    assert(swsteam::inventory({steam}).empty());
    {
        std::ofstream out(steam / L"appcache" / L"appinfo.vdf", std::ios::binary);
        out << steam_fixture::legacy(41, {{123, "Game"}, {126, "Software"}});
        assert(out.good());
    }
    auto roots = swsteam::inventory({steam});
    assert(roots.size() == 1 && swsteam::equal(roots[0].native(), swsteam::normal(game).native()));
    assert(swsteam::matches(roots, game / L"bin" / L"Game.exe"));
    assert(swsteam::matches(roots, game / L"bin" / L"GAME.EXE"));
    assert(!swsteam::matches(roots, game / L"bin" / L"UnityCrashHandler64.exe"));
    assert(!swsteam::matches(roots, game.parent_path() / L"Test Game 2" / L"Game.exe"));
    assert(!swsteam::matches(roots, game.parent_path() / L"Software" / L"App.exe"));
    assert(!swsteam::matches(roots, game.parent_path() / L"Unknown" / L"App.exe"));
    fs::create_directories(steam / L"appcache" / L"appinfo");
    assert(swsteam::inventory({steam}).empty());
    // Sharded cache is authoritative even if the old cache remains during migration.
    {
        constexpr wchar_t hex[] = L"0123456789ABCDEF";
        auto shard = swsteam::shard_for(123);
        auto name = std::wstring(L"appinfo_") + hex[shard >> 4] + hex[shard & 15] + L".vdf";
        std::ofstream out(steam / L"appcache" / L"appinfo" / name, std::ios::binary);
        out << steam_fixture::shard(123, 1);
        assert(out.good());
    }
    roots = swsteam::inventory({steam});
    assert(roots.size() == 1 && swsteam::equal(roots[0].native(), swsteam::normal(game).native()));
    bool busy = true;
    assert(swsteam::running(roots, busy) && !busy);
    wchar_t path[32768]{};
    DWORD size = GetModuleFileNameW(nullptr, path, 32768);
    assert(size && size < 32768);
    auto exe = game / L"bin" / L"TestGame.exe";
    fs::copy_file(path, exe);
    auto key = L"Local\\ShaderWall.SteamFixture." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64());
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, key.c_str());
    assert(event);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    auto cmd = L"\"" + exe.wstring() + L"\" --fixture-child \"" + key + L"\"";
    assert(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
    CloseHandle(pi.hThread);
    bool detected = false;
    for (int i = 0; i < 20 && !detected; ++i) {
        assert(swsteam::running(roots, detected));
        if (!detected) Sleep(100);
    }
    SetEvent(event);
    DWORD exited = WaitForSingleObject(pi.hProcess, 5000), code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(event);
    assert(detected && exited == WAIT_OBJECT_0 && code == 0);
    assert(swsteam::running(roots, busy) && !busy);
    std::cout << "PASS: synthetic Z-order, local Steam manifest inventory, live same-session child recognition and exit (no visible windows)\n";
}
