// Dear ImGui is linked only into this short-lived GUI process.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <string>
#include <vector>
#include "version.h"
#include <memory>
#include <cstdio>
#include <chrono>
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "misc/cpp/imgui_stdlib.h"
#include "settings_win.h"
#include "cli.h"
#include "editor_win.h"
#include "monitor_win.h"
#include "hdr_output.h"
#include "tray.h"
#include "diagnostics_win.h"
#include <d2d1.h>
#include <dcomp.h>
#include <d3dcompiler.h>
#include <iostream>
#include <sstream>
#include <fstream>
#include <cstring>
#include <cstddef>
#include "pacing.h"
#include "shader_source.h"
#include "render_graph.h"
#include "native_shader.h"
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
static HANDLE stopEvent = nullptr;
static void check(HRESULT hr, const char* message) {
    if (FAILED(hr)) throw std::runtime_error(std::string(message) + " (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
#include "embedded_preview.h"
#include "cursor_policy.h"
#include "library_win.h"
#include "theme_model.h"
#include "ui/theme_imgui.h"
#include "ui/ui_icons.h"
#include "ui/ui_document.h"
#include "ui/ui_workspace.h"
#include "diagnostic_imgui.h"
#include "session_log_win.h"
#include "gallery_imgui.h"
#include "editor_layout.h"
#include "authored_color.h"
#include "display_controls.h"
#include "parameter_controls.h"
#include "saver_policy.h"
#include "editor_scope.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
namespace {
void require(HRESULT hr, const char* message) {
    if (FAILED(hr)) throw std::runtime_error(std::string(message) + " (HRESULT " + std::to_string(static_cast<unsigned long>(hr)) + ")");
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"Invalid UTF-8 diagnostic";
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& s) { return fs::path(s).u8string(); }
fs::path app_dir() { return shader_source::executable_dir(); }
using shader_source::quote;
fs::path dialog_path(IFileDialog* dialog) {
    ComPtr<IShellItem> item;
    require(dialog->GetResult(&item), "Selected file");
    PWSTR raw = nullptr;
    require(item->GetDisplayName(SIGDN_FILESYSPATH, &raw), "Selected file path");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> guard(raw, CoTaskMemFree);
    return fs::path(raw);
}
// Writes the application-owned render target to disk. This never touches the
// desktop: the pixels come from the editor's own WARP backbuffer.
inline void write_png(const swlibrary::fs::path& path, UINT width, UINT height, const unsigned char* bgra, UINT pitch) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC factory");
    ComPtr<IWICStream> stream;
    require(factory->CreateStream(&stream), "WIC stream");
    require(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "WIC stream path");
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "WIC png encoder");
    require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "WIC encoder init");
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> properties;
    require(encoder->CreateNewFrame(&frame, &properties), "WIC frame");
    require(frame->Initialize(properties.Get()), "WIC frame init");
    require(frame->SetSize(width, height), "WIC size");
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    require(frame->SetPixelFormat(&format), "WIC pixel format");
    std::vector<unsigned char> swapped(size_t(width) * height * 4);
    for (UINT y = 0; y < height; ++y) {
        const unsigned char* row = bgra + size_t(y) * pitch;
        unsigned char* out = swapped.data() + size_t(y) * width * 4;
        for (UINT x = 0; x < width; ++x) {
            out[x * 4 + 0] = row[x * 4 + 2];
            out[x * 4 + 1] = row[x * 4 + 1];
            out[x * 4 + 2] = row[x * 4 + 0];
            out[x * 4 + 3] = row[x * 4 + 3];
        }
    }
    require(frame->WritePixels(height, width * 4, static_cast<UINT>(swapped.size()), swapped.data()), "WIC pixels");
    require(frame->Commit(), "WIC frame commit");
    require(encoder->Commit(), "WIC encoder commit");
}
inline swlibrary::fs::path exportDir;
inline bool tallExport = false;
inline float exportScale = 1.f;

