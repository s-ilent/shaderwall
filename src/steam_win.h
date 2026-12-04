#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include "steam_appinfo.h"
namespace swsteam {
namespace fs = std::filesystem;
inline bool equal(std::wstring_view a, std::wstring_view b) { return a.size() == b.size() && CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL; }
inline fs::path normal(fs::path p) {
    p = p.lexically_normal();
    p.make_preferred();
    if (p.has_relative_path() && p.filename().empty()) p = p.parent_path();
    return p;
}
inline bool local(const fs::path& p) {
    auto root = p.root_path().wstring();
    return p.is_absolute() && root.size() == 3 && root[1] == L':' && root[2] == L'\\' && GetDriveTypeW(root.c_str()) == DRIVE_FIXED;
}
inline std::optional<fs::path> registry_path(HKEY hive, const wchar_t* key, const wchar_t* value, DWORD view = 0) {
    wchar_t buf[32768]{};
    DWORD bytes = sizeof buf;
    LSTATUS rc = RegGetValueW(hive, key, value, RRF_RT_REG_SZ | view, nullptr, buf, &bytes);
    if (rc != ERROR_SUCCESS || bytes < sizeof(wchar_t) || bytes > sizeof buf) return {};
    auto p = normal(fs::path(buf));
    if (!local(p)) return {};
    return p;
}
inline std::string narrow(const std::wstring& digits) {
    std::string out;
    out.reserve(digits.size());
    for (wchar_t c : digits) out.push_back(static_cast<char>(c));
    return out;
}
inline std::string read(const fs::path& p, size_t limit) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return {};
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::string s(limit + 1, '\0');
    f.read(s.data(), static_cast<std::streamsize>(s.size()));
    auto n = f.gcount();
    if (f.bad() || n < 0 || static_cast<size_t>(n) > limit) return {};
    s.resize(static_cast<size_t>(n));
    return s;
}
inline void add_unique(std::vector<fs::path>& v, fs::path p) {
    p = normal(std::move(p));
    if (local(p) && std::none_of(v.begin(), v.end(), [&](const auto& x) { return equal(x.native(), p.native()); })) v.push_back(std::move(p));
}
// Classification is mandatory. Missing or unsupported appinfo never grants a pause.
inline Types classify(const std::vector<fs::path>& steamRoots, const std::set<uint32_t>& wanted, const std::atomic<bool>* stop) {
    Types types;
    std::map<unsigned, std::set<uint32_t>> shards;
    for (auto id : wanted) shards[shard_for(id)].insert(id);
    for (const auto& root : steamRoots) {
        if (stop && stop->load(std::memory_order_relaxed)) return {};
        auto cache = root / L"appcache";
        std::error_code ec;
        bool sharded = fs::is_directory(cache / L"appinfo", ec);
        auto merge = [&](const Types& t) {for(const auto& item:t)merge_type(types,item.first,item.second); };
        // Never use stale monolithic metadata when the sharded cache exists.
        if (sharded) {
            for (const auto& part : shards) {
                if (stop && stop->load(std::memory_order_relaxed)) return {};
                constexpr wchar_t hex[] = L"0123456789ABCDEF";
                auto n = std::wstring(L"appinfo_") + hex[part.first >> 4] + hex[part.first & 15] + L".vdf";
                try {
                    std::ifstream f(cache / L"appinfo" / n, std::ios::binary);
                    if (f) merge(appinfo::shard(f, part.first, part.second, stop));
                } catch (const std::exception&) {
                }
            }
        } else if (!ec || ec == std::errc::no_such_file_or_directory) {
            try {
                std::ifstream f(cache / L"appinfo.vdf", std::ios::binary);
                if (f) merge(appinfo::legacy(f, wanted, stop));
            } catch (const std::exception&) {
            }
        }
    }
    return types;
}
// Read-only, local fixed drives, bounded inventory. No recursive game-directory scan.
inline std::vector<fs::path> inventory(const std::vector<fs::path>& steamRoots, const std::atomic<bool>* stop = nullptr) {
    std::vector<fs::path> libraries, roots;
    std::vector<std::pair<uint32_t, fs::path>> installed;
    for (const auto& steam : steamRoots) {
        if (stop && stop->load(std::memory_order_relaxed)) return roots;
        add_unique(libraries, steam);
        for (const auto& f : {steam / L"steamapps" / L"libraryfolders.vdf", steam / L"config" / L"libraryfolders.vdf"}) {
            try {
                auto text = read(f, 4u * 1024 * 1024);
                if (!text.empty())
                    for (const auto& p : library_paths(text)) {
                        if (libraries.size() >= 128) break;
                        try {
                            add_unique(libraries, fs::u8path(p));
                        } catch (const std::exception&) {
                        }
                    }
            } catch (const std::exception&) {
            }
        }
    }
    size_t entries = 0;
    for (const auto& library : libraries) {
        if (stop && stop->load(std::memory_order_relaxed)) return roots;
        std::error_code ec;
        auto apps = library / L"steamapps";
        fs::directory_iterator it(apps, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if ((stop && stop->load(std::memory_order_relaxed)) || ++entries > 20000 || installed.size() >= 4096) return {};
            auto filename = it->path().filename().wstring();
            constexpr std::wstring_view prefix = L"appmanifest_", suffix = L".acf";
            if (filename.size() <= prefix.size() + suffix.size() || !equal(std::wstring_view(filename).substr(0, prefix.size()), prefix) || !equal(std::wstring_view(filename).substr(filename.size() - suffix.size()), suffix)) continue;
            auto id = filename.substr(prefix.size(), filename.size() - prefix.size() - suffix.size());
            if (id.size() > 10 || !std::all_of(id.begin(), id.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) continue;
            try {
                auto dir = installed_dir(read(it->path(), 256u * 1024), narrow(id));
                if (!dir) continue;
                auto path = normal(apps / L"common" / fs::u8path(*dir));
                std::error_code exists;
                if (fs::is_directory(path, exists)) {
                    auto number = std::stoull(id);
                    if (number && number <= UINT32_MAX) installed.emplace_back(static_cast<uint32_t>(number), path);
                }
            } catch (const std::exception&) {
            }
        }
    }
    std::set<uint32_t> wanted;
    for (const auto& item : installed) wanted.insert(item.first);
    auto types = classify(steamRoots, wanted, stop);
    for (const auto& item : installed) {
        auto t = types.find(item.first);
        if (t == types.end() || t->second != AppType::Game) continue;
        // Shared installation paths may contain non-game software; reject ambiguous roots.
        if (std::any_of(installed.begin(), installed.end(), [&](const auto& other) { return other.first != item.first && equal(other.second.native(), item.second.native()); })) continue;
        add_unique(roots, item.second);
    }
    return roots;
}
inline std::vector<fs::path> discover(const std::atomic<bool>* stop = nullptr) {
    std::vector<fs::path> steam;
    for (auto p : {registry_path(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"), registry_path(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath", RRF_SUBKEY_WOW6432KEY), registry_path(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath", RRF_SUBKEY_WOW6464KEY)})
        if (p) add_unique(steam, *p);
    return inventory(steam, stop);
}
inline bool matches(const std::vector<fs::path>& roots, fs::path exe) {
    exe = normal(std::move(exe));
    if (!equal(exe.extension().native(), L".exe") || helper(exe.filename().native())) return false;
    auto p = exe.native();
    for (const auto& root : roots)
        if (under(root.native(), p, equal)) return true;
    return false;
}
inline bool running(const std::vector<fs::path>& roots, bool& busy) {
    busy = false;
    if (roots.empty()) return true;
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return false;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    BOOL ok = Process32FirstW(snap, &e);
    std::wstring path(32768, L'\0');
    while (ok) {
        DWORD other = 0;
        if (e.th32ProcessID != GetCurrentProcessId() && !helper(e.szExeFile) && ProcessIdToSessionId(e.th32ProcessID, &other) && other == session) {
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
            if (proc) {
                DWORD n = static_cast<DWORD>(path.size());
                bool found = QueryFullProcessImageNameW(proc, 0, path.data(), &n) != FALSE;
                CloseHandle(proc);
                if (found && n && n < path.size() && matches(roots, fs::path(std::wstring_view(path.data(), n)))) {
                    busy = true;
                    CloseHandle(snap);
                    return true;
                }
            }
        }
        ok = Process32NextW(snap, &e);
    }
    DWORD err = GetLastError();
    CloseHandle(snap);
    return err == ERROR_NO_MORE_FILES;
}
class Watch {
    std::atomic<bool> result{false};
    std::mutex mutex;
    std::condition_variable cv;
    std::atomic<bool> stopping{false};
    bool started = false;
    std::thread worker;
    bool wait(std::chrono::seconds interval) {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, interval, [&] { return stopping.load(std::memory_order_relaxed); });
    }
    void run() {
        using namespace std::chrono;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::vector<fs::path> roots;
        auto refresh = steady_clock::time_point{}, lastGood = steady_clock::now();
        for (;;) {
            auto now = steady_clock::now();
            if (now >= refresh) {
                roots = discover(&stopping);
                if (stopping.load(std::memory_order_relaxed)) return;
                refresh = steady_clock::now() + minutes(2);
            }
            bool busy = false;
            if (running(roots, busy)) {
                result.store(busy, std::memory_order_relaxed);
                lastGood = steady_clock::now();
            } else if (now - lastGood >= seconds(10))
                result.store(false, std::memory_order_relaxed);
            if (wait(seconds(roots.empty() ? 30 : 2))) return;
        }
    }

  public:
    Watch() = default;
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;
    ~Watch() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        cv.notify_all();
        if (worker.joinable()) worker.join();
    }
    bool read() {
        if (!started) {
            started = true;
            try {
                worker = std::thread([this] {try{run();}catch(...){result.store(false,std::memory_order_relaxed);} });
            } catch (...) {
                result.store(false, std::memory_order_relaxed);
            }
        }
        return result.load(std::memory_order_relaxed);
    }
};
}