struct Appearance {
    // The portable document owns base, draft, the on-disk snapshot and the loaded
    // flag. prefs and saved are references onto it, so every call site keeps its
    // name; the type is therefore not copyable, and the self-test restores only
    // the fields it edits.
    swui::Document<swtheme::Preferences> document;
    swtheme::Preferences& prefs = document.draft;
    swtheme::Preferences& saved = document.base;
    std::optional<std::string>& original = document.original;
    fs::path path;
    std::optional<swtheme::Preferences> applied;
    bool light = false, appliedLight = false;
    float dpi = 0;
    ImFont* mono = nullptr;
    ImFont* semibold = nullptr;
    Clock::time_point nextSystemPoll{};
    static bool system_light() {
        DWORD value = 0, size = sizeof value;
        return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value != 0;
    }
    void setup(HWND hwnd, const fs::path& config, bool custom) {
        path = custom ? fs::path(config.wstring() + L".appearance.toml") : swsettings::default_path().parent_path() / L"appearance.toml";
        // Load through the document so it owns the snapshot and the loaded flag.
        // An unreadable file keeps the defaults and reports through warning,
        // matching how the profile and screensaver documents behave.
        document.load(sweditor::snapshot(path), [](const std::string& bytes, swtheme::Preferences& out) { out = swtheme::parse(bytes); });
        update(hwnd);
    }
    // Document-backed operations, so appearance has the same shape as the other
    // settings documents. A host that supplies an already-parsed value bypasses
    // parsing, which the self-test uses to establish a known starting state.
    void adopt(const swtheme::Preferences& value, const std::optional<std::string>& bytes) { document.load_value(bytes, value); }
    void revert() { document.revert(swtheme::same); }
    void update(HWND hwnd) {
        auto now = Clock::now();
        if (prefs.theme == "system" && now >= nextSystemPoll) {
            light = system_light();
            nextSystemPoll = now + std::chrono::seconds(2);
        }
        float nextDpi = static_cast<float>(GetDpiForWindow(hwnd)) / 96.f;
        if (nextDpi <= 0) nextDpi = 1;
        const bool effectiveLight = prefs.theme == "system" && light;
        if (!applied || !swtheme::same(*applied, prefs) || effectiveLight != appliedLight || dpi != nextDpi) {
            swtheme::apply(swtheme::Style{colors(), prefs.compact, prefs.scale, nextDpi}, nextDpi);
            applied = prefs;
            appliedLight = effectiveLight;
            dpi = nextDpi;
        }
    }
    void fonts() {
        auto& io = ImGui::GetIO();
        // The atlas is dynamic (RendererHasTextures), so glyphs bake at the size
        // actually drawn and the size argument is not a bake size. It only seeds
        // LegacySize for the one-argument PushFont, which this editor never uses.
        wchar_t win[MAX_PATH]{};
        UINT n = GetWindowsDirectoryW(win, MAX_PATH);
        if (n && n < MAX_PATH) {
            auto dir = fs::path(win) / L"Fonts";
            std::error_code ec;
            auto regular = dir / L"segoeui.ttf";
            if (fs::is_regular_file(regular, ec)) io.FontDefault = io.Fonts->AddFontFromFileTTF(regular.u8string().c_str());
            ec.clear();
            auto semiboldFace = dir / L"seguisb.ttf";
            if (fs::is_regular_file(semiboldFace, ec)) {
                semibold = io.Fonts->AddFontFromFileTTF(semiboldFace.u8string().c_str());
                swtheme::semiboldFont = semibold;
            }
            auto code = dir / L"consola.ttf";
            ec.clear();
            if (fs::is_regular_file(code, ec)) mono = io.Fonts->AddFontFromFileTTF(code.u8string().c_str());
        }
        if (!io.FontDefault) io.FontDefault = io.Fonts->AddFontDefault();
    }
    swtheme::Palette colors() const { return swtheme::palette(prefs, light); }
};
struct Process {
    swwin::Handle process;
    std::optional<DWORD> exitCode;
    bool running() {
        if (!process.valid()) return false;
        if (WaitForSingleObject(process.h, 0) == WAIT_TIMEOUT) return true;
        DWORD result = 1;
        if (!GetExitCodeProcess(process.h, &result)) result = 1;
        exitCode = result;
        process.reset();
        return false;
    }
    void launch(const fs::path& exe, const std::wstring& args) {
        if (running()) throw std::runtime_error("Previous action is still running");
        if (!fs::is_regular_file(exe)) throw std::runtime_error("Executable not found: " + exe.u8string());
        auto cmd = quote(exe.wstring()) + L" " + args;
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, exe.parent_path().c_str(), &si, &pi)) throw std::runtime_error("Cannot launch ShaderWall");
        CloseHandle(pi.hThread);
        process.reset(pi.hProcess);
        exitCode.reset();
    }
};
// Never creates a file or touches autostart just by opening the window.
struct Editor {
    HWND hwnd;
    Appearance& appearance;
    int section = 0, lastTab = -1;
    swscope::Scope discardScope = swscope::Scope::Desktop;
    swscope::Notice detailsNotice;
    bool closePrompt = false, closeApproved = false, closeError = false;
    fs::path config, dir;
    bool custom = false;
    // Each persisted settings file is a document. The reference members keep the
    // existing field names working; the state itself lives in the document.
    swui::Document<swmulti::Config> desktop;
    swmulti::Config& base = desktop.base;
    swmulti::Config& draft = desktop.draft;
    bool& loaded = desktop.loaded;
    std::optional<std::string>& original = desktop.original;
    fs::path saverPath;
    swui::Document<swsaver::Config> saver;
    swsaver::Config& saverBase = saver.base;
    swsaver::Config& saverDraft = saver.draft;
    bool& saverLoaded = saver.loaded;
    bool& saverRepair = saver.repair;
    std::optional<std::string>& saverOriginal = saver.original;
    std::string& saverWarning = saver.warning;
    std::vector<Monitor> displays;
    std::vector<std::string> descriptions;
    std::vector<int> hdrStates;
    swscope::Notices notices;
    std::string& status = notices.active.text;
    bool& error = notices.active.error;
    Process start;
    std::unique_ptr<swpreview::Preview> preview;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    fs::path previewPath, libraryBrowseFolder;
    bool previewHdr = false;
    fs::path parameterPath;
    std::optional<fs::file_time_type> parameterStamp;
    Clock::time_point parameterPoll{};
    swparam::Schema parameterSchema;
    std::string parameterError;
    std::optional<std::string> diagnosticText;
    Clock::time_point diagnosticPoll{};
    swdiag::History diagnosticHistory;
    unsigned diagnosticSlot = 0;
    bool diagnosticCollect = true, diagnosticLeaseActive = false;
    // Render-time epoch. Production reads the system tick; the page export pins
    // it so a rendering is reproducible and can be compared byte for byte.
    std::optional<uint64_t> pinnedTick;
    uint64_t tick_now() const { return pinnedTick.value_or(GetTickCount64()); }
    bool logRead = false, logReadFailed = false;
    std::optional<swlog::Tail> sessionLog;
    swlibrary::ImportJob importJob;
    std::vector<swlibrary::Entry> library;
    ID3D11ShaderResourceView* headerMark = nullptr;
    bool seedLibrary = false;
    std::vector<fs::path> thumbnailQueue;
    Clock::time_point thumbnailNext{};
    int thumbnailTotal = 0, thumbnailDone = 0, thumbnailFailed = 0;
    std::string activeDisplay;
    bool libraryLoaded = false, refreshLibraryPending = false, refreshRequested = false;
    std::string libraryFilter, importTitle, importSource, importAssets;
    bool importCompleted = false, importCancelling = false, importFailed = false;
    // The draw list records the preview's view and the DX11 backend binds it during
    // RenderDrawData, which runs after draw() returns. Releasing it while a frame is
    // open leaves a dangling ID3D11ShaderResourceView for PSSetShaderResources to
    // dereference, which faults inside the display driver. Requests made while a
    // frame is open are recorded and applied once the backend has finished.
    bool stopPreview = false;
    void release_preview() { stopPreview = true; }
    // Called by Gui::frame once ImGui_ImplDX11_RenderDrawData has bound the view.
    void apply_preview_release() {
        if (!stopPreview) return;
        stopPreview = false;
        preview.reset();
    }
    std::string wallpaperFilter;
    fs::path inspectorPath;
    swlibrary::InspectorRows inspectorRows;
    std::string inspectorError;
    swgallery::ThumbnailCache galleryCache;
    int galleryMode = 0;
    bool fixtureMode = false;
    std::optional<bool> startupRegistered;
    bool startupLauncherAvailable = false;
    Clock::time_point startupPoll{};
    explicit Editor(HWND w, fs::path p, bool c, ID3D11Device* d, ID3D11DeviceContext* ctx, Appearance& a, bool fixture = false) : hwnd(w), appearance(a), config(std::move(p)), dir(app_dir()), custom(c), device(d), context(ctx) {
        fixtureMode = fixture;
        if (!fixture)
            refresh();
        else
            libraryLoaded = true;
        saverPath = fixture ? fs::path(config.wstring() + L".screensaver.toml") : swsettings::default_path().parent_path() / L"screensaver.toml";
        reload_saver();
        reload();
    }
    template <class F>
    bool action(F&& fn, const char* summary = nullptr) {
        try {
            const bool wasError = error;
            const auto previous = wasError ? status : std::string{};
            fn();
            if (wasError && status == previous) status.clear();
            notices.active.detail.clear();
            error = false;
            return true;
        } catch (const std::exception& e) {
            status = summary ? summary : e.what();
            notices.active.detail = summary ? e.what() : "";
            error = true;
            return false;
        }
    }
    bool dirty() const { return desktop.dirty(swmulti::same); }
    bool saver_dirty() const { return saver.dirty(swsaver::same); }
    bool appearance_dirty() const { return !swtheme::same(appearance.saved, appearance.prefs); }
    bool any_dirty() const { return dirty() || saver_dirty() || appearance_dirty(); }
    bool save_appearance() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Appearance);
        return action([&] {
            appearance.document.save(
                [](swtheme::Preferences& p) { swtheme::validate(p); },
                [&](const std::optional<std::string>& snapshot) { sweditor::assert_unchanged(appearance.path, snapshot); },
                [](const swtheme::Preferences& p) { return swtheme::serialize(p); },
                [](const swtheme::Preferences&, const swtheme::Preferences&) {},
                [&](const std::string& bytes) { swsettings::atomic_save_bytes(appearance.path, bytes); },
                [](const std::string&) {});
            status = "Appearance saved";
        },
            "Could not save appearance settings.");
    }
    bool revert_appearance() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Appearance);
        appearance.revert();
        notices.active = {};
        return true;
    }
    bool saver_page_selected() const { return page_id(section) == "screensaver"; }
    bool reload_saver() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Screensaver);
        const bool ok = action([&] {
            saver.load(sweditor::snapshot(saverPath), [](const std::string& bytes, swsaver::Config& out) { out = swsaver::parse(bytes); });
            if (saver.repair) saver.warning = "Invalid screensaver settings: " + saver.warning + ". Defaults shown; Apply replaces the file.";
            release_preview();
            status.clear();
        },
            "Could not load screensaver settings.");
        if (!ok) saver.warning = status;
        return ok;
    }
    bool save_saver() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Screensaver);
        return action([&] {
            saver.save(
                [&](swsaver::Config& c) {
                    swsaver::validate(c);
                    if (!c.shader.empty() && !fs::is_regular_file(fs::u8path(c.shader))) throw std::runtime_error("Selected screensaver shader does not exist");
                    swparam::validate_file_overrides(fs::u8path(c.shader), c.parameters);
                },
                [&](const std::optional<std::string>& snapshot) { sweditor::assert_unchanged(saverPath, snapshot); },
                [](const swsaver::Config& c) { return swsaver::serialize(c); },
                [](const swsaver::Config&, const swsaver::Config&) {},
                [&](const std::string& bytes) { swsettings::atomic_save_bytes(saverPath, bytes); },
                [](const std::string&) {});
            status = "Screensaver settings saved";
        },
            "Could not save screensaver settings.");
    }
    bool save_all_dirty() {
        bool ok = true;
        if (dirty()) ok = save() && ok;
        if (saver_dirty()) ok = save_saver() && ok;
        if (appearance_dirty()) ok = save_appearance() && ok;
        return ok;
    }
    bool reload() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Desktop);
        return action([&] {
            auto bytes = sweditor::snapshot(config);
            if (!bytes && !custom && fs::exists(swsettings::default_path()))
                desktop.load_value(bytes, swmulti::migrate(swsettings::load(swsettings::default_path())));
            else
                desktop.load(bytes, [](const std::string& text, swmulti::Config& out) { out = swmulti::parse(text); });
            status.clear();
        },
            "Could not load wallpaper settings.");
    }
    inline std::string edid_monitor_name(const std::wstring& device) {
        DISPLAY_DEVICEW mon{};
        mon.cb = sizeof mon;
        if (!EnumDisplayDevicesW(device.c_str(), 0, &mon, EDD_GET_DEVICE_INTERFACE_NAME)) return {};
        std::wstring path = mon.DeviceID;
        const std::wstring prefix = L"\\\\?\\DISPLAY#";
        if (path.rfind(prefix, 0) != 0) return {};
        path = path.substr(prefix.size());
        std::vector<std::wstring> parts;
        size_t start = 0;
        for (size_t i = 0; i <= path.size(); ++i)
            if (i == path.size() || path[i] == L'#') {
                parts.push_back(path.substr(start, i - start));
                start = i + 1;
            }
        if (parts.size() < 2 || parts[0].empty() || parts[1].empty()) return {};
        const std::wstring key = L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\" + parts[0] + L"\\" + parts[1] + L"\\Device Parameters";
        HKEY opened = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ, &opened) != ERROR_SUCCESS) return {};
        DWORD size = 0, type = 0;
        if (RegQueryValueExW(opened, L"EDID", nullptr, &type, nullptr, &size) != ERROR_SUCCESS || type != REG_BINARY || size < 128) {
            RegCloseKey(opened);
            return {};
        }
        std::vector<unsigned char> edid(size);
        const LONG read = RegQueryValueExW(opened, L"EDID", nullptr, &type, edid.data(), &size);
        RegCloseKey(opened);
        if (read != ERROR_SUCCESS || size < 128) return {};
        for (size_t offset : {54u, 72u, 90u, 108u}) {
            if (offset + 18 > size || edid[offset] || edid[offset + 1] || edid[offset + 3] != 0xFC) continue;
            std::string name;
            for (size_t i = offset + 5; i < offset + 18; ++i) {
                const unsigned char c = edid[i];
                if (c == 0x0A || c == 0x00) break;
                name.push_back(static_cast<char>(c));
            }
            while (!name.empty() && (name.back() == ' ' || name.back() == '\r' || name.back() == '\n')) name.pop_back();
            if (!name.empty()) return name;
        }
        return {};
    }

    bool refresh() {
        return action([&] {
            auto next = monitors();
            std::vector<std::string> labels;
            std::vector<int> modes;
            labels.reserve(next.size());
            modes.reserve(next.size());
            for (const auto& m : next) {
                std::string label = edid_monitor_name(m.name);
                if (label.empty()) {
                    DISPLAY_DEVICEW dev{};
                    dev.cb = sizeof dev;
                    if (EnumDisplayDevicesW(m.name.c_str(), 0, &dev, 0) && dev.DeviceString[0]) label = utf8(dev.DeviceString);
                }
                if (label.empty()) label = utf8(m.name);
                int state = -1;
                try {
                    swhdr::MonitorProbe probe(m.name);
                    state = swhdr::hdr_active(probe.read().ColorSpace) ? 1 : 0;
                } catch (const std::exception&) {
                }
                labels.push_back(std::move(label));
                modes.push_back(state);
            }
            displays = std::move(next);
            descriptions = std::move(labels);
            hdrStates = std::move(modes);
        },
            "Could not refresh displays.");
    }
    int display_index(const swsettings::Settings& s) const { return select_monitor(displays, wide(s.monitor)); }
    bool save() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Desktop);
        return action([&] {
            // Whether the change can apply live is decided against the committed
            // state before the file is written, which is why it runs in the
            // before-write hook rather than after the commit.
            std::optional<bool> live;
            desktop.save(
                [&](swmulti::Config& c) { sweditor::validate_paths(c, config, dir); },
                [&](const std::optional<std::string>& snapshot) { sweditor::assert_unchanged(config, snapshot); },
                [](const swmulti::Config& c) { return swmulti::serialize(c); },
                [&](const swmulti::Config& committed, const swmulti::Config& next) { live = sweditor::live_compatible(committed, next); },
                [&](const std::string& bytes) { swsettings::atomic_save_bytes(config, bytes); },
                [](const std::string&) {});
            const bool signaled = live.value_or(false) && sweditor::notify(config);
            swwin::Handle owner(OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\ShaderWall.DesktopOwner"));
            const bool absent = !owner.valid() && GetLastError() == ERROR_FILE_NOT_FOUND;
            status = signaled ? u8"Saved · Update requested" : absent ? u8"Saved · ShaderWall is not running"
                                                                      : u8"Saved · Restart required";
        },
            "Could not save wallpaper settings.");
    }
    void browse(swsettings::Settings& s, bool saverOnly = false) {
        action([&] {ComPtr<IFileOpenDialog> dlg;require(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Open shader dialog");COMDLG_FILTERSPEC filter[]={{L"ShaderWall shaders",saverOnly?L"*.hlsl;*.dxbc;*.swp":L"*.hlsl;*.glsl;*.json;*.dxbc;*.swp"},{L"All files",L"*.*"}};require(dlg->SetFileTypes(2,filter),"Shader filter");require(dlg->SetOptions(FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM),"Shader dialog options");HRESULT hr=dlg->Show(hwnd);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return;require(hr,"Open shader");auto p=dialog_path(dlg.Get());if(!sweditor::supported(p))throw std::runtime_error("Unsupported shader extension");if(saverOnly)swsaver::validate(swsaver::Config{p.u8string()});if(s.shader!=p.u8string())s.parameters.clear();s.shader=p.u8string();status="Shader selected. Preview before saving if desired."; });
    }
    void launch_preview_path(const fs::path& p, bool hdr, const swparam::Overrides& values = {}) {
        action([&] {
            if (!sweditor::supported(p) || !fs::is_regular_file(p)) throw std::runtime_error("Shader is missing or unsupported");
            auto candidate = shader_source::prepare(p, stopEvent, true);
            auto replacement = std::make_unique<swpreview::Preview>(device, context, candidate, values);
            preview = std::move(replacement);
            previewPath = p;
            previewHdr = candidate.type == shader_source::Kind::Hlsl
                ? swcolor::authored_metadata(candidate.source).description.color == swcolor::AuthoredColor::HDR_linear
                : candidate.type == shader_source::Kind::Package ? swp::parse(candidate.source).hdr
                                                                 : hdr;
            status.clear();
        },
            "Could not preview wallpaper.");
    }
    void preview_panel(bool allowCursor = true) {
        if (!preview) return;
        const float width = std::min(560.f * ImGui::GetStyle().FontScaleDpi * ImGui::GetStyle().FontScaleMain, ImGui::GetContentRegionAvail().x);
        const float height = width * 180.f / 320.f;
        swparam::Cursor cursor{};
        if (allowCursor && preview->frame && preview->renderer->uses_cursor() && width > 1) {
            const auto origin = ImGui::GetCursorScreenPos();
            const auto mouse = ImGui::GetIO().MousePos;
            const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(origin, ImVec2(origin.x + width, origin.y + height));
            const uint32_t buttons = (ImGui::IsMouseDown(ImGuiMouseButton_Left) ? 1u : 0u) | (ImGui::IsMouseDown(ImGuiMouseButton_Right) ? 2u : 0u) | (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? 4u : 0u);
            cursor = swparam::preview_cursor_at(mouse.x, mouse.y, origin.x, origin.y, width, height, swpreview::Preview::width, swpreview::Preview::height, buttons, hovered);
        }
        try {
            preview->tick(Clock::now(), cursor);
        } catch (const std::exception& e) {
            status = "Could not preview wallpaper.";
            notices.active.detail = e.what();
            error = true;
            release_preview();
            return;
        }
        if (preview->frame && width > 1) ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(preview->image.Get())), ImVec2(width, height));
        ImGui::TextDisabled("SDR preview");
        swui::help_tip("Previews use SDR output and reduced resolution. They do not accurately represent HDR brightness.");
        if (preview->ended) ImGui::TextDisabled("Preview finished");
    }
    fs::path library_root() const { return swsettings::default_path().parent_path() / L"library"; }
    // Bundled wallpapers are offered once each. A title recorded in seeded.txt or
    // already present is skipped, so deleting one stays deleted while a new seed
    // still arrives with an upgrade.
    void seed_library(const std::vector<swlibrary::Entry>& existing) {
        struct Seed {
            const wchar_t* file;
            const char* title;
        };
        static const Seed seeds[] = {
            {L"aurora.hlsl", "Aurora"},
            {L"gradient.hlsl", "Gradient"},
            {L"static-gradient.hlsl", "Static Gradient"},
            {L"caustic-folds.hlsl", "Caustics: Folds"},
            {L"caustic-jacobian.hlsl", "Caustics: Jacobian"},
            {L"caustic-voronoi.hlsl", "Caustics: Voronoi"},
            {L"caustic-basin.hlsl", "Caustics: Basin"},
            {L"hdr-aurora.hlsl", "Aurora HDR"},
            {L"silk.hlsl", "Silk"},
            {L"contour.hlsl", "Contour"},
            {L"mercury.hlsl", "Mercury"},
            {L"phosphor.hlsl", "Phosphor"},
            {L"spectra-oil-slick.hlsl", "Oil Slick"},
            {L"spectra-newton.hlsl", "Newton"},
            {L"spectra-fire.hlsl", "Fire"},
            {L"spectra-plasma.hlsl", "Plasma"},
            {L"spectra-biolume.hlsl", "Biolume"},
            {L"prism.hlsl", "Prism"},
            {L"vector.hlsl", "Vector"},
            {L"modular.hlsl", "Modular"},
            {L"interference.hlsl", "Interference"},
            {L"spectra-ferro.hlsl", "Ferro"},
            {L"cirrus.hlsl", "Cirrus"},
            {L"horizon.hlsl", "Horizon"},
            {L"paper.hlsl", "Paper"},
            {L"ambient.hlsl", "Ambient"},
            {L"starfield.hlsl", "Starfield"},
            {L"sky.hlsl", "Sky"},
            {L"orbit.hlsl", "Orbit"}};
        const fs::path root = library_root();
        const fs::path marker = root / L"seeded.txt";
        std::vector<std::string> offered;
        {
            std::ifstream in(marker, std::ios::binary);
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty()) offered.push_back(swlibrary::display_title(line, "wallpaper.hlsl"));
            }
        }
        auto contains = [](const std::vector<std::string>& v, const std::string& s) {
            for (const auto& item : v)
                if (item == s) return true;
            return false;
        };
        // Titles are user-editable text; a stray newline must not create a duplicate.
        auto trim = [](std::string s) {
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
                s.pop_back();
            size_t start = 0;
            while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
            return s.substr(start);
        };
        auto present = [&](const std::string& title) {
            for (const auto& e : existing)
                if (trim(e.title) == title) return true;
            return false;
        };
        const fs::path dir = app_dir() / L"shaders";
        int added = 0, failed = 0;
        std::string firstError;
        for (const auto& s : seeds) {
            const std::string title = s.title;
            if (present(title) || contains(offered, title)) continue;
            const fs::path source = dir / s.file;
            std::error_code ec;
            if (!fs::is_regular_file(source, ec)) continue;
            try {
                swlibrary::import_wallpaper(root, app_dir(), source, {}, s.title, stopEvent);
                ++added;
                offered.push_back(title);
            } catch (const std::exception& e) {
                ++failed;
                if (firstError.empty()) firstError = title + ": " + e.what();
            }
        }
        // Record every seed that now exists so a later deletion is respected.
        for (const auto& s : seeds) {
            const std::string title = s.title;
            if (contains(offered, title) || !present(title)) continue;
            offered.push_back(title);
        }
        if (!offered.empty()) {
            const fs::path temp = fs::path(marker.wstring() + L".tmp");
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                for (const auto& title : offered) out << title << '\n';
            }
            std::error_code ec;
            fs::rename(temp, marker, ec);
        }
        if (added || failed) {
            status = "Added " + std::to_string(added) + " bundled wallpapers to the library.";
            if (failed) status += " Failed: " + std::to_string(failed) + ". " + firstError;
        }
    }
    void queue_thumbnails() {
        thumbnailQueue.clear();
        for (const auto& e : library) {
            if (swlibrary::has_thumbnail(e.folder)) continue;
            thumbnailQueue.push_back(e.folder);
        }
        thumbnailTotal = static_cast<int>(thumbnailQueue.size());
        thumbnailDone = 0;
        thumbnailFailed = 0;
        thumbnailNext = Clock::now();
    }
    // One thumbnail per slice keeps the dialog responsive; rendering happens on
    // the UI thread because the D3D11 immediate context is not shareable.
    void pump_thumbnails() {
        if (thumbnailQueue.empty() || !device || importJob.active() || (preview && !preview->ended)) return;
        const auto now = Clock::now();
        if (now < thumbnailNext) return;
        thumbnailNext = now + std::chrono::milliseconds(120);
        const auto folder = thumbnailQueue.back();
        thumbnailQueue.pop_back();
        try {
            const auto item = swlibrary::entry(folder);
            auto loaded = shader_source::prepare(item.payload, stopEvent, true);
            swpreview::Preview shot(device, context, loaded);
            shot.tick(Clock::now());
            const auto pixels = swlibrary::capture(device, context, shot.image.Get());
            if (pixels.size() != swlibrary::thumbBytes) throw std::runtime_error("Invalid thumbnail readback");
            swsettings::atomic_save_bytes(folder / L"thumbnail.rgba", pixels);
            galleryCache.invalidate(folder);
        } catch (const std::exception&) {
            ++thumbnailFailed;
        }
        ++thumbnailDone;
    }
    void refresh_library() {
        auto next = swlibrary::scan(library_root());
        library = std::move(next);
        libraryLoaded = true;
        queue_thumbnails();
        galleryCache.clear();
        release_preview();
        inspectorPath.clear();
        inspectorRows.clear();
        inspectorError.clear();
    }
    std::optional<fs::path> pick_import(bool assets) {
        ComPtr<IFileOpenDialog> dlg;
        require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)), "Import file dialog");
        COMDLG_FILTERSPEC filter[] = {{assets ? L"Local asset map" : L"Wallpaper source", assets ? L"*.json" : L"*.hlsl;*.glsl;*.json;*.dxbc;*.swp"}};
        require(dlg->SetFileTypes(1, filter), "Import filter");
        require(dlg->SetOptions(FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM), "Import options");
        auto hr = dlg->Show(hwnd);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return std::nullopt;
        require(hr, "Import selection");
        return dialog_path(dlg.Get());
    }
    void poll_import() {
        if (!importJob.active()) return;
        try {
            auto completed = importJob.poll();
            if (completed) {
                importCompleted = true;
                importFailed = false;
                importCancelling = false;
                libraryBrowseFolder = completed->folder;
                libraryFilter.clear();
                galleryMode = 0;
                status = "Wallpaper imported";
                notices.active.detail.clear();
                error = false;
                action([&] { refresh_library(); }, "Could not refresh the Library.");
            }
        } catch (const std::exception& e) {
            const std::string detail = e.what();
            const bool cancelled = detail == "Import cancelled" || detail == "Shader compilation cancelled";
            importCancelling = false;
            status = cancelled ? "Import cancelled" : detail.find("Import tools missing.") == 0 || detail.find("Python 3.9+ not found;") == 0 || detail.find("SHADERWALL_PYTHON must be") == 0 ? "The shader import tools are unavailable."
                                                                                                                                                                                               : "Could not import wallpaper.";
            notices.active.detail = cancelled ? "" : detail;
            error = !cancelled;
            importFailed = !cancelled;
        }
    }
    int find_wallpaper(const swsettings::Settings& s) const {
        if (s.shader.empty()) return -1;
        auto key = swmulti::fold(swsettings::resolve_shader(s, config, dir).lexically_normal().u8string());
        for (size_t i = 0; i < library.size(); ++i)
            if (swmulti::fold(library[i].payload.lexically_normal().u8string()) == key) return static_cast<int>(i);
        return -1;
    }
    void error_details_dialog() {
        ImGui::SetNextWindowSize(ImVec2(swui::dp(480), swui::dp(260)), ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("Error details", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
            if (ImGui::BeginChild("##message", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_None)) {
                ImGui::TextWrapped("%s", detailsNotice.text.c_str());
                ImGui::TextWrapped("%s", detailsNotice.detail.c_str());
            }
            ImGui::EndChild();
            swui::row({swui::button("Copy details", [&] { ImGui::SetClipboardText((detailsNotice.text + "\n" + detailsNotice.detail).c_str()); }), swui::button("Close", [] { ImGui::CloseCurrentPopup(); })});
            ImGui::EndPopup();
        }
    }
    void import_dialog() {
        ImGui::SetNextWindowSize(ImVec2(swui::dp(510), 0), ImGuiCond_Appearing);
        if (!ImGui::BeginPopupModal("Import wallpaper", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        if (importCompleted) {
            importCompleted = false;
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        const auto sourceHelp = "Select an HLSL, GLSL, Shadertoy JSON, DXBC or ShaderWall package file.";
        const auto mapHelp = "A JSON file mapping Shadertoy texture references to local files.";
        ImGui::BeginDisabled(importJob.active());
        swui::form("import", {{"Shader file", [&](float w) {
                                   const float gap = ImGui::GetStyle().ItemSpacing.x, browseWidth = swui::button_width("Browse...");
                                   const bool beside = w > browseWidth + gap + swui::dp(64);
                                   ImGui::SetNextItemWidth(beside ? w - browseWidth - gap : w);
                                   ImGui::InputTextWithHint("##source", "No file selected", &importSource);
                                   swui::help_tip(sourceHelp);
                                   if (beside) ImGui::SameLine();
                                   if (ImGui::Button("Browse...")) importFailed = !action([&] {auto p=pick_import(false);if(p){importSource=p->u8string();importTitle=p->stem().u8string();importAssets.clear();} }, "Could not import wallpaper.");
                               },
                                  sourceHelp},
                                 swui::text("Name", importTitle, "", "The name displayed in the wallpaper Library.")});
        const auto lower = swmulti::fold(importSource);
        const bool json = lower.size() >= 5 && lower.compare(lower.size() - 5, 5, ".json") == 0;
        if (json) {
            swui::form("assets", {{"Asset map", [&](float w) {
                                       const float gap = ImGui::GetStyle().ItemSpacing.x, browseWidth = swui::button_width("Browse...");
                                       const bool beside = w > browseWidth + gap + swui::dp(64);
                                       ImGui::SetNextItemWidth(beside ? w - browseWidth - gap : w);
                                       ImGui::InputTextWithHint("##assets", "Optional", &importAssets);
                                       swui::help_tip(mapHelp);
                                       if (beside) ImGui::SameLine();
                                       if (ImGui::Button("Browse...")) importFailed = !action([&] {auto p=pick_import(true);if(p)importAssets=p->u8string(); }, "Could not import wallpaper.");
                                   },
                                     mapHelp}});
            swui::caption("Shadertoy imports support local assets only.");
        }
        bool validName = false, validSource = false;
        try {
            swlibrary::validate_title(importTitle);
            validName = true;
        } catch (const std::exception&) {
        }
        try {
            if (!importSource.empty()) {
                (void)swlibrary::output_extension(fs::u8path(importSource));
                validSource = true;
            }
        } catch (const std::exception&) {
        }
        if (!importSource.empty() && !validSource) swui::caption("Unsupported shader file.");
        ImGui::EndDisabled();
        if (importJob.active() || status == "Import cancelled" || importFailed) {
            ImGui::TextWrapped("%s", status.c_str());
            if (importFailed && error && !notices.active.detail.empty()) {
                if (ImGui::Button("Details")) {
                    detailsNotice = notices.active;
                    ImGui::OpenPopup("Error details");
                }
                swui::help_tip("Show additional information about this message.");
                error_details_dialog();
            }
        }
        auto palette = appearance.colors();
        if (importJob.active()) {
            swui::row({swui::button("Cancel import", [&] {importJob.cancel();importCancelling=true;status="Cancelling import..."; }, !importCancelling, nullptr, "Stop the current import without adding the wallpaper.")});
        } else {
            swui::row({swui::button("Cancel", [] { ImGui::CloseCurrentPopup(); }), swui::button("Import", [&] { importFailed = !action([&] {auto input=fs::absolute(fs::u8path(importSource));auto assets=json&&!importAssets.empty()?fs::absolute(fs::u8path(importAssets)):fs::path{};importCancelling=false;importJob.start(library_root(),dir,input,assets,importTitle);status="Importing wallpaper..."; }, "Could not import wallpaper."); }, validName && validSource, &palette, "Add the wallpaper to the Library.")});
        }
        ImGui::EndPopup();
    }
    void library_panel() {
        if (!libraryLoaded) {
            libraryLoaded = true;
            action([&] { refresh_library(); }, "Could not refresh the Library.");
        }
        if (!thumbnailQueue.empty())
            ImGui::TextDisabled("Preparing thumbnails: %d/%d", thumbnailDone, thumbnailTotal);
        else if (thumbnailFailed == 1)
            ImGui::TextDisabled("1 thumbnail failed. Refresh to retry.");
        else if (thumbnailFailed > 1)
            ImGui::TextDisabled("%d thumbnails failed. Refresh to retry.", thumbnailFailed);
        swgallery::toolbar(libraryFilter, galleryMode, [&] { refreshLibraryPending = true; }, [&] {importCompleted=false;importFailed=false;ImGui::OpenPopup("Import wallpaper"); });
        auto indices = swgallery::filtered(library, libraryFilter, static_cast<swgallery::Mode>(galleryMode));
        const int librarySelected = swlibrary::find_folder(library, libraryBrowseFolder);
        if (indices.empty())
            swui::caption(library.empty() ? "Import a wallpaper to get started." : "No matching wallpapers.");
        else {
            int choice = swgallery::grid(library, indices, librarySelected, galleryCache, device, appearance.colors());
            if (choice != librarySelected && choice >= 0) {
                release_preview();
                libraryBrowseFolder = library.at(static_cast<size_t>(choice)).folder;
            }
        }
        import_dialog();
    }
    fs::path session_log_path() const { return swsettings::default_path().parent_path() / L"session.log"; }
    void refresh_session_log() {
        logRead = true;
        logReadFailed = false;
        sessionLog.reset();
        if (fixtureMode) return;
        try {
            sessionLog = swlog::read_tail(session_log_path());
            if (error && status == "Could not read the session log.") {
                status.clear();
                notices.active.detail.clear();
                error = false;
            }
        } catch (const std::exception& e) {
            logReadFailed = true;
            status = "Could not read the session log.";
            notices.active.detail = e.what();
            error = true;
        }
    }
    void session_log_panel() {
        swui::section("Session log");
        if (!logRead) refresh_session_log();
        if (logReadFailed)
            swui::caption("Could not read the session log.");
        else if (!sessionLog || sessionLog->text.empty())
            swui::caption("No session log available.");
        else {
            if (sessionLog->truncated) swui::caption("Showing the most recent log entries.");
            if (ImGui::BeginChild("##session-log", ImVec2(0, swui::dp(180)), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
                if (appearance.mono) ImGui::PushFont(appearance.mono, 15);
                ImGui::TextUnformatted(sessionLog->text.c_str());
                if (appearance.mono) ImGui::PopFont();
            }
            ImGui::EndChild();
        }
        swui::row({swui::button("Refresh", [&] { refresh_session_log(); }, true, nullptr, "Read the latest session log entries."), swui::button("Copy log", [&] {ImGui::SetClipboardText(sessionLog->text.c_str());status="Log copied.";notices.active.detail.clear();error=false; }, sessionLog && !sessionLog->text.empty(), nullptr, "Copy the displayed log entries to the clipboard."), swui::button("Open log folder", [&] { action([&] {auto p=session_log_path().parent_path();if(reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Cannot open session log folder"); }, "Could not open the log folder."); }, !fixtureMode, nullptr, "Open the folder containing the session log in File Explorer.")});
    }
    void diagnostics_panel(int display = -1) {
        auto now = Clock::now();
        if (now >= diagnosticPoll) {
            diagnosticPoll = now + std::chrono::seconds(1);
            if (diagnosticCollect) (void)swdiag::request(config);
            auto packet = swdiag::read_packet(config);
            if (packet && diagnosticHistory.ingest(packet->frame)) {
                diagnosticText = std::move(packet->text);
                diagnosticLeaseActive = packet->frame.collecting == 1;
            }
        }
        auto tick = tick_now();
        auto palette = appearance.colors();
        bool connected = diagnosticText && swdiag::fresh(diagnosticHistory.last, tick);
        if (!connected) {
            diagnosticText.reset();
            diagnosticLeaseActive = false;
        }
        auto current = [&](unsigned i) {const auto& h=diagnosticHistory.series[i];return !h.empty()&&h.back().tick==diagnosticHistory.last; };
        if (!connected) ImGui::TextColored(swtheme::color(palette.muted), "%s", "No runtime connection");
        if (connected && display >= 0) {
            auto slot = diagnostic_for_display(display);
            if (slot)
                diagnosticSlot = *slot;
            else
                connected = false;
        }
        if (connected && display < 0) {
            if (!current(diagnosticSlot))
                for (unsigned i = 0; i < swdiag::maxOutputs; ++i)
                    if (current(i)) {
                        diagnosticSlot = i;
                        break;
                    }
            if (current(diagnosticSlot)) {
                swui::form("diagnostic-display", {{"Display", [&](float width) {
                                                       ImGui::SetNextItemWidth(width);
                                                       if (ImGui::BeginCombo("##diagnostic-monitor", diagnosticHistory.series[diagnosticSlot].back().row.label)) {
                                                           for (unsigned i = 0; i < swdiag::maxOutputs; ++i)
                                                               if (current(i)) {
                                                                   ImGui::PushID(static_cast<int>(i));
                                                                   if (ImGui::Selectable(diagnosticHistory.series[i].back().row.label, i == diagnosticSlot)) diagnosticSlot = i;
                                                                   ImGui::PopID();
                                                               }
                                                           ImGui::EndCombo();
                                                       }
                                                   },
                                                     "Choose the display to inspect."}});
            }
        }
        const bool collect = diagnosticCollect;
        swui::form("diagnostic-timing", {swui::toggle("Collect GPU timing", diagnosticCollect, "Collect detailed GPU execution measurements while Diagnostics is open. This may introduce a small measurement overhead.")});
        if (collect != diagnosticCollect) diagnosticPoll = {};
        if (connected) {
            ImGui::TextDisabled("%s", !diagnosticCollect ? "Collection disabled" : diagnosticLeaseActive ? "Collecting"
                                                                                                         : "Waiting for samples...");
            if (current(diagnosticSlot)) (void)swdiag::graphs(diagnosticHistory, diagnosticSlot, tick, palette);
        } else
            ImGui::TextWrapped("No recent measurements available.");
        if (swui::disclosure("Measurement details")) {
            ImGui::TextWrapped("Measurements are collected in one-second intervals. Missing samples appear as gaps. GPU execution time excludes desktop composition. CPU draw-start intervals do not measure display scanout. Additional GPU timing collection stops when Diagnostics is no longer visible.");
            if (diagnosticText) {
                if (appearance.mono) ImGui::PushFont(appearance.mono, swui::metrics(false).font);
                ImGui::TextWrapped("%s", diagnosticText->c_str());
                if (appearance.mono) ImGui::PopFont();
            }
        }
        swui::row({swui::button("Retry update", [&] { action([&] {if(!sweditor::notify(config))throw std::runtime_error("No eligible engine for this profile.");status=u8"Saved · Update requested"; }, "Could not request an update."); }, original.has_value() && !dirty() && !fixtureMode, nullptr, "Ask the running ShaderWall instance to reload the saved profile."), swui::button("Clear history", [&] {diagnosticHistory.clear();diagnosticText.reset();diagnosticLeaseActive=false;diagnosticPoll={}; }, true, nullptr, "Clear the recorded measurements in this window.")});
        if (display < 0) session_log_panel();
    }

    void launch() {
        action([&] {if(!original||dirty())throw std::runtime_error("Save the profile before launching");HANDLE owner=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\ShaderWall.DesktopOwner");if(owner){CloseHandle(owner);throw std::runtime_error("ShaderWall is already running. Exit it from the tray before restarting.");}if(!custom)start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet");else start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet --config "+quote(config.wstring()));status="Launch requested. See session.log for engine diagnostics."; });
    }
    bool autostart(bool enable) {
        return action([&] {if(custom)throw std::runtime_error("Autostart uses the default profile only");if(enable){if(!original)throw std::runtime_error("Apply the default profile before enabling start at sign-in.");auto exe=dir/L"ShaderWallStartup.exe";if(!fs::is_regular_file(exe))throw std::runtime_error("Missing startup launcher");swtray::set_startup(swmulti::startup_command(exe.wstring()),true);}else swtray::set_startup(L"",false);status.clear(); }, "Could not update start at sign-in.");
    }
    void shader_parameters(const fs::path& p, swparam::Overrides& values) {
        const auto now = Clock::now();
        if (p != parameterPath || now >= parameterPoll) {
            parameterPoll = now + std::chrono::seconds(1);
            std::error_code ec;
            const auto stamp = p.empty() ? fs::file_time_type{} : fs::last_write_time(p, ec);
            const auto nextStamp = ec ? std::optional<fs::file_time_type>{} : std::optional<fs::file_time_type>{stamp};
            if (p != parameterPath || nextStamp != parameterStamp) {
                if (p == parameterPath && preview && previewPath == p) release_preview();
                parameterPath = p;
                parameterStamp = nextStamp;
                parameterSchema = {};
                parameterError.clear();
                try {
                    if (!p.empty()) parameterSchema = swparam::file_schema(p);
                } catch (const std::exception& e) {
                    parameterError = e.what();
                }
            }
        }
        if (!parameterError.empty()) {
            swui::caption("Could not read shader parameters.");
            if (ImGui::Button("Details##parameter-error")) {
                detailsNotice = {"Could not read shader parameters.", parameterError, true};
                ImGui::OpenPopup("Error details");
            }
            swui::help_tip("Show additional information about this message.");
            error_details_dialog();
            return;
        }
        if (swui::parameter_controls(parameterSchema, values) && preview && previewPath == p) {
            action([&] { preview->update_parameters(values); }, "Could not preview wallpaper.");
        }
    }
    // One configured entry today; the row can be repeated for a future collection.
    // No new playback state is introduced until the runtime supports cycling.
    void wallpaper_row(const swsettings::Settings& s, bool saver = false) {
        const int chosen = find_wallpaper(s);
        const auto* entry = chosen >= 0 ? &library.at(static_cast<size_t>(chosen)) : nullptr;
        ImGui::BeginGroup();
        if (ImGui::GetContentRegionAvail().x >= swui::dp(170)) {
            swgallery::thumbnail_view(ImVec2(swui::dp(80), swui::dp(45)), appearance.colors(), [&] { return entry ? swgallery::lookup(galleryCache, device, *entry) : swgallery::Image{ImTextureID_Invalid, true}; }, entry ? "No thumbnail" : s.shader.empty() ? "Built-in"
                                                                                                                                                                                                                                                                : "External");
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        if (entry) {
            ImGui::TextWrapped("%s", entry->title.c_str());
            swui::caption(entry->hdr ? "HDR" : "SDR");
        } else {
            ImGui::TextWrapped("%s", s.shader.empty() ? (saver ? "Built-in dim animation" : "Built-in shader") : fs::u8path(s.shader).filename().u8string().c_str());
            swui::caption(s.shader.empty() ? "Built-in" : "External shader file");
        }
        ImGui::EndGroup();
        ImGui::EndGroup();
    }
    // Selection edits only the caller's draft; no navigation or persistence here.
    bool select_wallpaper(swsettings::Settings& s, const swlibrary::Entry& entry, bool saver = false) {
        return action([&] {
            if (!fs::is_regular_file(entry.payload) || !sweditor::supported(entry.payload))
                throw std::runtime_error("Wallpaper file is missing or unsupported");
            const auto current = saver ? fs::u8path(s.shader) : swsettings::resolve_shader(s, config, dir);
            if (swmulti::fold(current.lexically_normal().u8string()) == swmulti::fold(entry.payload.lexically_normal().u8string())) return;
            auto next = s;
            next.shader = entry.payload.u8string();
            next.parameters.clear();
            if (saver) {
                auto candidate = saverDraft;
                candidate.shader = next.shader;
                candidate.parameters = next.parameters;
                swsaver::validate(candidate);
            } else
                swsettings::validate(next);
            s = std::move(next);
            release_preview();
            status = "Wallpaper selected. Apply to save the change.";
        });
    }
    void wallpaper_picker(swsettings::Settings& s, bool saver = false) {
        if (!libraryLoaded) {
            libraryLoaded = true;
            action([&] { refresh_library(); }, "Could not refresh the Library.");
        }
        swui::section("Wallpapers");
        wallpaper_row(s, saver);
        swui::row({swui::button("Browse file...", [&] { browse(s, saver); }), swui::button("Use built-in", [&] {s.shader.clear();s.parameters.clear();release_preview(); })});
        const int chosen = find_wallpaper(s);
        const auto palette = appearance.colors();
        const int selected = swgallery::picker(library, wallpaperFilter, chosen, palette, [&](const auto& entry) {
            return swgallery::lookup(galleryCache, device, entry);
        });
        if (selected >= 0 && selected != chosen) select_wallpaper(s, library.at(static_cast<size_t>(selected)), saver);
    }
    // Animated preview remains opt-in, on the same settings page or in Library.
    void wallpaper_preview(const fs::path& path, const swparam::Overrides& parameters, bool saver, const swlibrary::Entry* entry = nullptr) {
        if (preview && previewPath != path) release_preview();
        preview_panel(!saver);
        if (preview && !preview->ended) {
            swui::row({swui::button("Stop", [&] { release_preview(); }, true, nullptr, "Stop the animated preview.")});
            return;
        }
        swui::row({swui::button("Preview", [&] {
                       if (saver && path.empty()) {
                           action([&] {
                               shader_source::Loaded source{shader_source::Kind::Hlsl, swsaver::default_shader, {}};
                               preview = std::make_unique<swpreview::Preview>(device, context, source);
                               previewPath.clear();
                               previewHdr = false;
                               status.clear();
                           }, "Could not preview wallpaper.");
                       } else
                           launch_preview_path(path, entry && entry->hdr, parameters); }, true, nullptr, "Animate the wallpaper temporarily without applying it. Previews run at reduced resolution and frame rate for up to 15 seconds.")});
    }
    void monitor_settings(swsettings::Settings& s, int di) {
        wallpaper_picker(s);
        const auto path = swsettings::resolve_shader(s, config, dir);
        const int chosen = find_wallpaper(s);
        if (preview && previewPath != path) release_preview();
        shader_parameters(path, s.parameters);
        wallpaper_preview(path, s.parameters, false, chosen >= 0 ? &library.at(static_cast<size_t>(chosen)) : nullptr);
        swui::section("Rendering");
        const auto extension = swlibrary::extension(path);
        const bool cursorKnown = parameterPath == path && parameterError.empty() && parameterStamp.has_value() && (extension == ".hlsl" || extension == ".swp");
        swui::display_controls(s, draft.adapterBudget, extension == ".swp", cursorKnown, parameterSchema.cursor);
        if (s.hdr && di >= 0 && static_cast<size_t>(di) < hdrStates.size() && hdrStates[static_cast<size_t>(di)] == 0) {
            swui::caption("Windows HDR is disabled. Using SDR output.");
        }
    }
    int output_for_display(int di) const {
        for (size_t i = 0; i < draft.outputs.size(); ++i)
            if (display_index(draft.outputs[i].settings) == di) return static_cast<int>(i);
        return -1;
    }
    void ensure_output(int di, int& oi) {
        if (oi >= 0) return;
        const auto& m = displays.at(static_cast<size_t>(di));
        if (m.id.empty()) throw std::runtime_error("Display identity is unavailable");
        oi = static_cast<int>(sweditor::add(draft, utf8(m.id)));
    }
    std::optional<unsigned> diagnostic_for_display(int di) const {
        if (di < 0 || static_cast<size_t>(di) >= displays.size()) return {};
        // The engine publishes profile labels, not monitor IDs. Use the saved
        // profile or automatic DISPLAY name, never enumeration order.
        auto label = utf8(displays.at(static_cast<size_t>(di)).name);
        for (const auto& p : base.outputs)
            if (display_index(p.settings) == di) {
                label = p.name;
                break;
            }
        const auto now = tick_now();
        if (!swdiag::fresh(diagnosticHistory.last, now)) return {};
        std::optional<unsigned> result;
        for (unsigned i = 0; i < swdiag::maxOutputs; ++i) {
            const auto& h = diagnosticHistory.series[i];
            if (!h.empty() && h.back().tick == diagnosticHistory.last && label == h.back().row.label) {
                if (result) return {};
                result = i;
            }
        }
        return result;
    }
    const char* runtime_state(int di) const {
        auto slot = diagnostic_for_display(di);
        return slot ? swdiag::state_name(diagnosticHistory.series[*slot].back().row.state) : "Not reported";
    }
    void display_page(int di) {
        if (di < 0 || static_cast<size_t>(di) >= displays.size()) return;
        const auto& m = displays.at(static_cast<size_t>(di));
        int oi = output_for_display(di);
        const auto& initial = oi >= 0 ? draft.outputs.at(static_cast<size_t>(oi)).settings : draft.defaults;
        auto next = initial;
        ImGui::PushID(utf8(m.id.empty() ? m.name : m.id).c_str());
        monitor_settings(next, di);
        ImGui::PopID();
        action_if_changed(initial, next, di, oi);
    }
    void action_if_changed(const swsettings::Settings& initial, swsettings::Settings& next, int di, int oi) {
        if (swsettings::same(next, initial)) return;
        action([&] {swsettings::validate(next);ensure_output(di,oi);next.monitor=draft.outputs.at(static_cast<size_t>(oi)).settings.monitor;draft.outputs.at(static_cast<size_t>(oi)).settings=std::move(next); });
    }
    void performance() {
        swui::section("Performance");
        auto& s = draft.defaults;
        const auto old = s;
        swui::form("workload", {swui::toggle("Pause during games and GPU workloads", s.pauseGpu, "Pause all animated wallpapers while a Steam game or competing GPU workload is detected."), swui::toggle("Pause during fullscreen applications", s.pauseFullscreen, "Pause wallpapers during fullscreen applications and presentations, even when GPU usage is low."), swui::text("Additional applications", s.pauseApps, "Optional", "Always pause wallpapers while these applications are running. Separate executable names with semicolons, for example game.exe;editor.exe.")});
        swui::form("threshold", {swui::enabled_field(swui::range("Background GPU threshold (%)", s.pauseGpuThreshold, 1, 100, 1, "%.0f", "Pause wallpapers when a background application reaches this utilisation on a graphics or compute engine. Foreground applications use a separate threshold of 3%."), s.pauseGpu, "Enable Pause during games and GPU workloads to use this setting.")}, 148);
        for (auto& p : draft.outputs) {
            if (s.pauseGpu != old.pauseGpu) p.settings.pauseGpu = s.pauseGpu;
            if (s.pauseGpuThreshold != old.pauseGpuThreshold) p.settings.pauseGpuThreshold = s.pauseGpuThreshold;
            if (s.pauseFullscreen != old.pauseFullscreen) p.settings.pauseFullscreen = s.pauseFullscreen;
            if (s.pauseApps != old.pauseApps) p.settings.pauseApps = s.pauseApps;
        }
        // Existing per-profile advanced overrides remain in the file; only edited
        // global fields are propagated. No changes just by opening General.
        bool shared = draft.adapterBudget > 0;
        swui::form("adapter", {swui::toggle("Limit wallpaper GPU time", shared, "Share a GPU execution-time budget between active animated wallpapers on each graphics card.")});
        if (shared != (draft.adapterBudget > 0)) draft.adapterBudget = shared ? 50 : 0;
        if (shared) swui::form("cap", {swui::range("GPU time per adapter (ms/s)", draft.adapterBudget, 1, 1000, 1, "%.0f", "Target GPU execution time per second. ShaderWall reduces wallpaper frame rates to meet this target where possible. For example, 50 ms/s corresponds to 5% of one second.")});
    }
    void poll_startup() {
        const auto now = Clock::now();
        if (now < startupPoll) return;
        startupPoll = now + std::chrono::seconds(1);
        if (fixtureMode) return;
        try {
            startupRegistered = !swtray::registered_command().empty();
        } catch (const std::exception&) {
            startupRegistered.reset();
        }
        std::error_code ec;
        startupLauncherAvailable = fs::is_regular_file(dir / L"ShaderWallStartup.exe", ec) && !ec;
    }
    void general() {
        swui::section("Application");
        swui::row({swui::button("Launch ShaderWall", [&] { launch(); }, original.has_value() && !dirty() && !start.running()), swui::button("Screensaver...", [&] { section = page_index("screensaver"); }), swui::button("Session log", [&] { action([&] {auto p=swsettings::default_path().parent_path()/L"session.log";if(!fs::is_regular_file(p))throw std::runtime_error("No quiet-session log yet");if(reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Cannot open session log"); }); })});
        poll_startup();
        bool enabled = startupRegistered.value_or(false);
        const char* reason = custom                 ? "Start at sign-in uses the default profile."
            : !startupRegistered                    ? "Windows startup registration could not be read."
            : !enabled && !original                 ? "Apply the default profile before enabling start at sign-in."
            : !enabled && !startupLauncherAvailable ? "The ShaderWall startup launcher is missing."
                                                    : nullptr;
        swui::form("startup", {{"Start at sign-in", [&](float) {
                                    ImGui::BeginDisabled(reason != nullptr || fixtureMode);
                                    const bool changed = ImGui::Checkbox("##value", &enabled);
                                    ImGui::EndDisabled();
                                    if (changed) {
                                        (void)autostart(enabled);
                                        startupPoll = {};
                                        poll_startup();
                                    }
                                },
                                  reason ? reason : "Automatically start ShaderWall when you sign in to Windows."}});
    }
    void display_preferences() {
        swui::section("Displays");
        bool all = draft.all;
        swui::form("mode", {swui::toggle("Manage all displays", all, "Automatically manage every connected display, including newly connected displays. When disabled, only displays configured in this profile are managed.")});
        if (all != draft.all) action([&] {auto next=draft;next.all=all;swmulti::validate(next);draft=std::move(next); });
        swui::row({swui::button("Refresh displays", [&] { refreshRequested = true; }, true, nullptr, "Detect connected displays again without restarting ShaderWall.")});
        const bool defaults = swui::disclosure("Defaults for new displays");
        swui::help_tip("Settings inherited by displays without an individual configuration.");
        if (defaults) monitor_settings(draft.defaults, -1);
        swui::section("Profile");
        ImGui::TextWrapped("%s", config.u8string().c_str());
        for (size_t i = 0; i < draft.outputs.size(); ++i)
            if (display_index(draft.outputs[i].settings) < 0) {
                ImGui::PushID(static_cast<int>(i));
                ImGui::TextWrapped("%s (disconnected)", draft.outputs[i].name.c_str());
                const bool remove = ImGui::Button("Remove");
                swui::help_tip("Remove this disconnected display's saved configuration.");
                if (remove) {
                    action([&] { sweditor::remove(draft, i); }, "Could not remove display configuration.");
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
    }
    void library_detail() {
        const int chosen = swlibrary::find_folder(library, libraryBrowseFolder);
        if (chosen < 0) {
            swui::caption("Select a wallpaper.");
            return;
        }
        const auto& entry = library.at(static_cast<size_t>(chosen));
        ImGui::PushFont(swtheme::semiboldFont, 18);
        ImGui::TextWrapped("%s", entry.title.c_str());
        ImGui::PopFont();
        if (!preview || previewPath != entry.payload) {
            const float width = std::max(1.f, std::min(swui::dp(560), ImGui::GetContentRegionAvail().x));
            swgallery::thumbnail_view(ImVec2(width, width * 9.f / 16.f), appearance.colors(), [&] {
                return swgallery::lookup(galleryCache, device, entry);
            });
        }
        wallpaper_preview(entry.payload, {}, false, &entry);
        if (inspectorPath != entry.payload) {
            inspectorPath = entry.payload;
            inspectorRows.clear();
            inspectorError.clear();
            try {
                inspectorRows = swlibrary::inspector_metadata(entry);
            } catch (const std::exception& e) {
                inspectorError = e.what();
            }
        }
        ImGui::Separator();
        if (ImGui::BeginTable("##metadata", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
            ImGui::TableSetupColumn("Property", ImGuiTableColumnFlags_WidthStretch, .40f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, .60f);
            const auto row = [](const char* label, const char* value) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                const std::string key(label);
                const char* help = key == "Output" ? "The wallpaper's authored output range, independent of the display's HDR settings."
                    : key == "Encoding"            ? "The colour encoding expected from the shader."
                    : key == "Colour gamut"        ? "The colour primaries used by the shader."
                    : key == "Passes"              ? "Number of rendering passes in the shader package."
                    : key == "Assets"              ? "Number of embedded texture assets in the shader package."
                                                   : nullptr;
                swui::caption(label);
                swui::help_tip(help);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextWrapped("%s", value);
                swui::help_tip(help);
            };
            row("Output", entry.hdr ? "HDR" : "SDR");
            row("Format", swlibrary::inspector_source(entry.payload));
            for (const auto& item : inspectorRows) row(item.first.c_str(), item.second.c_str());
            ImGui::EndTable();
        }
        if (!inspectorError.empty()) {
            swui::caption("Could not read shader metadata.");
            if (ImGui::Button("Details##metadata-error")) {
                detailsNotice = {"Could not read shader metadata.", inspectorError, true};
                ImGui::OpenPopup("Error details");
            }
            swui::help_tip("Show additional information about this message.");
            error_details_dialog();
        }
    }
    void library_tab() {
        swui::split("library-browser", [&] { library_panel(); }, [&] { library_detail(); });
    }
    void screensaver_page() {
        if (!saverWarning.empty()) swui::caption(saverWarning.c_str());
        if (!saverLoaded) return;
        swui::caption("All displays use the same screensaver wallpaper.");
        swsettings::Settings selection;
        selection.shader = saverDraft.shader;
        selection.parameters = saverDraft.parameters;
        wallpaper_picker(selection, true);
        const auto path = fs::u8path(selection.shader);
        if (preview && previewPath != path) release_preview();
        shader_parameters(path, selection.parameters);
        wallpaper_preview(path, selection.parameters, true);
        swui::section("Rendering");
        swui::form("screensaver-display", {swui::frame_rate(saverDraft.fps), swui::render_scale(saverDraft.scale), swui::allow_hdr(saverDraft.allowHDR)});
        swui::form("screensaver-output", {swui::hdr_output(saverDraft.packedHDR, saverDraft.allowHDR)});
        saverDraft.shader = std::move(selection.shader);
        saverDraft.parameters = std::move(selection.parameters);
        swui::row({swui::button("Restore defaults", [&] { saverDraft = {}; release_preview(); }, true, nullptr, "Restore the default screensaver wallpaper and rendering settings. Changes are saved when you select Apply.")});
    }
    void general_page() {
        general();
        performance();
        display_preferences();
    }
    std::optional<fs::path> pick_theme(bool write) {
        ComPtr<IFileDialog> dlg;
        if (write)
            require(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)), "Export appearance dialog");
        else
            require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)), "Import appearance dialog");
        COMDLG_FILTERSPEC filter[] = {{L"ShaderWall appearance", L"*.toml"}};
        require(dlg->SetFileTypes(1, filter), "Appearance filter");
        require(dlg->SetDefaultExtension(L"toml"), "Appearance extension");
        require(dlg->SetOptions(FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | (write ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST)), "Appearance options");
        auto hr = dlg->Show(hwnd);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return std::nullopt;
        require(hr, "Appearance selection");
        return dialog_path(dlg.Get());
    }
    void appearance_panel() {
        auto& p = appearance.prefs;
        swui::form("appearance", {{"Theme", [&](float w) {const char* current=p.theme=="system"?"Follow Windows":swtheme::preset(p.theme).name;ImGui::SetNextItemWidth(w);if(ImGui::BeginCombo("##palette",current)){if(ImGui::Selectable("Follow Windows",p.theme=="system"))p.theme="system";for(const auto& t:swtheme::presets)if(ImGui::Selectable(t.name,p.theme==t.id))p.theme=t.id;ImGui::EndCombo();} }, "Choose the appearance of the settings interface."}, swui::toggle("Custom accent", p.customAccent, "Override the theme's accent colour."), {"Accent colour", [&](float) {ImGui::BeginDisabled(!p.customAccent);auto rgb=swtheme::color(p.accent);float v[]{rgb.x,rgb.y,rgb.z};if(ImGui::ColorEdit3("##accent",v,ImGuiColorEditFlags_NoInputs))p.accent=(static_cast<swtheme::RGB>(std::lround(v[0]*255))<<16)|(static_cast<swtheme::RGB>(std::lround(v[1]*255))<<8)|static_cast<swtheme::RGB>(std::lround(v[2]*255));ImGui::EndDisabled(); }, p.customAccent ? "Colour used for selections, focus and primary controls." : "Enable Custom accent to change this colour."}, swui::toggle("Compact layout", p.compact, "Reduce spacing and control heights."), swui::range("UI scale (%)", p.scale, .85, 1.5, 100, "%.0f", "Adjust the size of text and controls independently of Windows display scaling.")});
        swui::row({swui::button("Restore defaults", [&] { p = swtheme::Preferences{}; }, true, nullptr, "Restore ShaderWall's default appearance."), swui::button("Import theme...", [&] { action([&] {auto f=pick_theme(false);if(f)p=swtheme::load(*f); }, "Could not import theme."); }, true, nullptr, "Load appearance settings from a file."), swui::button("Export theme...", [&] { action([&] {auto f=pick_theme(true);if(f){for(const auto& protectedPath : {config,saverPath,appearance.path}){std::error_code ec;if(fs::equivalent(*f,protectedPath,ec)||fs::absolute(*f).lexically_normal()==fs::absolute(protectedPath).lexically_normal())throw std::runtime_error("Choose a separate export file");}swsettings::atomic_save_bytes(*f,swtheme::serialize(p));} }, "Could not export theme."); }, true, nullptr, "Save the current appearance settings to a file.")});
    }
    // Page order is defined once, in build_pages(). Navigation, the scope map and
    // the export self-test resolve indices through these two helpers rather than
    // recomputing "display count + N".
    std::vector<swui::Page> build_pages() const {
        std::vector<swui::Page> pages;
        pages.reserve(displays.size() + 5);
        pages.push_back({"general", "General"});
        pages.push_back({"library", "Library"});
        pages.push_back({"screensaver", "Screensaver"});
        for (size_t i = 0; i < displays.size(); ++i) {
            auto id = utf8(displays[i].id.empty() ? displays[i].name : displays[i].id);
            pages.push_back({id, i < descriptions.size() && !descriptions[i].empty() ? descriptions[i] : utf8(displays[i].name), std::to_string(displays[i].area.right - displays[i].area.left) + u8" × " + std::to_string(displays[i].area.bottom - displays[i].area.top) + u8" · " + runtime_state(static_cast<int>(i)), "Displays"});
        }
        pages.push_back({"appearance", "Appearance", {}, "Settings"});
        pages.push_back({"diagnostics", "Diagnostics", {}, "Settings"});
        return pages;
    }
    // The display pages occupy [first_display, first_display + display_count).
    static size_t first_display(int displays) { return 3; }
    int page_index(const char* id) const {
        const auto pages = build_pages();
        for (size_t i = 0; i < pages.size(); ++i)
            if (pages[i].id == id) return static_cast<int>(i);
        return 0;
    }
    std::string page_id(int index) const {
        const auto pages = build_pages();
        if (index < 0 || static_cast<size_t>(index) >= pages.size()) return {};
        return pages[static_cast<size_t>(index)].id;
    }
    // Scope follows the page id, not an index offset from the display count, so
    // reordering the list cannot hand one page another page's save controls.
    swscope::Scope page_scope(int index) const {
        if (index < 0) return swscope::Scope::Desktop;
        if (display_for_page(index, static_cast<int>(displays.size())) >= 0) return swscope::Scope::Desktop;
        const auto id = page_id(index);
        if (id == "library") return swscope::Scope::Library;
        if (id == "screensaver") return swscope::Scope::Screensaver;
        if (id == "appearance") return swscope::Scope::Appearance;
        if (id == "diagnostics") return swscope::Scope::Diagnostics;
        return swscope::Scope::Desktop;
    }
    // The display page for a page index, or -1 when the index is not a display.
    int display_for_page(int index, int displays) const {
        const auto first = static_cast<int>(first_display(displays));
        return index >= first && index < first + displays ? index - first : -1;
    }
    void draw() {
        notices.select(page_scope(section));
        if (seedLibrary) {
            swscope::Notices::Guard scope(notices, swscope::Scope::Library);
            seedLibrary = false;
            libraryLoaded = true;
            action([&] {library=swlibrary::scan(library_root());seed_library(library);library=swlibrary::scan(library_root());queue_thumbnails(); });
        }
        pump_thumbnails();
        galleryCache.begin_frame();
        if (refreshRequested) {
            swscope::Notices::Guard scope(notices, swscope::Scope::Desktop);
            refreshRequested = false;
            auto old = activeDisplay;
            if (refresh()) {
                const auto count = static_cast<int>(displays.size());
                section = old == "library" ? count + 1 : old == "screensaver" ? count + 2
                    : old == "appearance"                                     ? count + 3
                    : old == "diagnostics"                                    ? count + 4
                                                                              : 0;
                for (size_t i = 0; i < displays.size(); ++i)
                    if (utf8(displays[i].id.empty() ? displays[i].name : displays[i].id) == old) section = static_cast<int>(i + 1);
                lastTab = -1;
            }
        }
        {
            swscope::Notices::Guard scope(notices, swscope::Scope::Library);
            if (refreshLibraryPending) {
                refreshLibraryPending = false;
                action([&] { refresh_library(); }, "Could not refresh the Library.");
            }
            poll_import();
        }
        auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::Begin("ShaderWall settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        auto palette = appearance.colors();
        // One list is the single source of page order. The dispatch below, the
        // scope mapping and the export self-test read it instead of recomputing
        // "display count + N" at four separate call sites.
        const auto tabs = build_pages();
        if (section < 0 || static_cast<size_t>(section) >= tabs.size()) section = 0;
        const auto scope = page_scope(section);
        notices.select(scope);
        const bool desktop = scope == swscope::Scope::Desktop, saver = scope == swscope::Scope::Screensaver, theme = scope == swscope::Scope::Appearance;
        const bool modified = desktop ? dirty() : saver ? saver_dirty()
                                                        : theme && appearance_dirty();
        const auto footer = swscope::footer(scope, notices.active, modified, desktop ? loaded : saver ? saverLoaded
                                                                                                      : theme,
            desktop ? loaded && !original : saver && saverLoaded && !saverOriginal, saver && saverRepair, desktop && modified && !sweditor::live_compatible(base, draft));
        std::string summary = footer.text;
        if (summary.empty() && scope == swscope::Scope::Library) summary = std::to_string(library.size()) + (library.size() == 1 ? " wallpaper" : " wallpapers");
        if (summary.empty() && scope == swscope::Scope::Diagnostics) {
            swwin::Handle owner(OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\ShaderWall.DesktopOwner"));
            if (owner.valid()) summary = "ShaderWall running";
        }
        const auto statusColor = error ? palette.error : modified || (saver && saverRepair) ? palette.warning
                                                                                            : palette.muted;
        std::vector<swui::Slot> actions{swui::status_slot(summary, statusColor)};
        if (!notices.active.detail.empty()) actions.push_back(swui::button("Details", [&] { detailsNotice = notices.active; ImGui::OpenPopup("Error details"); }, true, nullptr, "Show additional information about this message."));
        if (footer.controls) {
            actions.push_back(swui::button("Revert", [&, scope] { discardScope = scope; ImGui::OpenPopup("Discard changes?"); }, footer.revert, nullptr, footer.revert ? "Discard unsaved changes and restore saved settings." : nullptr));
            const char* help = desktop ? "Save all desktop wallpaper settings, including changes made on other display pages." : saver ? "Save settings for the next time the screensaver starts."
                                                                                                                                       : "Save the current appearance settings.";
            actions.push_back(swui::button("Apply", [&, scope] { if (scope == swscope::Scope::Desktop) save(); else if (scope == swscope::Scope::Screensaver) save_saver(); else save_appearance(); }, footer.apply, &palette, footer.apply ? help : nullptr));
        }
        swui::Chrome chrome;
        chrome.appName = "ShaderWall";
        chrome.version = SW_VERSION_LABEL;
        chrome.mark = reinterpret_cast<ImTextureID>(headerMark);
        chrome.icon = [](const swui::Page& page, ImVec2 pos, float size, ImU32 color) {
            if (page.group == "Displays") return swui::icon::monitor(pos, size, color);
            if (page.id == "library") return swui::icon::gallery(pos, size, color);
            if (page.id == "screensaver") return swui::icon::clock(pos, size, color);
            if (page.id == "appearance") return swui::icon::sliders(pos, size, color);
            if (page.id == "diagnostics") return swui::icon::pulse(pos, size, color);
            swui::icon::list(pos, size, color);
        };
        swui::workspace(tabs, section, lastTab, chrome, [&](int tab) {
            const auto& page = tabs.at(static_cast<size_t>(tab));
            if (activeDisplay != page.id) {
                release_preview();
                galleryCache.clear();
                if (page.id == "diagnostics") logRead = false;
                activeDisplay = page.id;
            }
            if (page.id == "general")
                general_page();
            else if (page.id == "library")
                library_tab();
            else if (page.id == "screensaver")
                screensaver_page();
            else if (page.id == "appearance")
                appearance_panel();
            else if (page.id == "diagnostics")
                diagnostics_panel();
            else
                display_page(display_for_page(tab, static_cast<int>(displays.size()))); }, actions);
        if (ImGui::BeginPopupModal("Discard changes?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(swscope::discard_message(discardScope));
            swui::row({swui::button("Discard", [&] {const bool ok=discardScope==swscope::Scope::Desktop?reload():discardScope==swscope::Scope::Screensaver?reload_saver():revert_appearance();if(ok)ImGui::CloseCurrentPopup(); }), swui::button("Cancel", [] { ImGui::CloseCurrentPopup(); })});
            ImGui::EndPopup();
        }
        error_details_dialog();
        if (closePrompt) {
            closePrompt = false;
            closeError = false;
            ImGui::OpenPopup("Unsaved changes");
        }
        if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Save your changes before closing ShaderWall Settings?");
            if (dirty()) ImGui::BulletText("Desktop wallpaper settings");
            if (saver_dirty()) ImGui::BulletText("Screensaver settings");
            if (appearance_dirty()) ImGui::BulletText("Appearance settings");
            if (closeError) ImGui::TextWrapped("Could not save all changes.");
            swui::row({swui::button("Cancel", [] { ImGui::CloseCurrentPopup(); }), swui::button("Discard", [&] {closeApproved=true;ImGui::CloseCurrentPopup(); }), swui::button("Save", [&] {if(save_all_dirty()){closeApproved=true;ImGui::CloseCurrentPopup();}else closeError=true; }, true, &palette)});
            ImGui::EndPopup();
        }
        ImGui::End();
    }
};
// Private directory and app-owned WARP surface; no user library access.
void session_log_self_test() {
    auto root = fs::temp_directory_path() / fs::u8path("ShaderWall-log-" + swlibrary::new_id());
    if (!fs::create_directory(root)) throw std::runtime_error("Cannot create private log test directory");
    struct Clean {
        fs::path path;
        ~Clean() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } clean{root};
    const auto path = root / L"session.log";
    if (swlog::read_tail(path)) throw std::runtime_error("Missing log returned data");
    struct Writer {
        int fd;
        ~Writer() { _close(fd); }
    } writer{swlog::open_writer(path)};
    auto write = [&](const std::string& text) { if (_write(writer.fd, text.data(), static_cast<unsigned>(text.size())) != static_cast<int>(text.size())) throw std::runtime_error("Cannot write test log"); };
    write("First line\nSecond line\n");
    auto first = swlog::read_tail(path);
    if (!first || first->truncated || first->text != "First line\nSecond line\n") throw std::runtime_error("Concurrent log read failed");
    write(std::string(swlog::maxBytes + 1, 'x') + "\nLatest line\n");
    auto recent = swlog::read_tail(path);
    if (!recent || !recent->truncated || recent->text != "Latest line\n") throw std::runtime_error("Bounded concurrent log read failed");
    write("Next line\n");
    auto next = swlog::read_tail(path);
    if (!next || next->text != "Latest line\nNext line\n") throw std::runtime_error("Log refresh failed");
}
void library_self_test(ID3D11Device* d, ID3D11DeviceContext* c, bool offline) {
    auto root = fs::temp_directory_path() / fs::u8path("ShaderWall-library-" + swlibrary::new_id());
    if (!fs::create_directory(root)) throw std::runtime_error("Cannot create private library test directory");
    struct Clean {
        fs::path p;
        ~Clean() noexcept {
            std::error_code ec;
            try {
                fs::remove_all(p, ec);
            } catch (...) {
            }
        }
    } clean{root};
    auto source = root / L"source.hlsl";
    swlibrary::write(source, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
    shader_source::Handle stop(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!stop.h) throw std::runtime_error("Library test event creation failed");
    auto e = swlibrary::import_wallpaper(root / L"library", app_dir(), source, {}, "Test wallpaper", stop.h);
    if (swlibrary::scan(root / L"library").size() != 1) throw std::runtime_error("Library import missing");
    auto loaded = shader_source::prepare(e.payload, stop.h);
    swpreview::Preview p(d, c, loaded);
    p.tick(Clock::now());
    auto pixels = swlibrary::capture(d, c, p.image.Get());
    if (pixels.size() != swlibrary::thumbBytes || static_cast<unsigned char>(pixels[0]) != 255 || pixels[1] != 0 || pixels[2] != 0 || static_cast<unsigned char>(pixels[3]) != 255) throw std::runtime_error("Thumbnail readback mismatch");
    swsettings::atomic_save_bytes(e.folder / L"thumbnail.rgba", pixels);
    auto thumb = swlibrary::load_thumbnail(d, e.folder);
    if (swlibrary::capture(d, c, thumb.Get()) != pixels) throw std::runtime_error("Thumbnail upload mismatch");
    {
        swgallery::ThumbnailCache cache;
        cache.begin_frame();
        auto* first = swgallery::thumbnail(cache, d, e.folder);
        if (!first || !*first || swlibrary::capture(d, c, first->Get()) != pixels) throw std::runtime_error("Gallery cache pixel mismatch");
        auto* missing = swgallery::thumbnail(cache, d, root / L"missing");
        if (!missing || *missing) throw std::runtime_error("Gallery negative cache mismatch");
        cache.invalidate(e.folder);
        if (swgallery::thumbnail(cache, d, e.folder) != first) throw std::runtime_error("Gallery invalidation released a current-frame texture");
        cache.begin_frame();
        auto* refreshed = swgallery::thumbnail(cache, d, e.folder);
        if (!refreshed || !*refreshed || swlibrary::capture(d, c, refreshed->Get()) != pixels) throw std::runtime_error("Gallery refresh pixel mismatch");
    }
    swlibrary::write(source, "not a shader");
    bool rejected = false;
    try {
        (void)swlibrary::import_wallpaper(root / L"library", app_dir(), source, {}, "Invalid", stop.h);
    } catch (const std::exception&) {
        rejected = true;
    }
    if (!rejected || swlibrary::scan(root / L"library").size() != 1) throw std::runtime_error("Failed import committed an entry");
    SetEvent(stop.h);
    rejected = false;
    try {
        (void)swlibrary::import_wallpaper(root / L"library", app_dir(), source, {}, "Cancelled", stop.h);
    } catch (const std::exception&) {
        rejected = true;
    }
    if (!rejected || swlibrary::scan(root / L"library").size() != 1) throw std::runtime_error("Cancelled import committed an entry");
    if (offline) {
        ResetEvent(stop.h);
        auto dir = app_dir();
        auto glsl = swlibrary::import_wallpaper(root / L"library", dir, dir / L"shaders" / L"static-gradient.glsl", {}, "GLSL", stop.h);
        if (swlibrary::extension(glsl.payload) != ".swp" || swp::parse(swlibrary::read(glsl.payload, swp::MaxPackage)).hdr) throw std::runtime_error("GLSL import did not produce SDR SWP7");
        auto graph = swlibrary::import_wallpaper(root / L"library", dir, dir / L"fixtures" / L"graph.json", dir / L"fixtures" / L"assets.json", "Graph", stop.h);
        auto pkg = swp::parse(swlibrary::read(graph.payload, swp::MaxPackage));
        if (pkg.passes.size() != 5 || pkg.assets.empty() || pkg.hdr) throw std::runtime_error("JSON import did not preserve graph/assets");
        rejected = false;
        try {
            (void)swlibrary::import_wallpaper(root / L"library", dir, dir / L"fixtures" / L"graph.json", {}, "Missing assets", stop.h);
        } catch (const std::exception& ex) {
            rejected = std::string(ex.what()).find("Missing local asset mapping") != std::string::npos;
        }
        if (!rejected || swlibrary::scan(root / L"library").size() != 3) throw std::runtime_error("Missing asset import did not fail cleanly");
    }
}
// Hidden WARP validation: actual shared renderer, preview target and transaction failure.
void preview_self_test(ID3D11Device* d, ID3D11DeviceContext* c) {
    auto sample = [&](ID3D11ShaderResourceView* view) {ComPtr<ID3D11Resource> resource;view->GetResource(&resource);ComPtr<ID3D11Texture2D> texture,staging;require(resource.As(&texture),"preview resource");D3D11_TEXTURE2D_DESC td{};texture->GetDesc(&td);td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;td.MiscFlags=0;require(d->CreateTexture2D(&td,nullptr,&staging),"preview staging");c->CopyResource(staging.Get(),texture.Get());D3D11_MAPPED_SUBRESOURCE map{};require(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&map),"preview readback");std::array<unsigned char,4> pixel{};std::memcpy(pixel.data(),map.pData,4);c->Unmap(staging.Get(),0);return pixel; };
    shader_source::Loaded source{shader_source::Kind::Hlsl, "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}", {}};
    {
        swpreview::Preview p(d, c, source);
        p.tick(Clock::now());
        if (sample(p.image.Get()) != std::array<unsigned char, 4>{255, 0, 0, 255}) throw std::runtime_error("SDR preview pixel mismatch");
        auto* old = p.renderer->ps.Get();
        bool rejected = false;
        try {
            p.renderer->load_text("not a shader");
        } catch (const std::exception&) {
            rejected = true;
        }
        if (!rejected || p.renderer->ps.Get() != old || !p.renderer->cadence.presented || p.renderer->needs_frame()) throw std::runtime_error("Invalid replacement altered live shader");
        p.renderer->load_text("void mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}");
        if (!p.renderer->needs_frame()) throw std::runtime_error("Replacement did not rearm static draw");
        p.renderer->render({320, 180, 1, 0, 0, 0, {0, 0}});
        c->OMSetRenderTargets(0, nullptr, nullptr);
        if (sample(p.image.Get()) != std::array<unsigned char, 4>{0, 255, 0, 255}) throw std::runtime_error("Replacement pixel mismatch");
    }
    {
        source.source = R"(// @shaderwall param float gain 0.25 0 1 "Gain"
// @shaderwall param int count 1 0 4 "Count"
// @shaderwall param bool enabled true "Enabled"
// @shaderwall param enum mode 1 "Mode" "A" "B"
// @shaderwall param color tint 1 0 0 "Tint"
// @shaderwall preset "Test appearance" gain .75 count 2 tint .5 0 0
void mainImage(out float4 c,float2 p){c=float4(swParam_gain, float(swParam_count)*.25, swParam_enabled && swParam_mode==1 ? swParam_tint.r : 0, 1);})";
        swpreview::Preview a(d, c, source), b(d, c, source);
        auto draw = [&](swpreview::Preview& p) {
            p.renderer->render({320, 180, 1, 0, 0, 0, {0, 0}});
            p.renderer->cadence.presented_ok();
            c->OMSetRenderTargets(0, nullptr, nullptr);
            return sample(p.image.Get());
        };
        auto* shader = a.renderer->ps.Get();
        auto base = draw(a);
        bool invalidReplacement = false;
        try {
            a.renderer->load_text("void mainImage(out float4 c,float2 p){c=float4(0,0,0,1);}", {{"gain", .5f}});
        } catch (const std::exception&) {
            invalidReplacement = true;
        }
        if (!invalidReplacement || a.renderer->ps.Get() != shader || a.renderer->needs_frame() || draw(a) != base) throw std::runtime_error("Invalid replacement parameters altered active shader");
        if (base != std::array<unsigned char, 4>{64, 64, 255, 255} || a.renderer->needs_frame() || a.renderer->inputs.parameters.Get() == b.renderer->inputs.parameters.Get()) throw std::runtime_error("Native parameter defaults/static state");
        const swparam::Overrides values{{"gain", .75f}, {"count", int32_t(2)}, {"enabled", true}, {"mode", int32_t(1)}, {"tint", swparam::Color{.5f, 0, 0}}};
        const auto& presets = a.renderer->inputs.schema.presets;
        if (presets.size() != 1 || !a.renderer->set_parameters(presets.front().values) || !a.renderer->needs_frame() || a.renderer->ps.Get() != shader) throw std::runtime_error("Parameter edit did not rearm static shader");
        auto pixel = draw(a);
        if (pixel != std::array<unsigned char, 4>{191, 128, 55, 255} || draw(b) != base || a.renderer->set_parameters(values) || a.renderer->needs_frame()) throw std::runtime_error("Native parameter values or independent output mismatch");
        bool rejected = false;
        try {
            a.renderer->set_parameters({{"gain", 2.f}});
        } catch (const std::exception&) {
            rejected = true;
        }
        if (!rejected || a.renderer->needs_frame() || draw(a) != pixel) throw std::runtime_error("Rejected parameter edit changed output");
        auto code = compile(swnative::wrap(source.source), "ps_5_0");
        rejected = false;
        try {
            (void)shader_source::inspect_bindings(std::string(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize()));
        } catch (const std::exception&) {
            rejected = true;
        }
        if (!rejected) throw std::runtime_error("Raw DXBC accepted metadata-dependent parameters");
        a.renderer->set_parameters({});
        if (!a.renderer->needs_frame() || draw(a) != base) throw std::runtime_error("Parameter reset failed");
        Microsoft::WRL::ComPtr<ID3D11Buffer> bound;
        c->PSGetConstantBuffers(swparam::parameterSlot, 1, &bound);
        if (bound) throw std::runtime_error("Parameter buffer retained by context");
        source.source = "// @shaderwall cursor\nvoid mainImage(out float4 c,float2 p){c=float4(iCursor/float2(320,180),(iCursorValid!=0 && (iCursorButtons&1)!=0) ? 1.0 : 0.0,1);}";
        a.renderer->load_text(source.source);
        if (!a.renderer->uses_cursor() || a.renderer->cadence.renderOnce || draw(a) != std::array<unsigned char, 4>{0, 0, 0, 255}) throw std::runtime_error("Cursor default or cadence mismatch");
        a.renderer->set_cursor({160, 90, 1, 1});
        if (draw(a) != std::array<unsigned char, 4>{128, 128, 255, 255}) throw std::runtime_error("Cursor injected values mismatch");
        a.renderer->set_cursor({320, 90, 1, 1});
        if (draw(a) != std::array<unsigned char, 4>{0, 0, 0, 255}) throw std::runtime_error("Invalid cursor not neutralized");
        {
            swpreview::Preview pointerPreview(d, c, source);
            pointerPreview.tick(Clock::now(), {160, 90, 1, 1});
            if (sample(pointerPreview.image.Get()) != std::array<unsigned char, 4>{128, 128, 255, 255}) throw std::runtime_error("Preview cursor injection mismatch");
        }
        a.renderer->load_text("void mainImage(out float4 c,float2 p){c=float4(0,0,0,1);}");
        if (a.renderer->uses_cursor() || a.renderer->inputs.parameters || a.renderer->inputs.cursorBuffer) throw std::runtime_error("Legacy shader retained input buffers");
    }
    {
        source.source = "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(0.25,0.5,0.1,1);}";
        swpreview::Preview p(d, c, source);
        p.tick(Clock::now());
        auto pixel = sample(p.image.Get());
        if (pixel[0] < 135 || pixel[0] > 139 || pixel[1] < 185 || pixel[1] > 189 || pixel[2] < 86 || pixel[2] > 90 || pixel[3] != 255) throw std::runtime_error("HDR preview tone mapping mismatch");
    }
}
struct Gui {
    Appearance appearance;
    HWND hwnd = nullptr;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> rt;
    bool imgui = false, win = false, dx = false, testing = false;
    UINT resizeW = 0, resizeH = 0;
    bool close = false, closeRequested = false;
    swgallery::ThumbnailCache fixtureGallery;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mark;
    Editor* editor = nullptr;
    void process_close() {
        if (editor && editor->closeApproved) {
            close = true;
            return;
        }
        if (!std::exchange(closeRequested, false)) return;
        if (editor && editor->any_dirty()) {
            editor->closePrompt = true;
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            return;
        }
        close = true;
    }
    void target() {
        ComPtr<ID3D11Texture2D> back;
        require(swap->GetBuffer(0, IID_PPV_ARGS(&back)), "GUI backbuffer");
        require(dev->CreateRenderTargetView(back.Get(), nullptr, &rt), "GUI render target");
    }
    void load_mark() {
        auto info = FindResourceW(nullptr, MAKEINTRESOURCEW(SW_MARK_ID), RT_RCDATA);
        if (!info) return;
        const DWORD size = SizeofResource(nullptr, info);
        auto* bytes = static_cast<const unsigned char*>(LoadResource(nullptr, info));
        if (!bytes || size < 32u * 32u * 4u) return;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = 32;
        d.Height = 32;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initial{bytes, 32u * 4u, 0};
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(dev->CreateTexture2D(&d, &initial, &texture))) return;
        dev->CreateShaderResourceView(texture.Get(), nullptr, &mark);
    }
    void init(HWND window, bool test) {
        hwnd = window;
        testing = test;
        DXGI_SWAP_CHAIN_DESC d{};
        d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BufferDesc.Width = 0;
        d.BufferDesc.Height = 0;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.OutputWindow = hwnd;
        d.Windowed = TRUE;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, test ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &swap, &dev, nullptr, &ctx);
        if (!test && FAILED(hr)) {
            swap.Reset();
            dev.Reset();
            ctx.Reset();
            hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &swap, &dev, nullptr, &ctx);
        }
        require(hr, "Settings D3D11 device");
        target();
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        imgui = true;
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        appearance.fonts();
        appearance.update(hwnd);
        win = ImGui_ImplWin32_Init(hwnd);
        if (!win) throw std::runtime_error("ImGui Win32 init failed");
        dx = ImGui_ImplDX11_Init(dev.Get(), ctx.Get());
        if (!dx) throw std::runtime_error("ImGui DX11 init failed");
    }
    void frame(bool test, bool layoutTest = false) {
        if (resizeW && resizeH) {
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            rt.Reset();
            require(swap->ResizeBuffers(0, resizeW, resizeH, DXGI_FORMAT_UNKNOWN, 0), "Settings resize");
            resizeW = resizeH = 0;
            target();
        }
        appearance.update(hwnd);
        if (!mark && dev) load_mark();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        swgallery::ThumbnailCache testGallery;
        if (test && !layoutTest) {
            ImGui::SetNextWindowPos(ImVec2(10, 10));
            ImGui::SetNextWindowSize(ImVec2(440, 480));
            ImGui::Begin("Private validation");
            ImGui::TextUnformatted("ShaderWall settings");
            bool enabled = true;
            swtheme::toggle("Adaptive performance", &enabled, appearance.colors());
            ImGui::BeginDisabled();
            swtheme::toggle("Disabled option", &enabled, appearance.colors());
            ImGui::EndDisabled();
            swtheme::primary("Apply", appearance.colors());
            swdiag::History history;
            swdiag::Frame metric;
            metric.pid = 1;
            metric.session = 1;
            metric.count = 1;
            metric.tick = 1000;
            metric.rows[0].fps = 20;
            metric.rows[0].target = 20;
            metric.rows[0].gpuMean = .02;
            metric.rows[0].gpuMax = .03;
            metric.rows[0].gpuSamples = 10;
            metric.rows[0].state = swdiag::State::Rendering;
            history.ingest(metric);
            metric.tick = 2000;
            metric.rows[0].fps = 0;
            metric.rows[0].state = swdiag::State::Static;
            history.ingest(metric);
            if (ImGui::BeginChild("##test-charts", ImVec2(0, 230), ImGuiChildFlags_None)) {
                if (swdiag::graphs(history, 0, 2000, appearance.colors()) <= 0) throw std::runtime_error("Hidden GUI generated no chart geometry");
            }
            ImGui::EndChild();
            fixtureGallery.begin_frame();
            std::vector<swlibrary::Entry> cards{{L"gallery-test-a", L"wallpaper.hlsl", "Test ## literal", false}, {L"gallery-test-b", L"wallpaper.swp", "HDR test", true}};
            D3D11_TEXTURE2D_DESC testDesc{};
            testDesc.Width = 1;
            testDesc.Height = 1;
            testDesc.MipLevels = 1;
            testDesc.ArraySize = 1;
            testDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            testDesc.SampleDesc.Count = 1;
            testDesc.Usage = D3D11_USAGE_IMMUTABLE;
            testDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const unsigned char texel[]{255, 0, 0, 255};
            D3D11_SUBRESOURCE_DATA initial{texel, 4, 0};
            ComPtr<ID3D11Texture2D> testTexture;
            swgallery::Thumb testView;
            require(dev->CreateTexture2D(&testDesc, &initial, &testTexture), "Gallery test texture");
            require(dev->CreateShaderResourceView(testTexture.Get(), nullptr, &testView), "Gallery test view");
            (void)testGallery.get(cards[0].folder, [&](const auto&) { return testView; });
            (void)testGallery.get(cards[1].folder, [](const auto&) { return swgallery::Thumb{}; });
            if (ImGui::BeginChild("##test-gallery", ImVec2(0, 230), ImGuiChildFlags_Borders)) {
                (void)swgallery::grid(cards, {0, 1}, 0, testGallery, dev.Get(), appearance.colors());
            }
            ImGui::EndChild();
            ImGui::End();
        } else {
            editor->headerMark = mark.Get();
            editor->draw();
        }
        ImGui::Render();
        auto bg = swtheme::color(appearance.colors().background);
        float clear[4]{bg.x, bg.y, bg.z, 1};
        auto* r = rt.Get();
        ctx->OMSetRenderTargets(1, &r, nullptr);
        ctx->ClearRenderTargetView(r, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        // The draw list holds the preview view by raw pointer and the backend only
        // binds it here. Releasing any earlier leaves PSSetShaderResources with a
        // dangling ID3D11ShaderResourceView and faults inside the display driver.
        if (editor) editor->apply_preview_release();
        if (!test) {
            auto result = swap->Present(1, 0);
            require(result, "Settings present");
        }
    }
    ~Gui() {
        if (dx) ImGui_ImplDX11_Shutdown();
        if (win) ImGui_ImplWin32_Shutdown();
        if (imgui) ImGui::DestroyContext();
    }
};
Gui* gui = nullptr;
LRESULT CALLBACK wnd(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (gui && gui->imgui && ImGui_ImplWin32_WndProcHandler(w, m, a, b)) return TRUE;
    switch (m) {
    case WM_SIZE:
        if (gui && a != SIZE_MINIMIZED) {
            gui->resizeW = LOWORD(b);
            gui->resizeH = HIWORD(b);
            // Modal dialogs can dispatch WM_SIZE inside an active ImGui frame.
            // Only the outer message loop may render or resize GPU resources.
        }
        return 0;
    case WM_GETMINMAXINFO: {
        auto* p = reinterpret_cast<MINMAXINFO*>(b);
        p->ptMinTrackSize = {640, 500};
        return 0;
    }
    case WM_DPICHANGED: {
        auto* r = reinterpret_cast<RECT*>(b);
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:
        if (gui) gui->closeRequested = true;
        return 0;
    case WM_DISPLAYCHANGE:
        if (gui && gui->editor && !gui->testing) gui->editor->refreshRequested = true;
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, a, b);
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    bool test = false, offlineTest = false;
    HWND hwnd = nullptr;
    int code = 0;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) return 1;
    try {
        shader_source::Handle cancel(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!cancel.h) throw std::runtime_error("Cannot create preview cancellation event");
        stopEvent = cancel.h;
        int argc = 0;
        LPWSTR* raw = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!raw) throw std::runtime_error("Cannot parse settings arguments");
        std::unique_ptr<wchar_t*, decltype(&LocalFree)> args(raw, LocalFree);
        bool custom = false, scaleExport = false, openSaver = false;
        fs::path config;
        for (int i = 1; i < argc; ++i) {
            std::wstring a = raw[i];
            if ((a == L"--self-test" || a == L"--self-test-import") && argc == 2) {
                test = true;
                offlineTest = a == L"--self-test-import";
            } else if (a == L"--export-pages" && exportDir.empty()) {
                test = true;
                exportDir = swlibrary::fs::absolute(swcli::value(argc, raw, i));
            } else if (a == L"--tall" && !tallExport) {
                tallExport = true;
            } else if (a == L"--ui-scale" && !scaleExport) {
                const double scale = swcli::number(swcli::value(argc, raw, i));
                if (scale < .85 || scale > 1.5) throw std::runtime_error("Export UI scale must be 0.85..1.5");
                exportScale = static_cast<float>(scale);
                scaleExport = true;
            } else if (a == L"--config" && !custom) {
                config = fs::absolute(swcli::value(argc, raw, i));
                custom = true;
            } else if (a == L"--screensaver" && !openSaver) {
                openSaver = true;
            } else
                throw std::runtime_error("Expected --config FILE, --screensaver, --self-test, --self-test-import or --export-pages DIR [--tall] [--ui-scale N]");
        }
        if ((test && (custom || openSaver)) || ((tallExport || scaleExport) && exportDir.empty())) throw std::runtime_error("Conflicting editor arguments");
        if (!custom && !test) config = swsettings::default_path().parent_path() / L"multi.toml";
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Gui state;
        gui = &state;
        WNDCLASSW wc{};
        wc.lpfnWndProc = wnd;
        wc.hInstance = instance;
        wc.lpszClassName = L"ShaderWallSettingsWindow";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(SW_ICON_ID));
        if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register settings window");
        hwnd = CreateWindowExW(0, wc.lpszClassName, L"ShaderWall Settings", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 940, 780, nullptr, nullptr, instance, nullptr);
        if (!hwnd) throw std::runtime_error("Cannot create settings window");
        state.init(hwnd, test);
        if (test) {
            if (!exportDir.empty()) {
                RECT framed{0, 0, 940, tallExport ? 1345 : 780};
                AdjustWindowRect(&framed, WS_OVERLAPPEDWINDOW, FALSE);
                SetWindowPos(hwnd, nullptr, 0, 0, framed.right - framed.left, framed.bottom - framed.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            // A fixed name keeps the export reproducible: the General page prints this
            // path. The self-test runs one process at a time and removes its probe.
            auto probe = fs::temp_directory_path() / L"ShaderWall-event-selftest.toml";
            struct ProbeCleanup {
                fs::path path;
                ~ProbeCleanup() {
                    std::error_code ec;
                    fs::remove(path, ec);
                    fs::remove(fs::path(path.wstring() + L".other"), ec);
                }
            } probeCleanup{probe};
            HANDLE event = CreateEventW(nullptr, FALSE, FALSE, sweditor::event_name(probe).c_str());
            if (!event) throw std::runtime_error("Hidden profile event creation failed");
            bool notified = sweditor::notify(probe) && WaitForSingleObject(event, 0) == WAIT_OBJECT_0 && WaitForSingleObject(event, 0) == WAIT_TIMEOUT;
            CloseHandle(event);
            if (!notified) throw std::runtime_error("Hidden profile notification failed");
            {
                swdiag::Publisher publisher(probe);
                publisher.publish("private diagnostic fixture");
                auto data = swdiag::read(probe);
                if (!data || *data != "private diagnostic fixture" || swdiag::read(probe.wstring() + L".other")) throw std::runtime_error("Diagnostics mapping failed");
                const std::string full(swdiag::capacity, 'x');
                publisher.publish(full);
                if (swdiag::read(probe) != full) throw std::runtime_error("Diagnostics capacity failure");
            }
            if (swdiag::read(probe)) throw std::runtime_error("Diagnostics mapping survived publisher");
            {
                swdiag::Publisher publisher(probe);
                swdiag::RequestLease lease(probe);
                swdiag::Frame f;
                f.pid = 1;
                f.session = 123;
                f.count = 1;
                f.rows[0].fps = 15;
                f.rows[0].target = 20;
                publisher.publish("structured", f);
                auto packet = swdiag::read_packet(probe);
                if (!packet || !swdiag::valid(packet->frame) || packet->frame.rows[0].fps != 15 || lease.active() || swdiag::request(probe.wstring() + L".other") || !swdiag::request(probe) || !lease.active()) throw std::runtime_error("Structured diagnostics/request test failed");
                f.rows[0].fps = 12;
                publisher.publish(std::string(swdiag::capacity + 1, 'x'), f);
                packet = swdiag::read_packet(probe);
                if (!packet || !swdiag::valid(packet->frame) || packet->frame.rows[0].fps != 12 || packet->text.find("exceed snapshot capacity") == std::string::npos) throw std::runtime_error("Oversized details suppressed structured diagnostics");
            }
            if (swdiag::request(probe)) throw std::runtime_error("Diagnostics request survived engine");
            preview_self_test(state.dev.Get(), state.ctx.Get());
            if (exportDir.empty()) {
                library_self_test(state.dev.Get(), state.ctx.Get(), offlineTest);
                session_log_self_test();
            }
            swtheme::Preferences themeCheck;
            themeCheck.scale = 1.25;
            swtheme::apply({swtheme::palette(themeCheck, false), themeCheck.compact, themeCheck.scale, 1.5f}, 1.5f);
            auto padding = ImGui::GetStyle().FramePadding;
            swtheme::apply({swtheme::palette(themeCheck, false), themeCheck.compact, themeCheck.scale, 1.5f}, 1.5f);
            if (ImGui::GetStyle().FramePadding.x != padding.x || ImGui::GetStyle().FramePadding.y != padding.y || ImGui::GetStyle().FontScaleDpi != 1.5f || ImGui::GetStyle().FontScaleMain != 1.25f) throw std::runtime_error("Appearance scale accumulated");
            state.appearance.applied.reset();
            for (const auto& t : swtheme::presets) {
                state.appearance.prefs.theme = t.id;
                state.frame(true);
                if (ImGui::GetDrawData()->TotalVtxCount <= 0) throw std::runtime_error("Theme produced no vertices");
            }
            state.appearance.prefs = swtheme::Preferences{};
            state.frame(true);
            state.frame(true);
            if (ImGui::GetDrawData()->TotalVtxCount <= 0) throw std::runtime_error("Hidden GUI produced no vertices");
            ComPtr<ID3D11Texture2D> back, staging;
            require(state.swap->GetBuffer(0, IID_PPV_ARGS(&back)), "Hidden GUI backbuffer");
            D3D11_TEXTURE2D_DESC d{};
            back->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING;
            d.BindFlags = 0;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            d.MiscFlags = 0;
            require(state.dev->CreateTexture2D(&d, nullptr, &staging), "Hidden GUI staging texture");
            state.ctx->OMSetRenderTargets(0, nullptr, nullptr);
            state.ctx->CopyResource(staging.Get(), back.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            require(state.ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Hidden GUI readback");
            const auto* bytes = static_cast<const unsigned char*>(map.pData);
            bool different = false;
            for (UINT y = 0; y < d.Height && !different; ++y)
                for (UINT x = 0; x < d.Width; ++x) {
                    const auto* pixel = bytes + size_t(y) * map.RowPitch + size_t(x) * 4;
                    if (pixel[0] != bytes[0] || pixel[1] != bytes[1] || pixel[2] != bytes[2]) {
                        different = true;
                        break;
                    }
                }
            state.ctx->Unmap(staging.Get(), 0);
            if (!different) throw std::runtime_error("Hidden GUI rendered only clear colour");
            require(state.dev->GetDeviceRemovedReason(), "Hidden GUI device");
            // Exercise the actual editor layout, not just isolated widgets. The fixture never
            // enumerates real displays, starts an engine, requests timing, or saves a profile.
            {
                if (!exportDir.empty()) {
                    std::ofstream seeded(probe, std::ios::binary);
                    seeded << "version=2\nmode='independent'\n[defaults]\nshader=''\nfps=20\nscale=0.5\nhdr=false\npause=true\nrecovery=true\n"
                              "\n[[monitors]]\nname='Dell S3225QC'\ndevice='\\\\?\\DISPLAY#DELD1B9#5&11551abe&0&UID4352#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}'\nfps=20\nhdr=true\n"
                              "\n[[monitors]]\nname='Spectrum One'\ndevice='\\\\?\\DISPLAY#EVE0001#5&11551abe&0&UID4357#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}'\nfps=15\n";
                }
                Editor fixture(hwnd, probe, true, state.dev.Get(), state.ctx.Get(), state.appearance, true);
                state.editor = &fixture;
                if (exportDir.empty()) {
                    auto before = fixture.draft;
                    fixture.draft.defaults.fps = 0;
                    if (!fixture.dirty() || fixture.save() || !fixture.error || !fixture.dirty() || sweditor::snapshot(probe)) throw std::runtime_error("Invalid profile save was not retained");
                    fixture.draft = before;
                    if (fixture.dirty()) throw std::runtime_error("Restored profile remained dirty");
                    fixture.reload();
                    struct SaverProbeCleanup {
                        fs::path path;
                        ~SaverProbeCleanup() {
                            std::error_code ec;
                            fs::remove(path, ec);
                        }
                    } cleanup{fixture.saverPath};
                    if (!fixture.saverLoaded || fixture.saver_dirty() || sweditor::snapshot(fixture.saverPath)) throw std::runtime_error("Opening editor created screensaver settings");
                    fixture.saverDraft.fps = 30;
                    fixture.saverDraft.packedHDR = false;
                    if (!fixture.saver_dirty() || !fixture.any_dirty() || fixture.dirty() || !fixture.save_saver() || fixture.saver_dirty() || sweditor::snapshot(probe)) throw std::runtime_error("Independent screensaver save failed");
                    if (!fixture.reload_saver() || fixture.saverDraft.fps != 30 || fixture.saverDraft.packedHDR) throw std::runtime_error("Screensaver roundtrip failed");
                    swsettings::atomic_save_bytes(fixture.saverPath, "invalid");
                    fixture.saverDraft.fps = 25;
                    if (fixture.save_saver() || !fixture.saver_dirty() || sweditor::snapshot(fixture.saverPath) != std::optional<std::string>{"invalid"}) throw std::runtime_error("Screensaver external edit was overwritten");
                    if (!fixture.reload_saver() || !fixture.saverRepair || fixture.saver_dirty() || !fixture.save_saver() || fixture.saverRepair) throw std::runtime_error("Explicit screensaver recovery failed");
                    // Appearance is not copyable: it holds references into its document.
                    // Save the four fields this block edits and put them back after.
                    const auto priorPrefs = fixture.appearance.prefs;
                    const auto priorSaved = fixture.appearance.saved;
                    const auto priorPath = fixture.appearance.path;
                    const auto priorOriginal = fixture.appearance.original;
                    struct AppearanceRestore {
                        Appearance& target;
                        swtheme::Preferences prefs, saved;
                        fs::path path;
                        std::optional<std::string> original;
                        ~AppearanceRestore() {
                            target.adopt(saved, original);
                            target.prefs = prefs;
                            target.path = path;
                        }
                    } restoreAppearance{fixture.appearance, priorPrefs, priorSaved, priorPath, priorOriginal};
                    fixture.appearance.path = fs::path(probe.wstring() + L".appearance.toml");
                    decltype(cleanup) cleanAppearance{fixture.appearance.path};
                    // Establish a known clean state through the document, which owns
                    // the snapshot and the loaded flag.
                    fixture.appearance.adopt(fixture.appearance.prefs, std::nullopt);
                    fixture.appearance.prefs.compact = !fixture.appearance.saved.compact;
                    if (!fixture.appearance_dirty() || !fixture.any_dirty() || fixture.dirty() || fixture.saver_dirty() || !fixture.save_appearance() || fixture.appearance_dirty() || sweditor::snapshot(probe)) throw std::runtime_error("Independent appearance save failed");
                    const auto savedAppearance = fixture.appearance.saved;
                    fixture.appearance.prefs.scale = savedAppearance.scale == 1.25 ? 1. : 1.25;
                    if (!fixture.revert_appearance() || !swtheme::same(savedAppearance, fixture.appearance.prefs)) throw std::runtime_error("Appearance revert failed");
                    swsettings::atomic_save_bytes(fixture.appearance.path, "external");
                    fixture.appearance.prefs.compact = !savedAppearance.compact;
                    if (fixture.save_appearance() || !fixture.appearance_dirty() || sweditor::snapshot(fixture.appearance.path) != std::optional<std::string>{"external"}) throw std::runtime_error("Appearance external edit was overwritten");
                }
                // Drive the real frame path for Stop. The preview's view is recorded in
                // the draw list and bound by the backend during RenderDrawData, so a
                // release ordered before that binding faults inside the driver. This
                // sequence fails with an access violation rather than an exception, so it
                // is a crash gate rather than an assertion.
                if (exportDir.empty()) {
                    auto source = shader_source::Loaded{shader_source::Kind::Hlsl,
                        "void mainImage(out float4 c,float2 p){c=float4(p.x/320.0,p.y/180.0,0.5,1);}", {}};
                    fixture.preview = std::make_unique<swpreview::Preview>(state.dev.Get(), state.ctx.Get(), source);
                    fixture.preview->tick(Clock::now());
                    fixture.section = 1;
                    for (int i = 0; i < 2; ++i) state.frame(true, true);
                    fixture.release_preview();
                    for (int i = 0; i < 3; ++i) state.frame(true, true);
                    if (fixture.preview) throw std::runtime_error("Preview release was not applied");
                    fixture.section = 0;
                }
                // The window procedure queues state changes only. It must
                // not run a frame or show a save dialog from a nested message.
                const auto frameBefore = ImGui::GetFrameCount();
                const auto savedW = state.resizeW, savedH = state.resizeH;
                SendMessageW(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(640, 500));
                if (state.resizeW != 640 || state.resizeH != 500 || ImGui::GetFrameCount() != frameBefore) throw std::runtime_error("Resize message was not deferred");
                state.resizeW = savedW;
                state.resizeH = savedH;
                SendMessageW(hwnd, WM_CLOSE, 0, 0);
                if (!state.closeRequested || state.close) throw std::runtime_error("Close message was not deferred");
                state.closeRequested = false;
                fixture.displays = {{{0, 0, 3840, 2160}, {0, 0, 3840, 2120}, L"Fixture display", L"\\\\?\\DISPLAY#FixtureA", true}, {{3840, 0, 7680, 2160}, {3840, 0, 7680, 2120}, L"Fixture secondary", L"\\\\?\\DISPLAY#FixtureB", false}};
                fixture.descriptions = {"Fixture display", "Fixture secondary"};
                fixture.hdrStates = {1, 0};
                if (exportDir.empty()) {
                    const auto before = fixture.draft;
                    const auto beforeSaver = fixture.saverDraft;
                    const auto shader = fixture.dir / L"shaders" / L"silk.hlsl";
                    const swlibrary::Entry entry{shader.parent_path(), shader, "Selection fixture", false};
                    fixture.section = 2;
                    const auto initial = fixture.draft.defaults;
                    auto selected = initial;
                    if (!fixture.select_wallpaper(selected, entry) || selected.shader != shader.u8string() || fixture.section != 2 || !swmulti::same(fixture.draft, before) || !swsaver::same(fixture.saverDraft, beforeSaver)) throw std::runtime_error("Local wallpaper selection changed navigation or another profile");
                    selected.parameters = {{"speed", .2f}};
                    const auto sameShader = selected;
                    if (!fixture.select_wallpaper(selected, entry) || !swsettings::same(selected, sameShader)) throw std::runtime_error("Repeated selection lost parameters");
                    fixture.action_if_changed(initial, selected, 1, -1);
                    if (fixture.output_for_display(0) >= 0 || fixture.output_for_display(1) < 0 || !swsaver::same(fixture.saverDraft, beforeSaver)) throw std::runtime_error("Display selection changed another output");
                    const auto assigned = fixture.draft;
                    std::swap(fixture.displays[0], fixture.displays[1]);
                    if (fixture.output_for_display(0) < 0 || fixture.output_for_display(1) >= 0) throw std::runtime_error("Display assignment followed enumeration order");
                    std::swap(fixture.displays[0], fixture.displays[1]);
                    swsettings::Settings saverSelection;
                    fixture.section = static_cast<int>(fixture.displays.size()) + 2;
                    if (!fixture.select_wallpaper(saverSelection, entry, true) || !swmulti::same(fixture.draft, assigned) || !swsaver::same(fixture.saverDraft, beforeSaver)) throw std::runtime_error("Screensaver selection changed another profile");
                    saverSelection.parameters = {{"speed", .2f}};
                    const auto saverSame = saverSelection;
                    if (!fixture.select_wallpaper(saverSelection, entry, true) || !swsettings::same(saverSelection, saverSame)) throw std::runtime_error("Screensaver repeated selection lost parameters");
                    const auto otherShader = fixture.dir / L"shaders" / L"gradient.hlsl";
                    const swlibrary::Entry other{otherShader.parent_path(), otherShader, "Other shader", false};
                    if (!fixture.select_wallpaper(saverSelection, other, true) || !saverSelection.parameters.empty() || saverSelection.shader != otherShader.u8string()) throw std::runtime_error("Changed shader retained old parameters");
                    const swlibrary::Entry missing{shader.parent_path(), shader.parent_path() / L"missing-ui-fixture.hlsl", "Missing", false};
                    const auto unchanged = saverSelection;
                    if (fixture.select_wallpaper(saverSelection, missing, true) || !swsettings::same(saverSelection, unchanged)) throw std::runtime_error("Invalid selection modified settings");
                    fixture.draft = before;
                    fixture.saverDraft = beforeSaver;
                    fixture.section = 0;
                    fixture.error = false;
                    fixture.status = "Profile loaded.";
                }
                fixture.diagnosticPoll = Clock::time_point::max();
                fixture.diagnosticCollect = false;
                fixture.diagnosticText = "Synthetic diagnostics fixture";
                swdiag::Frame f;
                f.pid = 1;
                f.session = 1;
                f.count = 1;
                const char label[] = "Fixture display";
                std::memcpy(f.rows[0].label, label, sizeof label);
                f.rows[0].fps = 20;
                f.rows[0].target = 20;
                f.rows[0].gpuMean = .024;
                f.rows[0].gpuMax = .03;
                f.rows[0].gpuSamples = 10;
                f.rows[0].intervalMean = 50;
                f.rows[0].intervalMax = 51;
                f.rows[0].intervalSamples = 10;
                f.rows[0].state = swdiag::State::Rendering;
                f.tick = fixture.tick_now();
                if (!fixture.diagnosticHistory.ingest(f)) throw std::runtime_error("Layout fixture invalid");
                const int fixturePages = static_cast<int>(fixture.build_pages().size());
                for (int page = 0; page < fixturePages; ++page) {
                    fixture.section = page;
                    for (int i = 0; i < 3; ++i) state.frame(true, true);
                    if (ImGui::GetDrawData()->TotalVtxCount <= 0 || fixture.lastTab != page) throw std::runtime_error("Editor layout did not render requested page");
                }
                if (!exportDir.empty()) {
                    swlibrary::fs::create_directories(exportDir);
                    // Pin the render epoch so the exported charts are reproducible. The
                    // diagnostics panel and the seeded history both read it.
                    fixture.pinnedTick = 1'000'000;
                    state.appearance.prefs.scale = std::clamp<double>(exportScale, .85, 1.5);
                    state.appearance.applied.reset();
                    fixture.displays = monitors();
                    fixture.descriptions.clear();
                    for (const auto& m : fixture.displays) {
                        auto n = fixture.edid_monitor_name(m.name);
                        fixture.descriptions.push_back(n.empty() ? utf8(m.name) : n);
                    }
                    fixture.library = swlibrary::scan(exportDir / L"library-fixture");
                    fixture.libraryLoaded = true;
                    if (!fixture.library.empty()) fixture.libraryBrowseFolder = fixture.library.front().folder;
                    fixture.diagnosticHistory.clear();
                    // A fixed epoch makes the exported chart reproducible; the samples are
                    // synthesised, so nothing else depends on the real clock here.
                    const uint64_t nowTick = fixture.tick_now();
                    const uint64_t start = nowTick - 119000;
                    for (int s = 0; s < 120; ++s) {
                        swdiag::Frame h;
                        h.pid = 1;
                        h.session = 1;
                        h.count = 1;
                        h.tick = start + uint64_t(s) * 1000u;
                        const char hn[] = "Dell S3225QC";
                        std::memcpy(h.rows[0].label, hn, sizeof hn);
                        const bool suspended = (s >= 54 && s < 69);
                        h.rows[0].fps = suspended ? 0.f : 19.6f + 0.4f * ((s % 7) / 6.f);
                        h.rows[0].target = 20;
                        h.rows[0].gpuMean = suspended ? -1.0 : 0.021f + 0.004f * ((s % 5) / 4.f);
                        h.rows[0].gpuMax = suspended ? -1.0 : 0.03f;
                        h.rows[0].gpuSamples = suspended ? 0u : 10u;
                        h.rows[0].intervalMean = suspended ? -1.0 : 50.5f + 0.6f * ((s % 3) / 2.f);
                        h.rows[0].intervalMax = suspended ? -1.0 : 52.f;
                        h.rows[0].intervalSamples = suspended ? 0u : 10u;
                        h.rows[0].configured = 20;
                        h.rows[0].state = suspended ? swdiag::State::GlobalPause : swdiag::State::Rendering;
                        if (!fixture.diagnosticHistory.ingest(h)) throw std::runtime_error("Export history fixture invalid");
                    }
                    std::vector<int> exportPages;
                    for (int i = 0; i < static_cast<int>(fixture.build_pages().size()); ++i)
                        if (fixture.page_id(i) != "appearance") exportPages.push_back(i); // the appearance preview is not a published page
                    for (int page : tallExport&& fixture.displays.size() ? std::vector<int>{1} : exportPages) {
                        fixture.section = page;
                        for (int i = 0; i < 3; ++i) state.frame(true, true);
                        ComPtr<ID3D11Texture2D> shot;
                        require(state.swap->GetBuffer(0, IID_PPV_ARGS(&shot)), "Export backbuffer");
                        D3D11_TEXTURE2D_DESC sd{};
                        shot->GetDesc(&sd);
                        sd.Usage = D3D11_USAGE_STAGING;
                        sd.BindFlags = 0;
                        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                        sd.MiscFlags = 0;
                        ComPtr<ID3D11Texture2D> stage;
                        require(state.dev->CreateTexture2D(&sd, nullptr, &stage), "Export staging");
                        state.ctx->OMSetRenderTargets(0, nullptr, nullptr);
                        state.ctx->CopyResource(stage.Get(), shot.Get());
                        D3D11_MAPPED_SUBRESOURCE map{};
                        require(state.ctx->Map(stage.Get(), 0, D3D11_MAP_READ, 0, &map), "Export map");
                        // Names follow the page id, so reordering the list cannot silently
                        // write a display screenshot over a named page.
                        const int display = fixture.display_for_page(page, static_cast<int>(fixture.displays.size()));
                        const std::string name = display >= 0 ? "page-display-" + std::to_string(display + 1) + ".png"
                            : page == 0                       ? (tallExport ? "page-general-tall.png" : "page-general.png")
                                                              : "page-" + fixture.page_id(page) + ".png";
                        write_png(exportDir / name, sd.Width, sd.Height, static_cast<const unsigned char*>(map.pData), map.RowPitch);
                        state.ctx->Unmap(stage.Get(), 0);
                    }
                }
                state.editor = nullptr;
            }
        } else {
            Editor model(hwnd, config, custom, state.dev.Get(), state.ctx.Get(), state.appearance);
            if (openSaver) model.section = model.page_index("screensaver");
            model.seedLibrary = true;
            try {
                state.appearance.setup(hwnd, config, custom);
            } catch (const std::exception& e) {
                swscope::Notices::Guard scope(model.notices, swscope::Scope::Appearance);
                model.status = std::string("Appearance preferences ignored: ") + e.what();
                model.error = true;
            }
            state.editor = &model;
            ShowWindow(hwnd, SW_SHOWNORMAL);
            UpdateWindow(hwnd);
            while (!state.close) {
                MSG msg;
                bool activity = false;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) {
                        state.close = true;
                        break;
                    }
                    activity = true;
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (!state.close) state.process_close();
                if (state.close) break;
                if (!IsIconic(hwnd))
                    state.frame(false);
                else {
                    model.preview.reset();
                    model.galleryCache.clear();
                }
                DWORD delay = IsIconic(hwnd) ? 500 : (activity ? 16 : 100);
                if (MsgWaitForMultipleObjectsEx(0, nullptr, delay, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) throw std::runtime_error("Settings message wait failed");
            }
            state.editor = nullptr;
        }
        gui = nullptr;
        DestroyWindow(hwnd);
        hwnd = nullptr;
    } catch (const std::exception& e) {
        gui = nullptr;
        if (hwnd) DestroyWindow(hwnd);
        if (!test)
            MessageBoxW(nullptr, wide(e.what()).c_str(), L"ShaderWall Settings", MB_OK | MB_ICONERROR);
        else {
            OutputDebugStringA(e.what());
            std::fprintf(stderr, "SELFTEST: %s\n", e.what());
            std::fflush(stderr);
        }
        code = 1;
    }
    CoUninitialize();
    return code;
}
