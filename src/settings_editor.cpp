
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
#include "utf8_path.h"
#include <string>
#include <vector>
#include "version.h"
#include <memory>
#include <exception>
#include <cstdio>
#include <chrono>
#include <cstdint>
#include <deque>
#include <format>
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"
#include "misc/cpp/imgui_stdlib.h"
#include "settings_win.h"
#include "language_model.h"
#include "cli.h"
#include "editor_win.h"
#include "monitor_win.h"
#include "display_name_win.h"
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
#include "refresh_policy.h"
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
#include "preview_hover.h"
#include "cursor_policy.h"
#include "library_win.h"
#include "theme_model.h"
#include "ui/theme_imgui.h"
#include "ui/ui_icons.h"
#include "ui/ui_document.h"
#include "ui/ui_typography.h"
#include "ui/ui_workspace.h"
#include "diagnostic_imgui.h"
#include "session_log_win.h"
#include "gallery_imgui.h"
#include "editor_layout.h"
#include "authored_color.h"
#include "display_controls.h"
#include "parameter_controls.h"
#include "parameter_migration.h"
#include "saver_policy.h"
#include "saver_preview_win.h"
#include "saver_registration_win.h"
#include "defaults_config.h"
#include "payload_history.h"
#include "library_model.h"
#include "playlist_asset.h"
#include "playlist_resolution.h"
#include "personalization_win.h"
#include "personalization_edit.h"
#include "editor_scope.h"
#include "thumbnail_stamp.h"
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
std::string utf8(const std::wstring& s) { return swutf8::path(fs::path(s)); }

fs::path app_dir() { return shader_source::executable_dir(); }
// Bounded diagnostic list for messages about repaired settings.
std::string join_names(const std::vector<std::string>& names) {
    std::string out;
    for (size_t i = 0; i < names.size() && i < 6; ++i) {
        if (!out.empty()) out += ", ";
        out += names[i];
    }
    if (names.size() > 6) out += ", …";
    return out;
}
// Describes what reconciliation changed, or returns empty when nothing did.
std::string repaired_parameters(const swparam::Reconciliation& r) {
    std::string out;
    if (!r.dropped.empty()) out = "Unavailable parameters were cleared: " + join_names(r.dropped) + ".";
    if (!r.clamped.empty()) out += (out.empty() ? "" : " ") + std::string("Values adjusted to the new range: ") + join_names(r.clamped) + ".";
    if (out.empty() && !r.retyped.empty()) out = "Updated parameters were converted: " + join_names(r.retyped) + ".";
    return out;
}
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
#ifdef SW_DEVELOPER_UI
inline constexpr bool developerUI = true;
#else
inline constexpr bool developerUI = false;
#endif

struct Appearance {
    // The portable document owns base, draft, the on-disk snapshot and the loaded
    // flag. prefs and saved are references onto it, so every call site keeps its
    // name; the type is therefore not copyable, and the self-test restores only
    // the fields it edits.
    swui::Document<swtheme::Preferences> document;
    swtheme::Preferences& prefs = document.draft;
    swtheme::Preferences& saved = document.base;
    std::optional<std::string>& original = document.original;
    bool& repair = document.repair;
    std::string& warning = document.warning;
    // The reference members alias this object's own document, so a copy would
    // alias the source's document instead of copying its state. Nothing needs
    // to copy an Appearance, and the compiler would otherwise allow it.
    Appearance() = default;
    Appearance(const Appearance&) = delete;
    Appearance& operator=(const Appearance&) = delete;
    Appearance(Appearance&&) = delete;
    Appearance& operator=(Appearance&&) = delete;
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
        if (!developerUI) {
            // The Appearance page is unavailable outside developer builds, so the
            // file is never read and the theme stays at its defaults.
            document.load_value(std::nullopt, swtheme::Preferences{});
            update(hwnd);
            return;
        }
        path = custom ? fs::path(config.wstring() + L".appearance.toml") : swsettings::default_path().parent_path() / L"appearance.toml";
        // Load through the document so it owns the snapshot and the loaded flag.
        // A rejected file keeps the defaults and flags repair; the footer names
        // the file and offering Apply is what replaces it.
        document.load(sweditor::snapshot(path), [](const std::string& bytes, swtheme::Preferences& out) { out = swtheme::parse(bytes); });
        if (document.repair) document.warning = "Invalid appearance settings: " + document.warning + ". Defaults shown; Apply replaces the file.";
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
    // Windows face discovery. The requested roles and their fallback order are
    // policy and live in swui; this supplies the paths for this platform only.
    static std::vector<swui::FaceRequest> windows_faces() {
        wchar_t win[MAX_PATH]{};
        const UINT n = GetWindowsDirectoryW(win, MAX_PATH);
        if (!n || n >= MAX_PATH) return {};
        const auto dir = fs::path(win) / L"Fonts";
        return {swui::request("body", {swutf8::path(dir / L"segoeui.ttf")}),
            swui::request("semibold", {swutf8::path(dir / L"seguisb.ttf")}),
            swui::request("mono", {swutf8::path(dir / L"consola.ttf")})};
    }
    // Loads the first available candidate for each role. A role with no usable
    // face leaves its handle null and the caller falls back.
    void fonts(const std::vector<swui::FaceRequest>& faces = windows_faces()) {
        auto& io = ImGui::GetIO();
        // The atlas is dynamic (RendererHasTextures), so glyphs bake at the size
        // actually drawn and the size argument is not a bake size. It only seeds
        // LegacySize for the one-argument PushFont, which this editor never uses.
        for (const auto& face : faces) {
            ImFont* loaded = nullptr;
            for (const auto& candidate : face.candidates) {
                if (candidate.empty()) continue;
                std::error_code ec;
                if (!fs::is_regular_file(fs::path(swutf8::widen(candidate)), ec)) continue;
                loaded = io.Fonts->AddFontFromFileTTF(candidate.c_str());
                if (loaded) break;
            }
            if (loaded && face.role == "body") io.FontDefault = loaded;
            if (loaded && face.role == "semibold") semibold = loaded;
            if (loaded && face.role == "mono") mono = loaded;
        }
        swui::semibold_handle() = swui::choose(semibold, swui::semibold_handle());
        swtheme::semiboldFont = static_cast<ImFont*>(swui::semibold_handle());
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
        if (!fs::is_regular_file(exe)) throw std::runtime_error("Executable not found: " + swutf8::path(exe));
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
    // Language is application-wide, so it owns a separate document and is never
    // part of the desktop, screensaver or appearance drafts. Switching it cannot
    // discard an unsaved draft because it never touches one.
    swlang::Localisation loc;
    fs::path languagePath;
    std::string languagePref = swlang::system_tag, languageHandled = swlang::system_tag, languageWarning;
    std::vector<std::string> languages{swlang::source_tag};
    bool custom = false;
    // Each persisted settings file is a document. The reference members keep the
    // existing field names working; the state itself lives in the document.
    swui::Document<swmulti::Config> desktop;
    swmulti::Config& base = desktop.base;
    swmulti::Config& draft = desktop.draft;
    bool& loaded = desktop.loaded;
    std::optional<std::string>& original = desktop.original;
    fs::path saverPath;
    fs::path presetPath;
    swpersonal::Store presetStore;
    std::optional<std::string> presetOriginal;
    bool presetStoreKnown = false;
    std::string presetStoreError;
    std::map<ImGuiID, std::string> playlistFocus;
    std::string presetName;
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
    // Frame-owned display text. std::deque never invalidates earlier entries, so a
    // pointer stays valid for the whole frame, which is what a swui slot callback
    // needs because it runs after the call that created it. Cleared once per frame.
    mutable std::deque<std::string> frameText;
    void begin_frame_text() { frameText.clear(); }
    const char* tr(const char* english) const {
        frameText.push_back(loc.tr(english));
        return frameText.back().c_str();
    }
    const char* trc(const char* context, const char* english) const {
        frameText.push_back(loc.trc(context, english));
        return frameText.back().c_str();
    }
    // Dynamic messages are formatted with std::format, and the format string is the
    // translated one. swlang::format_or keeps a broken translation from killing a
    // frame by formatting the source string instead.
    template <class... A>
    const char* format(const char* english, const A&... args) const {
        frameText.push_back(swlang::format_or(loc.tr(english), english, args...));
        return frameText.back().c_str();
    }
    // Plural selection belongs to the catalogue, not to the caller.
    template <class... A>
    const char* nformat(std::uint64_t count, const char* one, const char* many, const A&... args) const {
        frameText.push_back(swlang::format_or(loc.catalog.trn(count, one, many), count == 1 ? one : many, args...));
        return frameText.back().c_str();
    }
    // Inspector headings the application defines. Anything else the library
    // reports is data and passes through untranslated, and values never do.
    std::string inspector_heading(const std::string& key) const {
        if (key == "Output" || key == "Format" || key == "Encoding" || key == "Colour gamut" || key == "Passes" || key == "Assets")
            return loc.tr(key);
        return key;
    }
    // The shared display controls take their wording from the host, so the editor
    // hands them translated labels while the portable harness keeps the defaults.
    // The returned labels point into the frame store, so a caller must keep the
    // value alive for the draw that uses it: a named local for the fields whose
    // callbacks capture it, a temporary only where the label is copied.
    swui::ControlText display_text() const {
        swui::ControlText text;
        text.frameRate = fl("Frame rate (FPS)", "display.frame-rate");
        text.renderScale = fl("Render scale (%)", "display.render-scale");
        text.brightness = fl("Wallpaper brightness (EV)", "display.brightness");
        text.allowHdr = fl("Allow HDR", "display.allow-hdr");
        text.hdrFormat = fl("HDR output format", "display.hdr-format");
        text.cursor = fl("Cursor interaction", "display.cursor");
        text.highPrecision = fl("High-precision SDR", "display.high-precision");
        text.pauseCovered = fl("Pause when covered", "display.pause-covered");
        text.limitGpu = fl("Limit wallpaper GPU time", "display.limit-gpu");
        text.gpuBudget = fl("GPU time (ms/s)", "display.gpu-budget");
        text.adaptive = fl("Adaptive resolution", "display.adaptive");
        text.restoreDefault = fl("Restore default", "display.restore-default");
        text.performance = tr("Performance");
        text.packedPq = tr("Packed PQ (10-bit)");
        text.fp16Scrgb = tr("FP16 scRGB");
        return text;
    }
    // A form field's display text and its semantic identity. The identity is the
    // host's name for the control, so it survives rewording and translation.
    swui::Label fl(const char* english, const char* id) const {
        frameText.push_back(loc.tr(english));
        return {frameText.back().c_str(), id};
    }
    // A label whose identity is explicit. Three hashes reset ImGui's hash to the id
    // alone, so the visible half can be translated freely. Two hashes would keep the
    // text inside the hash and put the widget back at the mercy of the language.
    const char* tl_id(const char* english, const char* id) const {
        frameText.push_back(loc.tr(english) + "###" + id);
        return frameText.back().c_str();
    }
    // A command label. ImGui shows the text before ### and hashes the rest, so the
    // semantic id travels with the label without changing what is drawn.
    const char* tl(const char* english, const char* id) const {
        frameText.push_back(loc.tr(english) + "###" + id);
        return frameText.back().c_str();
    }
    std::string& status = notices.active.text;
    bool& error = notices.active.error;
    Process start;
    std::unique_ptr<swpreview::Preview> preview;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    fs::path previewPath, libraryBrowseFolder;
    swpreview::HoverDelay hover;
    ImGuiID failedHover = 0;
    swwin::Handle hoverCancel{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::future<shader_source::Loaded> hoverJob;
    fs::path hoverJobPath;
    std::optional<shader_source::Loaded> hoverPrepared;
    swwin::Handle saverPreviewProcess;
    // The hover preview follows the configured per-display exposure, so a value
    // change while hovering re-arms without reloading the shader.
    double previewExposure = 0;
    fs::path parameterPath;
    std::optional<fs::file_time_type> parameterStamp;
    Clock::time_point parameterPoll{};
    swparam::Schema parameterSchema;
    // False while the shader is unresolved or its schema could not be read, so a
    // parsed-and-empty schema is distinguishable from "we know nothing".
    bool parameterSchemaKnown = false;
    std::string parameterError;
    std::string parameterNote;
    // Set when saved overrides had to be repaired for the current schema; the
    // caller turns this into a normal unsaved change.
    bool parameterRecovery = false;
    bool parameterExposure = false;
    std::optional<std::string> diagnosticText;
    Clock::time_point diagnosticPoll{};
    swdiag::History diagnosticHistory;
    unsigned diagnosticSlot = 0;
    bool diagnosticCollect = true, diagnosticLeaseActive = false;
    std::string thumbnailPolicyCache;
    std::vector<swlibrary::Adoption> adoptionCache;
    // The shipped catalogue, loaded once when the window opens. It decides the
    // built-in default, the bundled library entries and bundled: references.
    swpayload::History payloadHistory;
    swdefaults::Config shaderCatalog = swdefaults::legacy();
    // Fingerprints of payloads shipped in earlier releases, so adoption still
    // recognises an untouched copy after a bundled shader has been updated.
    std::string shaderCatalogWarning;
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
        clear_preview();
    }
    void clear_preview() {
        hover.clear();
        failedHover = 0;
        if (hoverCancel.valid()) SetEvent(hoverCancel.h);
        hoverJobPath.clear();
        hoverPrepared.reset();
        previewPath.clear();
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
        // A missing or rejected catalogue must not block the editor; the
        // fallback is the historical built-in default and no bundled entries.
        {
            auto loaded = swdefaults::load_optional(dir / L"defaults.toml");
            shaderCatalog = std::move(loaded.config);
            shaderCatalogWarning = std::move(loaded.warning);
            payloadHistory = swpayload::load_optional(dir / L"payload-history.toml");
        }
        if (!fixture)
            refresh();
        else
            libraryLoaded = true;
        saverPath = fixture ? fs::path(config.wstring() + L".screensaver.toml") : swsettings::default_path().parent_path() / L"screensaver.toml";
        presetPath = swpersonal::profile_store(config, custom || fixture);
        read_user_presets();
        languagePath = fixture ? fs::path(config.wstring() + L".language.toml") : swlang::default_path(swsettings::default_path().parent_path());
        reload_saver();
        load_language();
        reload();
    }
    ~Editor() {
        if (hoverCancel.valid()) SetEvent(hoverCancel.h);
        if (hoverJob.valid()) hoverJob.wait();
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
    bool appearance_enabled() const { return developerUI || fixtureMode; }

    bool appearance_dirty() const { return appearance_enabled() && !swtheme::same(appearance.saved, appearance.prefs); }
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
            status = tr("Appearance saved");
        },
            tr("Could not save appearance settings."));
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
            tr("Could not load screensaver settings."));
        if (!ok) saver.warning = status;
        return ok;
    }

    bool save_saver() {
        swscope::Notices::Guard scope(notices, swscope::Scope::Screensaver);
        return action([&] {
            saver.save(
                [&](swsaver::Config& c) {
                    swsaver::validate(c);
                    // A bundled id is checked against the install catalogue; a path must
                    // exist. Parameters only apply to a concrete file.
                    if (swsettings::is_bundled(c.shader)) {
                        const auto payload = swdefaults::find(shaderCatalog, swsettings::bundled_id(c.shader), dir);
                        if (payload.empty()) throw std::runtime_error("Unknown bundled shader id: " + std::string(swsettings::bundled_id(c.shader)));
                        swparam::validate_file_overrides(payload, c.parameters);
                    } else if (!c.shader.empty()) {
                        if (!fs::is_regular_file(fs::path(swutf8::widen(c.shader)))) throw std::runtime_error("Selected screensaver shader does not exist");
                        swparam::validate_file_overrides(fs::path(swutf8::widen(c.shader)), c.parameters);
                    }
                },
                [&](const std::optional<std::string>& snapshot) { sweditor::assert_unchanged(saverPath, snapshot); },
                [](const swsaver::Config& c) { return swsaver::serialize(c); },
                [](const swsaver::Config&, const swsaver::Config&) {},
                [&](const std::string& bytes) { swsettings::atomic_save_bytes(saverPath, bytes); },
                [](const std::string&) {});
            status = tr("Screensaver settings saved");
        },
            tr("Could not save screensaver settings."));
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
        const bool ok = action([&] {
            auto bytes = sweditor::snapshot(config, swmulti::maxDesktopProfileBytes);
            if (!bytes && !custom && fs::exists(swsettings::default_path()))
                desktop.load_value(bytes, swmulti::migrate(swsettings::load(swsettings::default_path()), swsettings::default_path()));
            else
                desktop.load(bytes, [&](const std::string& text, swmulti::Config& out) { out = swmulti::parse(text, config); });
            if (desktop.repair) {
                // The document kept a usable default draft. Say so, and let Apply
                // replace the file, rather than presenting the defaults as the
                // state that was saved.
                desktop.warning = "Invalid wallpaper settings: " + desktop.warning + ". Defaults shown; Apply replaces the file.";
            }
            status.clear();
        },
            tr("Could not load wallpaper settings."));
        // action() clears the detail of a successful call, so the repair reason has
        // to be published after it returns.
        if (ok && desktop.repair) notices.active.detail = desktop.warning;
        return ok;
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
                std::string label = utf8(swdisplay::name(m.name));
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
            tr("Could not refresh displays."));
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
                [&](swmulti::Config& c) { sweditor::validate_paths(c, config, dir, shaderCatalog, &base, library_root()); },
                [&](const std::optional<std::string>& snapshot) { sweditor::assert_unchanged(config, snapshot, swmulti::maxDesktopProfileBytes); },
                [](const swmulti::Config& c) { return swmulti::serialize(c); },
                [&](const swmulti::Config& committed, const swmulti::Config& next) { live = sweditor::live_compatible(committed, next); },
                [&](const std::string& bytes) { swsettings::atomic_save_bytes(config, bytes); },
                [](const std::string&) {});
            const bool signaled = live.value_or(false) && sweditor::notify(config);
            swwin::Handle owner(OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\ShaderWall.DesktopOwner"));
            const bool absent = !owner.valid() && GetLastError() == ERROR_FILE_NOT_FOUND;
            status = signaled ? swutf8::bytes(u8"Saved · Update requested") : absent ? swutf8::bytes(u8"Saved · ShaderWall is not running")
                                                                                     : swutf8::bytes(u8"Saved · Restart required");
        },
            tr("Could not save wallpaper settings."));
    }

    void browse(swsettings::Settings& s, bool saverOnly = false) {
        action([&] {ComPtr<IFileOpenDialog> dlg;require(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)),"Open shader dialog");std::wstring shaderFilter=swformat::filter(saverOnly?swformat::ScreenSaver:swformat::Import);COMDLG_FILTERSPEC filter[]={{L"ShaderWall shaders",shaderFilter.c_str()},{L"All files",L"*.*"}};require(dlg->SetFileTypes(2,filter),"Shader filter");require(dlg->SetOptions(FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM),"Shader dialog options");HRESULT hr=dlg->Show(hwnd);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return;require(hr,"Open shader");auto p=dialog_path(dlg.Get());if(!sweditor::supported(p))throw std::runtime_error("Unsupported shader extension");if(saverOnly)swsaver::validate(swsaver::Config{swutf8::path(p)});if(s.shader!=swutf8::path(p))s.parameters.clear();s.shader=swutf8::path(p);status = tr("Shader selected. Preview before saving if desired."); });
    }
    // Only source IO/compilation runs on the worker. D3D11 resource creation and
    // immediate-context work stay on the UI thread. At most one job is in flight.
    bool prepare_hover(const fs::path& path) {
        if (hoverJob.valid()) {
            if (hoverJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
            const bool wanted = hoverJobPath == path;
            try {
                auto result = hoverJob.get();
                if (wanted) hoverPrepared = std::move(result);
            } catch (...) {
                if (wanted) throw;
            }
        }
        if (hoverJobPath != path) hoverPrepared.reset();
        if (hoverPrepared) return true;
        if (!hoverCancel.valid() || !ResetEvent(hoverCancel.h)) throw std::runtime_error("Cannot initialise preview cancellation");
        hoverJobPath = path;
        hoverJob = std::async(std::launch::async, [path, cancel = hoverCancel.h] {
            auto result = shader_source::prepare(path, cancel, true);
            if (result.type == shader_source::Kind::Hlsl) {
                const auto metadata = swcolor::authored_metadata(result.source);
                const auto code = compile(swnative::wrap(result.source, metadata), "ps_5_0");
                result.bytecode.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
            }
            return result;
        });
        return false;
    }
    swgallery::Image hover_image(const fs::path& path, const swparam::Overrides& values, bool allowCursor, ImVec2 lo, ImVec2 hi, swgallery::Image thumbnail, double exposureEV = 0) {
        if (path.empty() || fixtureMode || stopPreview || GetForegroundWindow() != hwnd || !ImGui::IsItemHovered()) return thumbnail;
        const auto idText = swutf8::path(path);
        const auto id = ImGui::GetID(idText.c_str());
        const auto now = Clock::now();
        const auto old = hover.target();
        const bool ready = hover.offer(id, now);
        if (old != hover.target()) failedHover = 0;
        if (!ready || failedHover == id) return thumbnail;
        try {
            if (!preview || previewPath != path) {
                if (!prepare_hover(path)) return thumbnail;
                if (!preview) preview = std::make_unique<swpreview::Preview>(device, context);
                // A reused surface keeps the exposure it already holds, so loading
                // alone is not enough; a fresh one starts at 0 EV. Apply first and
                // only then publish the value the next frame compares against.
                preview->update_exposure(exposureEV);
                if (!preview->load(*hoverPrepared, values)) return thumbnail;
                previewPath = path;
                previewExposure = exposureEV;
                hoverPrepared.reset();
            } else {
                preview->update_parameters(values);
                if (previewExposure != exposureEV) {
                    preview->update_exposure(exposureEV);
                    previewExposure = exposureEV;
                }
            }
            swparam::Cursor cursor{};
            if (allowCursor && preview->renderer->uses_cursor()) {
                const auto mouse = ImGui::GetIO().MousePos;
                const uint32_t buttons = (ImGui::IsMouseDown(ImGuiMouseButton_Left) ? 1u : 0u) | (ImGui::IsMouseDown(ImGuiMouseButton_Right) ? 2u : 0u) | (ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? 4u : 0u);
                cursor = swparam::preview_cursor_at(mouse.x, mouse.y, lo.x, lo.y, hi.x - lo.x, hi.y - lo.y, swpreview::Preview::width, swpreview::Preview::height, buttons, ImGui::IsMouseHoveringRect(lo, hi));
            }
            preview->tick(now, cursor, true);
            if (preview->frame) return {static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(preview->image.Get())), true};
        } catch (const std::exception& e) {
            status = tr("Could not preview wallpaper.");
            notices.active.detail = e.what();
            error = true;
            failedHover = id;
            hoverPrepared.reset();
            // Preserve the surface until RenderDrawData. A failed transactional
            // load does not display the previous shader under a different card.
            previewPath.clear();
        }
        return thumbnail;
    }
    void retire_hover_job() {
        if (hover.target()) return;
        hoverPrepared.reset();
        hoverJobPath.clear();
        if (!hoverJob.valid()) return;
        if (hoverCancel.valid()) SetEvent(hoverCancel.h);
        if (hoverJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                (void)hoverJob.get();
            } catch (...) {
            }
        }
    }
    bool saver_preview_running() const { return saverPreviewProcess.valid() && WaitForSingleObject(saverPreviewProcess.h, 0) == WAIT_TIMEOUT; }
    void poll_saver_preview() {
        if (!saverPreviewProcess.valid() || saver_preview_running()) return;
        DWORD result = 1;
        (void)GetExitCodeProcess(saverPreviewProcess.h, &result);
        saverPreviewProcess.reset();
        if (result) {
            swscope::Notices::Guard scope(notices, swscope::Scope::Screensaver);
            status = tr("Could not preview wallpaper.");
            notices.active.detail = "Screensaver exited with code " + std::to_string(result);
            error = true;
        }
    }

    fs::path library_root() const { return swsettings::default_path().parent_path() / L"library"; }
    // Keep existing copies intact: saved profiles may name their payload paths.

    void seed_library(const std::vector<swlibrary::Entry>& existing) {
        const fs::path root = library_root();
        const fs::path marker = root / L"seeded.txt";
        std::vector<std::string> offered;
        {
            std::ifstream in(marker, std::ios::binary);
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty()) offered.push_back(line);
            }
        }
        int added = 0, failed = 0;
        std::string firstError;
        for (const auto& s : shaderCatalog.entries) {
            const std::string record = std::string(swsettings::bundled_prefix) + s.id;
            if (swlibrary::already_offered(s, existing, offered)) continue;
            const fs::path source = shaderCatalog.payload(s, app_dir());
            std::error_code ec;
            if (!fs::is_regular_file(source, ec)) continue;
            try {
                // Dispatch on the payload format: a graph declares its metadata
                // above its passes and its pass bodies are HLSL, so the single-pass
                // reader rejects it.
                const auto ext = swlibrary::extension(source);
                const auto color = swlibrary::authored_color_of(swlibrary::read(source, swlibrary::maxSource), ext);
                const bool hdr = color == swcolor::AuthoredColor::HDR_linear;
                swlibrary::Stage stage(root, swlibrary::new_id());
                (void)stage.commit_linked(s.title, hdr, s.id, swlibrary::Entry{stage.final, source, s.title, hdr, s.id});
                ++added;
                offered.push_back(record);
            } catch (const std::exception& e) {
                ++failed;
                if (firstError.empty()) firstError = s.title + ": " + e.what();
            }
        }
        if (added) {
            std::string markerText;
            for (const auto& key : offered) markerText += key + '\n';
            swsettings::atomic_save_bytes(marker, markerText);
        }
        if (added || failed) {
            status = tr("Added ") + std::to_string(added) + " bundled wallpapers to the library.";
            if (failed) status += " Failed: " + std::to_string(failed) + ". " + firstError;
        }
    }
    // An older install copied bundled wallpapers into the library instead of
    // linking them, so a bundled update leaves that copy behind. Adoption is
    // explicit and reversible: the folder starts naming the catalogue id, and
    // the old payload is renamed aside rather than deleted, because a saved
    // profile may still name its path. No profile is rewritten here.
    // Computed once per library refresh. The check reads and fingerprints every
    // candidate payload, so running it per frame would read the whole library
    // repeatedly on the UI thread.
    const std::vector<swlibrary::Adoption>& adoption_candidates() const { return adoptionCache; }
    void refresh_adoption_candidates() {
        adoptionCache = swlibrary::adoption_candidates(library, shaderCatalog, app_dir(), payloadHistory);
    }
    void adopt_bundled_updates() {
        const auto candidates = adoption_candidates();
        if (candidates.empty()) return;
        action(
            [&] {
                size_t adopted = 0, historical = 0;
                std::string firstError;
                for (const auto& candidate : candidates) {
                    try {
                        swlibrary::adopt(candidate);
                        ++adopted;
                        if (candidate.historical) ++historical;
                    } catch (const std::exception& e) {
                        if (firstError.empty()) firstError = e.what();
                    }
                }
                if (adopted) {
                    library = swlibrary::scan(library_root(), shaderCatalog, app_dir());
                    queue_thumbnails();
                    galleryCache.clear();
                    release_preview();
                }
                status = tr("Adopted ") + std::to_string(adopted) + " bundled wallpaper" + (adopted == 1 ? "" : "s") + " from the installed version.";
                // Say when a copy matched an earlier release rather than the
                // installed one, because that is the case a user cannot verify.
                if (historical) status += " " + std::to_string(historical) + (historical == 1 ? " matched a previous release." : " matched previous releases.");
                if (!firstError.empty()) status += " " + firstError;
            },
            tr("Could not adopt bundled wallpapers."));
    }
    // A cached picture is valid only for the bytes that produced it, so a
    // bundled update retires the thumbnails whose shader changed and leaves the
    // rest untouched. The whole library is never regenerated on an update.
    // Recomputed once per pass: it is a hash of the shared wrapper and preview
    // surface, so editing either retires the affected thumbnails.
    std::string thumbnail_policy() const { return swnative::thumbnail_policy(); }
    // Cached because it is hashed per queued entry; refreshed whenever the queue
    // is rebuilt, which is the only time staleness is decided.
    bool thumbnail_stale(const swlibrary::Entry& e) const {
        if (!swlibrary::has_thumbnail(e.folder)) return true;
        const auto expected = swlibrary::current_stamp(e.payload, thumbnailPolicyCache);
        if (expected.empty()) return true;
        try {
            return swlibrary::read(e.folder / swlibrary::thumbnailStampName, 32) != expected;
        } catch (const std::exception&) {
            return true;
        }
    }

    void queue_thumbnails() {
        thumbnailQueue.clear();
        thumbnailPolicyCache = thumbnail_policy();
        refresh_adoption_candidates();
        for (const auto& e : library) {
            if (!thumbnail_stale(e)) continue;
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
            const auto item = swlibrary::entry(folder, shaderCatalog, app_dir());
            auto loaded = shader_source::prepare(item.payload, stopEvent, true);
            swpreview::Preview shot(device, context, loaded);
            shot.tick(Clock::now());
            const auto pixels = swlibrary::capture(device, context, shot.image.Get());
            if (pixels.size() != swlibrary::thumbBytes) throw std::runtime_error("Invalid thumbnail readback");
            swsettings::atomic_save_bytes(folder / L"thumbnail.rgba", pixels);
            // Stamp after the pixels: a crash between the two leaves the old
            // stamp, so the entry is simply regenerated rather than trusted.
            {
                const auto stamp = swlibrary::stamp_for(item.payload, thumbnailPolicyCache);
                if (!stamp.empty()) swsettings::atomic_save_bytes(folder / swlibrary::thumbnailStampName, stamp);
            }
            galleryCache.invalidate(folder);
        } catch (const std::exception&) {
            ++thumbnailFailed;
        }
        ++thumbnailDone;
    }

    void refresh_library() {
        // Finish or undo any adoption a crash interrupted, so the grid never shows
        // a folder that claims a catalogue id while holding a duplicate payload.
        swlibrary::repair_adoptions(library_root());
        auto next = swlibrary::scan(library_root(), shaderCatalog, app_dir());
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
                status = tr("Wallpaper imported");
                notices.active.detail.clear();
                error = false;
                action([&] { refresh_library(); }, tr("Could not refresh the Library."));
            }
        } catch (const std::exception& e) {
            const std::string detail = e.what();
            const bool cancelled = detail == "Import cancelled" || detail == "Shader compilation cancelled";
            importCancelling = false;
            status = cancelled ? "Import cancelled" : detail.find("Import tools missing.") == 0 || detail.find("Python 3.9+ not found;") == 0 || detail.find("SHADERWALL_PYTHON must be") == 0 ? "The shader import tools are unavailable."
                                                                                                                                                                                               : tr("Could not import wallpaper.");
            notices.active.detail = cancelled ? "" : detail;
            error = !cancelled;
            importFailed = !cancelled;
        }
    }
    // A bundled assignment matches its linked entry by catalogue id; a path
    // assignment matches the payload the entry currently resolves to.
    std::filesystem::path resolve(const swsettings::Settings& s, bool saver = false) const {
        if (saver) {
            if (!swsettings::is_bundled(s.shader)) return s.shader.empty() ? fs::path{} : fs::path(swutf8::widen(s.shader));
            auto p = swdefaults::find(shaderCatalog, swsettings::bundled_id(s.shader), dir);
            if (p.empty()) throw std::runtime_error("Unknown bundled shader id: " + std::string(swsettings::bundled_id(s.shader)));
            return p;
        }
        return swsettings::resolve_shader(s, config, dir, swdefaults::default_payload(shaderCatalog, dir, s.hdr),
            swsettings::is_bundled(s.shader) ? swdefaults::find(shaderCatalog, swsettings::bundled_id(s.shader), dir) : fs::path{});
    }
    // Called while drawing, so it must not throw: an id that a later release
    // dropped is a missing wallpaper, not a failed frame. Callers that need the
    // reason call resolve() inside their own handler.

    int find_wallpaper(const swsettings::Settings& s) const noexcept {
        if (s.shader.empty()) return -1;
        const bool bundled = swsettings::is_bundled(s.shader);
        if (bundled) {
            // A string_view comparison avoids allocating inside a noexcept helper.
            const auto id = swsettings::bundled_id(s.shader);
            for (size_t i = 0; i < library.size(); ++i)
                if (std::string_view{library[i].bundledId} == id) return static_cast<int>(i);
            // A bundled id whose payload the catalogue no longer names cannot be
            // matched by path either: there is nothing to resolve.
            if (swdefaults::find(shaderCatalog, id, dir).empty()) return -1;
        }
        std::string resolved;
        try {
            resolved = swutf8::path(resolve(s).lexically_normal());
        } catch (const std::exception&) {
            return -1;
        }
        const auto key = swmulti::fold(resolved);
        for (size_t i = 0; i < library.size(); ++i)
            if (swmulti::fold(swutf8::path(library[i].payload.lexically_normal())) == key) return static_cast<int>(i);
        return -1;
    }
    // Why an assignment shows no library card, for the picker's placeholder.
    // Never substitutes another shader: the saved value stays exactly as written
    // until the user picks a replacement.
    const char* missing_reason(const swsettings::Settings& s, bool saver) const noexcept {
        if (s.shader.empty() || find_wallpaper(s) >= 0) return nullptr;
        const bool bundled = swsettings::is_bundled(s.shader);
        // A shader that resolves to a readable file is present even when it has
        // no library card, so only a failed resolution or an absent payload is
        // reported. Custom profiles and the screensaver resolve differently.
        fs::path path;
        try {
            path = resolve(s, saver);
        } catch (const std::exception&) {
            if (!bundled) return "Wallpaper file missing";
            // The catalogue lookup takes a view, so nothing allocates here.
            return shaderCatalog.find(swsettings::bundled_id(s.shader)) ? "Wallpaper payload missing" : "Wallpaper no longer bundled";
        }
        return swlibrary::assignment_problem(path, bundled, bundled && shaderCatalog.find(swsettings::bundled_id(s.shader)) != nullptr);
    }
    void error_details_dialog() {
        ImGui::SetNextWindowSize(ImVec2(swui::dp(480), swui::dp(260)), ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("Error details", nullptr, ImGuiWindowFlags_NoSavedSettings)) {
            if (ImGui::BeginChild("##message", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_None)) {
                ImGui::TextWrapped("%s", detailsNotice.text.c_str());
                ImGui::TextWrapped("%s", detailsNotice.detail.c_str());
            }
            ImGui::EndChild();
            swui::row({swui::button(tl("Copy details", "log.copy-details"), [&] { ImGui::SetClipboardText((detailsNotice.text + "\n" + detailsNotice.detail).c_str()); }), swui::button(tl("Close", "dialog.close"), [] { ImGui::CloseCurrentPopup(); })});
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
        swui::form("import",
            {swui::path_field(fl("Shader file", "import.shader-file"), importSource, "No file selected", [&] { importFailed = !action([&] {auto p=pick_import(false);if(p){importSource=swutf8::path(*p);importTitle=swutf8::path(p->stem());importAssets.clear();} }, tr("Could not import wallpaper.")); }, sourceHelp), swui::text(fl("Name", "import.name"), importTitle, "", "The name displayed in the wallpaper Library.")});
        const auto lower = swmulti::fold(importSource);
        const bool json = lower.size() >= 5 && lower.compare(lower.size() - 5, 5, ".json") == 0;
        if (json) {
            swui::form("assets", {swui::path_field(fl("Asset map", "import.asset-map"), importAssets, "Optional", [&] { importFailed = !action([&] {auto p=pick_import(true);if(p)importAssets=swutf8::path(*p); }, tr("Could not import wallpaper.")); }, mapHelp)});
            swui::caption(tr("Shadertoy imports support local assets only."));
        }
        bool validName = false, validSource = false;
        try {
            swlibrary::validate_title(importTitle);
            validName = true;
        } catch (const std::exception&) {
        }
        try {
            if (!importSource.empty()) {
                (void)swlibrary::output_extension(fs::path(swutf8::widen(importSource)));
                validSource = true;
            }
        } catch (const std::exception&) {
        }
        if (!importSource.empty() && !validSource) swui::caption(tr("Unsupported shader file."));
        ImGui::EndDisabled();
        if (importJob.active() || status == "Import cancelled" || importFailed) {
            ImGui::TextWrapped("%s", status.c_str());
            if (importFailed && error && !notices.active.detail.empty()) {
                if (ImGui::Button(tl("Details", "dialog.details"))) {
                    detailsNotice = notices.active;
                    ImGui::OpenPopup("Error details");
                }
                swui::help_tip(tr("Show additional information about this message."));
                error_details_dialog();
            }
        }
        auto palette = appearance.colors();
        if (importJob.active()) {
            swui::row({swui::button(tl("Cancel import", "import.cancel"), [&] {importJob.cancel();importCancelling=true;status = tr("Cancelling import..."); }, !importCancelling, nullptr, "Stop the current import without adding the wallpaper.")});
        } else {
            swui::row({swui::button(tl("Cancel", "import.dismiss"), [] { ImGui::CloseCurrentPopup(); }), swui::button(tl("Import", "import.start"), [&] { importFailed = !action([&] {auto input=fs::absolute(fs::path(swutf8::widen(importSource)));auto assets=json&&!importAssets.empty()?fs::absolute(fs::path(swutf8::widen(importAssets))):fs::path{};importCancelling=false;importJob.start(library_root(),dir,input,assets,importTitle);status = tr("Importing wallpaper..."); }, tr("Could not import wallpaper.")); }, validName && validSource, &palette, "Add the wallpaper to the Library.")});
        }
        ImGui::EndPopup();
    }
    // The output filter labels are product vocabulary, so they live here rather
    // than in the portable toolbar.
    static constexpr const char* outputModes[] = {"All modes", "SDR", "HDR"};

    void library_panel() {
        if (!libraryLoaded) {
            libraryLoaded = true;
            action([&] { refresh_library(); }, tr("Could not refresh the Library."));
        }
        if (!thumbnailQueue.empty())
            ImGui::TextDisabled("%s", format("Preparing thumbnails: {} of {}", thumbnailDone, thumbnailTotal));
        else if (thumbnailFailed == 1)
            ImGui::TextDisabled("%s", nformat(1, "{} thumbnail failed. Refresh to retry.", "{} thumbnails failed. Refresh to retry.", 1));
        else if (thumbnailFailed > 1)
            ImGui::TextDisabled("%s", nformat(thumbnailFailed, "{} thumbnail failed. Refresh to retry.", "{} thumbnails failed. Refresh to retry.", thumbnailFailed));
        swgallery::toolbar(libraryFilter, galleryMode, outputModes, 3, [&] { refreshLibraryPending = true; }, [&] {importCompleted=false;importFailed=false;ImGui::OpenPopup("Import wallpaper"); }, "Search wallpapers");
        if (!adoption_candidates().empty()) {
            // Only reachable when a same-titled, byte-identical copy of a still
            // shipped wallpaper exists, which is the upgrade case it repairs.
            swui::row({swui::button(tl("Adopt updated bundled wallpapers", "library.adopt-bundled"), [&] { adopt_bundled_updates(); }, true, nullptr, "Point copies of bundled wallpapers at the installed version. The previous copy is kept beside it so saved profiles keep working.")});
        }
        auto indices = swgallery::filtered_entries(library, libraryFilter, static_cast<swgallery::Mode>(galleryMode));
        const auto views = swgallery::views_of(library);
        const int librarySelected = swlibrary::find_folder(library, libraryBrowseFolder);
        if (indices.empty())
            swui::caption(library.empty() ? "Import a wallpaper to get started." : "No matching wallpapers.");
        else {
            const int choice = swgallery::grid_view(views, indices, librarySelected, appearance.colors(), [&](const auto& item, ImVec2 lo, ImVec2 hi) {
                const auto* entry = swgallery::entry_for(library, item);
                if (!entry) return swgallery::Image{ImTextureID_Invalid, true};
                return hover_image(entry->payload, {}, true, lo, hi, swgallery::lookup(galleryCache, device, *entry));
            });
            if (choice != librarySelected && choice >= 0) libraryBrowseFolder = library.at(static_cast<size_t>(choice)).folder;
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
            if (error && status == tr("Could not read the session log.")) {
                status.clear();
                notices.active.detail.clear();
                error = false;
            }
        } catch (const std::exception& e) {
            logReadFailed = true;
            status = tr("Could not read the session log.");
            notices.active.detail = e.what();
            error = true;
        }
    }
    void session_log_panel() {
        swui::section(tr("Session log"));
        if (!logRead) refresh_session_log();
        if (logReadFailed)
            swui::caption(tr("Could not read the session log."));
        else if (!sessionLog || sessionLog->text.empty())
            swui::caption(tr("No session log available."));
        else {
            if (sessionLog->truncated) swui::caption(tr("Showing the most recent log entries."));
            if (ImGui::BeginChild("##session-log", ImVec2(0, swui::dp(180)), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
                if (appearance.mono) ImGui::PushFont(appearance.mono, 15);
                ImGui::TextUnformatted(sessionLog->text.c_str());
                if (appearance.mono) ImGui::PopFont();
            }
            ImGui::EndChild();
        }
        swui::row({swui::button(tl("Refresh", "log.refresh"), [&] { refresh_session_log(); }, true, nullptr, "Read the latest session log entries."), swui::button(tl("Copy log", "log.copy"), [&] {ImGui::SetClipboardText(sessionLog->text.c_str());status = tr("Log copied.");notices.active.detail.clear();error=false; }, sessionLog && !sessionLog->text.empty(), nullptr, "Copy the displayed log entries to the clipboard."), swui::button(tl("Open log folder", "log.open-folder"), [&] { action([&] {auto p=session_log_path().parent_path();if(reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)throw std::runtime_error("Cannot open session log folder"); }, tr("Could not open the log folder.")); }, !fixtureMode, nullptr, "Open the folder containing the session log in File Explorer.")});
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
                swui::form("diagnostic-display", {{fl("Display", "diag.display"), [&](float width) {
                                                       ImGui::SetNextItemWidth(width);
                                                       const auto label = diagnostic_display_name(diagnosticSlot);
                                                       if (ImGui::BeginCombo("##diagnostic-monitor", label.c_str())) {
                                                           for (unsigned i = 0; i < swdiag::maxOutputs; ++i)
                                                               if (current(i)) {
                                                                   ImGui::PushID(static_cast<int>(i));
                                                                   const auto name = diagnostic_display_name(i);
                                                                   if (ImGui::Selectable(name.c_str(), i == diagnosticSlot)) diagnosticSlot = i;
                                                                   ImGui::PopID();
                                                               }
                                                           ImGui::EndCombo();
                                                       }
                                                   },
                                                     "Choose the display to inspect."}});
            }
        }
        const bool collect = diagnosticCollect;
        swui::form("diagnostic-timing", {swui::toggle(fl("Collect GPU timing", "diag.collect-timing"), diagnosticCollect, "Collect detailed GPU execution measurements while Diagnostics is open. This may introduce a small measurement overhead.")});
        if (collect != diagnosticCollect) diagnosticPoll = {};
        if (connected) {
            ImGui::TextDisabled("%s", tr(!diagnosticCollect ? "Collection disabled" : diagnosticLeaseActive ? "Collecting"
                                                                                                            : "Waiting for samples..."));
            if (current(diagnosticSlot)) (void)swdiag::graphs(diagnosticHistory, diagnosticSlot, tick, palette);
        } else
            ImGui::TextWrapped("%s", tr("No recent measurements available."));
        if (swui::disclosure(tl("Measurement details", "diag.measurement-details"))) {
            ImGui::TextWrapped("%s", tr("Measurements are collected in one-second intervals. Missing samples appear as gaps. GPU execution time excludes desktop composition. CPU draw-start intervals do not measure display scanout. Additional GPU timing collection stops when Diagnostics is no longer visible."));
            if (diagnosticText) {
                if (appearance.mono) ImGui::PushFont(appearance.mono, swui::metrics().font);
                ImGui::TextWrapped("%s", diagnosticText->c_str());
                if (appearance.mono) ImGui::PopFont();
            }
        }
        swui::row({swui::button(tl("Retry update", "diag.retry-update"), [&] { action([&] {if(!sweditor::notify(config))throw std::runtime_error("No eligible engine for this profile.");status=swutf8::bytes(u8"Saved · Update requested"); }, tr("Could not request an update.")); }, original.has_value() && !dirty() && !fixtureMode, nullptr, "Ask the running ShaderWall instance to reload the saved profile."), swui::button(tl("Clear history", "log.clear"), [&] {diagnosticHistory.clear();diagnosticText.reset();diagnosticLeaseActive=false;diagnosticPoll={}; }, true, nullptr, "Clear the recorded measurements in this window.")});
        if (display < 0) session_log_panel();
    }

    void launch() {
        action([&] {if(!original||dirty())throw std::runtime_error("Save the profile before launching");HANDLE owner=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\ShaderWall.DesktopOwner");if(owner){CloseHandle(owner);throw std::runtime_error("ShaderWall is already running. Exit it from the tray before restarting.");}if(!custom)start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet");else start.launch(dir/L"ShaderWall.exe",L"--multi --tray --quiet --config "+quote(config.wstring()));status = tr("Launch requested. See session.log for engine diagnostics."); });
    }
    bool autostart(bool enable) {
        return action([&] {if(custom)throw std::runtime_error("Autostart uses the default profile only");if(enable){if(!original)throw std::runtime_error("Apply the default profile before enabling start at sign-in.");auto exe=dir/L"ShaderWallStartup.exe";if(!fs::is_regular_file(exe))throw std::runtime_error("Missing startup launcher");swtray::set_startup(swmulti::startup_command(exe.wstring()),true);}else swtray::set_startup(L"",false);status.clear(); }, tr("Could not update start at sign-in."));
    }

    void shader_parameters(const fs::path& p, swparam::Overrides& values, swplaylist::Entry* occurrence = nullptr, const std::string& identity = {}) {
        const auto now = Clock::now();
        if (p != parameterPath || now >= parameterPoll) {
            parameterPoll = now + std::chrono::seconds(1);
            std::error_code ec;
            const auto stamp = p.empty() ? fs::file_time_type{} : fs::last_write_time(p, ec);
            const auto nextStamp = ec ? std::optional<fs::file_time_type>{} : std::optional<fs::file_time_type>{stamp};
            if (p != parameterPath || nextStamp != parameterStamp) {
                if (p == parameterPath) hover.clear();
                parameterPath = p;
                parameterStamp = nextStamp;
                parameterSchema = {};
                parameterSchemaKnown = false;
                parameterExposure = false;
                parameterError.clear();
                parameterNote.clear();
                parameterRecovery = false;
                try {
                    if (!p.empty()) {
                        parameterSchema = swparam::file_schema(p);
                        parameterSchemaKnown = true;
                        try {
                            parameterExposure = shader_source::exposure_supported(p);
                        } catch (const std::exception&) {
                            parameterExposure = false;
                        }
                    }
                } catch (const std::exception& e) {
                    parameterError = e.what();
                }
            }
        }
        if (!parameterError.empty()) {
            swui::caption(tr("Could not read shader parameters."));
            if (ImGui::Button(tl_id("Details", "parameter-error"))) {
                detailsNotice = {tr("Could not read shader parameters."), parameterError, true};
                ImGui::OpenPopup("Error details");
            }
            swui::help_tip(tr("Show additional information about this message."));
            error_details_dialog();
            return;
        }
        // Linked wallpapers let the schema change under a saved profile, so
        // reconcile before the controls pack a value the shader cannot accept.
        // The result stays in the caller's draft, which makes the repair an
        // ordinary unsaved change the user reviews and applies. An unresolved or
        // unreadable shader is not a shader without parameters, so its saved
        // overrides are left exactly as written.
        {
            auto reconciled = swparam::reconcile(parameterSchema, values, parameterSchemaKnown);
            if (reconciled.changed()) {
                if (!occurrence) values = std::move(reconciled.values);
                parameterNote = repaired_parameters(reconciled);
                parameterRecovery = !occurrence;
            }
        }
        if (!parameterNote.empty()) swui::caption(parameterNote.c_str());
        // Without a schema the controls would present every saved parameter as if
        // the shader had rejected it. An unresolved shader says so instead; the
        // built-in default simply has no parameters to show.
        if (parameterSchemaKnown) {
            if (occurrence) {
                playlist_parameters(*occurrence, identity);
            } else {
                auto selection = swui::import_selection(parameterSchema, values);
                if (swui::parameter_controls(parameterSchema, selection)) values = swui::flatten(parameterSchema, selection);
            }
        } else if (!parameterPath.empty()) {
            swui::caption(tr("Shader parameters are unavailable until the wallpaper can be loaded."));
        }
    }
    // One configured entry today; the row can be repeated for a future collection.
    // No new playback state is introduced until the runtime supports cycling.

    void wallpaper_row(swsettings::Settings& s, bool saver = false) {
        const int chosen = find_wallpaper(s);
        const auto* entry = chosen >= 0 ? &library.at(static_cast<size_t>(chosen)) : nullptr;
        // An assignment naming a shader this install no longer ships still has to
        // draw: the row reports it and the context menu offers a replacement. The
        // saved value is never rewritten behind the user's back.
        const char* missing = missing_reason(s, saver);
        ImGui::BeginGroup();
        if (ImGui::GetContentRegionAvail().x >= swui::dp(170)) {
            swgallery::thumbnail_view(ImVec2(swui::dp(80), swui::dp(45)), appearance.colors(), [&](ImVec2 lo, ImVec2 hi) {
                auto image = entry ? swgallery::lookup(galleryCache, device, *entry) : swgallery::Image{ImTextureID_Invalid, true};
                if (missing) return image;
                std::filesystem::path path;
                try {
                    path = resolve(s, saver);
                } catch (const std::exception&) {
                    return image;
                }
                return hover_image(path, s.parameters, !saver, lo, hi, image, s.exposureEV); }, entry ? "No thumbnail" : missing ? "Missing"
                    : s.shader.empty()                                                                                                                         ? "Built-in"
                                                                                                                                                               : "External");
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        if (entry) {
            ImGui::TextWrapped("%s", entry->title.c_str());
            swui::caption(entry->hdr ? "HDR" : "SDR");
        } else {
            // A bundled id has no linked entry when the catalogue lacks it or the
            // user has not opened the Library yet; show the catalogue title.
            const auto* bundled = swsettings::is_bundled(s.shader) ? shaderCatalog.find(swsettings::bundled_id(s.shader)) : nullptr;
            const auto label = bundled ? std::string(bundled->title)
                : s.shader.empty()     ? std::string{}
                                       : swutf8::path(fs::path(swutf8::widen(s.shader)).filename());
            ImGui::TextWrapped("%s", !label.empty() ? label.c_str() : s.shader.empty() ? (saver ? "Built-in dim animation" : "Built-in shader")
                                                                                       : "");
            swui::caption(s.shader.empty() ? "Built-in" : bundled ? "Bundled"
                                                                  : "External shader file");
            if (missing) swui::caption(missing);
        }
        ImGui::EndGroup();
        ImGui::EndGroup();
        // The group includes the thumbnail and name, even when the thumbnail is
        // hidden at a narrow width. An explicit popup ID also works on Dummy items.
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            ImGui::OpenPopup("##wallpaper-file");
        if (ImGui::BeginPopup("##wallpaper-file")) {
            if (ImGui::MenuItem(tl("Browse shader file...", "shader.browse"))) browse(s, saver);
            swui::help_tip(tr("Use a shader file outside the Library."));
            if (missing && ImGui::MenuItem(tl("Clear missing wallpaper", "shader.clear-missing"))) {
                // Explicit repair: drops the unresolvable value and its parameters
                // so the output follows the built-in default again.
                action([&] {
                    auto next = s;
                    next.shader.clear();
                    next.parameters.clear();
                    swsettings::validate(next);
                    s = std::move(next);
                    release_preview();
                    status = tr("Missing wallpaper cleared. Apply to save the change.");
                });
            }
            ImGui::EndPopup();
        }
    }
    // Selection edits only the caller's draft; no navigation or persistence here.

    bool select_wallpaper(swsettings::Settings& s, const swlibrary::Entry& entry, bool saver = false) {
        return action([&] {
            if (!fs::is_regular_file(entry.payload) || !sweditor::supported(entry.payload))
                throw std::runtime_error("Wallpaper file is missing or unsupported");
            // A linked entry stores the catalogue id, so a bundled update follows
            // this assignment without the profile pinning an install path.
            const std::string value = entry.bundledId.empty() ? swutf8::path(entry.payload) : std::string(swsettings::bundled_prefix) + entry.bundledId;
            if (s.shader == value) return;
            auto next = s;
            next.shader = value;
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
            status = tr("Wallpaper selected. Apply to save the change.");
        });
    }
    void read_user_presets() {
        try {
            auto bytes = swpersonal::snapshot(presetPath);
            auto store = swpersonal::load(bytes);
            presetOriginal = std::move(bytes);
            presetStore = std::move(store);
            presetStoreKnown = true;
            presetStoreError.clear();
        } catch (const std::exception& e) {
            presetStoreKnown = false;
            presetStoreError = e.what();
        }
    }
    bool publish_presets(swpersonal::Store next) {
        if (!presetStoreKnown) throw std::runtime_error("Reload the preset store before saving");
        auto bytes = swpersonal::save_atomic(presetPath, next, presetOriginal);
        presetOriginal = std::move(bytes);
        presetStore = std::move(next);
        if (!fixtureMode) (void)sweditor::notify(config);
        return true;
    }
    std::optional<swselection::Asset> playlist_asset(std::string_view reference, bool hdr) const {
        return swselection::resolve_asset(reference, library_root(), shaderCatalog, dir, hdr);
    }
    bool same_playlist_asset(std::string_view a, std::string_view b) const {
        if (swselection::same_wallpaper(a, b)) return true;
        auto left = playlist_asset(a, false), right = playlist_asset(b, false);
        return left && right && swselection::same_wallpaper(left->identity, right->identity);
    }
    std::string playlist_title(const swplaylist::Entry& entry) const {
        if (entry.selection.wallpaper == swselection::defaultWallpaper) return tr("Default wallpaper");
        for (const auto& item : library)
            if (swselection::same_wallpaper(swselection::reference_for(item), entry.selection.wallpaper)) return item.title;
        if (swsettings::is_bundled(entry.selection.wallpaper)) {
            if (const auto* item = shaderCatalog.find(swsettings::bundled_id(entry.selection.wallpaper))) return item->title;
        }
        if (auto asset = playlist_asset(entry.selection.wallpaper, false)) return swutf8::path(asset->payload.filename());
        return std::string(tr("Missing wallpaper")) + ": " + entry.selection.wallpaper;
    }
    void playlist_parameters(swplaylist::Entry& entry, const std::string& identity) {
        const auto& schema = parameterSchema;
        const auto sameAsset = [&](std::string_view a, std::string_view b) { return same_playlist_asset(a, b); };
        auto resolve = [&](const swplaylist::Entry& item) {
            return swplaylist::resolve_parameters(item, identity, &schema, presetStoreKnown ? &presetStore : nullptr, sameAsset);
        };
        auto choose = [&](const swselection::PresetRef& ref) {
            if (swselection::same(entry.selection.preset, ref)) return;
            // Selecting a preset changes only keys it supplies. Preserve effective
            // unaffected values as local edits, rather than inheriting another entry.
            auto next = entry;
            swparam::Overrides current;
            try {
                current = resolve(entry).values;
            } catch (const std::exception&) {
                current = swparam::reconcile(schema, entry.parameters).values;
            }
            next.selection.preset = ref;
            next.parameters.clear();
            auto baseValues = resolve(next).values;
            if (ref.kind != swselection::PresetKind::Default)
                next.parameters = swparam::locals_after_preset(schema, current, entry.parameters, baseValues);
            entry = std::move(next);
        };
        if (entry.selection.wallpaper == swselection::defaultWallpaper && !schema.parameters.empty()) {
            if (ImGui::Button(tl_id("Customize default wallpaper", "playlist.concrete"))) entry.selection.wallpaper = identity;
            swui::help_tip(tr("Choose the current bundled wallpaper explicitly before saving a preset."));
        }
        if (entry.selection.wallpaper != swselection::defaultWallpaper) {
            std::string label = tr("Default");
            if (entry.selection.preset.kind == swselection::PresetKind::Authored)
                label = entry.selection.preset.key;
            else if (entry.selection.preset.kind == swselection::PresetKind::User) {
                const auto* found = swpersonal::find(presetStore.presets, entry.selection.preset.key);
                label = found ? found->preset.label : tr("Missing preset");
            }
            swui::caption(tr("Preset"));
            if (ImGui::BeginCombo("##playlist-preset", label.c_str())) {
                if (ImGui::Selectable(tr("Default"), entry.selection.preset.kind == swselection::PresetKind::Default)) action([&] { choose({}); });
                for (size_t i = 0; i < schema.presets.size(); ++i) {
                    const auto& preset = schema.presets[i];
                    ImGui::PushID(static_cast<int>(i));
                    const auto ref = swselection::PresetRef{swselection::PresetKind::Authored, preset.label};
                    const ImVec2 pos = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##authored", swselection::same(entry.selection.preset, ref), 0, ImVec2(0, ImGui::GetTextLineHeight()))) action([&] { choose(ref); });
                    ImGui::GetWindowDrawList()->AddText(pos, ImGui::GetColorU32(ImGuiCol_Text), preset.label.c_str());
                    ImGui::PopID();
                }
                if (presetStoreKnown)
                    for (const auto& preset : presetStore.presets) {
                        if (!sameAsset(preset.wallpaper, identity)) continue;
                        ImGui::PushID(preset.id.c_str());
                        const auto ref = swselection::PresetRef{swselection::PresetKind::User, preset.id};
                        const ImVec2 pos = ImGui::GetCursorScreenPos();
                        if (ImGui::Selectable("##user", swselection::same(entry.selection.preset, ref), 0, ImVec2(0, ImGui::GetTextLineHeight()))) action([&] { choose(ref); presetName = preset.preset.label; });
                        ImGui::GetWindowDrawList()->AddText(pos, ImGui::GetColorU32(ImGuiCol_Text), preset.preset.label.c_str());
                        ImGui::PopID();
                    }
                ImGui::EndCombo();
            }
        }
        if (!presetStoreKnown) {
            swui::caption(presetStoreError.c_str());
            if (ImGui::Button(tl_id("Reload presets", "playlist.reload-presets"))) read_user_presets();
        }
        auto baseEntry = entry;
        baseEntry.parameters.clear();
        swparam::Overrides baseValues;
        try {
            auto values = resolve(baseEntry);
            baseValues = std::move(values.values);
            if (values.presetMigration.changed()) swui::caption(tr("Some saved preset values need reconciliation."));
        } catch (const std::exception& e) {
            swui::caption(e.what());
            return; // preserve the unresolved reference; choose another preset explicitly
        }
        swui::ParameterSelection local;
        local.local = swparam::reconcile(schema, entry.parameters).values;
        if (swui::parameter_controls(schema, local, &baseValues)) entry.parameters = std::move(local.local);
        if (!presetStoreKnown || schema.parameters.empty() || entry.selection.wallpaper == swselection::defaultWallpaper) return;
        ImGui::InputText(tl_id("Preset name", "playlist.preset-name"), &presetName);
        const bool validName = swparam::label_valid(presetName);
        ImGui::BeginDisabled(!validName);
        if (ImGui::Button(tl_id("Save as preset", "playlist.save-preset"))) action([&] {
            auto record = swpersonal::capture_user_preset(swlibrary::new_id(), identity, schema, resolve(entry).values, presetName, true);
            auto id = record.id;
            if (publish_presets(swpersonal::add_preset(presetStore, std::move(record)))) {
                entry.selection.preset = {swselection::PresetKind::User, std::move(id)};
                entry.parameters.clear();
            }
        });
        ImGui::EndDisabled();
        if (entry.selection.preset.kind == swselection::PresetKind::User) {
            const auto* selected = swpersonal::find(presetStore.presets, entry.selection.preset.key);
            if (!selected) return;
            const auto id = selected->id, asset = selected->wallpaper;
            ImGui::BeginDisabled(!validName);
            if (ImGui::Button(tl_id("Rename", "playlist.rename-preset"))) action([&] { publish_presets(swpersonal::rename_preset(presetStore, id, asset, presetName)); });
            ImGui::SameLine();
            if (ImGui::Button(tl_id("Duplicate", "playlist.duplicate-preset"))) action([&] {
                auto newId = swlibrary::new_id();
                if (publish_presets(swpersonal::duplicate_preset(presetStore, id, asset, newId, presetName))) entry.selection.preset.key = std::move(newId);
            });
            ImGui::EndDisabled();
            if (ImGui::Button(tl_id("Replace preset", "playlist.replace-preset"))) ImGui::OpenPopup("##replace-preset");
            ImGui::SameLine();
            if (ImGui::Button(tl_id("Delete preset", "playlist.delete-preset"))) ImGui::OpenPopup("##delete-preset");
            if (ImGui::BeginPopup("##replace-preset")) {
                swui::caption(tr("Other playlist entries using this preset will use the new values."));
                if (ImGui::Button(tl_id("Replace", "playlist.confirm-replace"))) {
                    action([&] { if (publish_presets(swpersonal::replace_preset(presetStore, id, asset, schema, resolve(entry).values, true))) entry.parameters.clear(); });
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
            if (ImGui::BeginPopup("##delete-preset")) {
                swui::caption(tr("Entries using this preset will report a missing preset. Delete it?"));
                if (ImGui::Button(tl_id("Delete", "playlist.confirm-delete"))) {
                    action([&] { publish_presets(swpersonal::delete_preset(presetStore, id, asset)); });
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
        }
    }
    fs::path playlist_editor(swplaylist::Playlist& playlist, swsettings::Settings& s, const char* ownerId) {
        if (!libraryLoaded) {
            libraryLoaded = true;
            action([&] { refresh_library(); }, tr("Could not refresh the Library."));
        }
        ImGui::PushID(ownerId);
        auto& focus = playlistFocus[ImGui::GetID("##playlist-focus")];
        if (!swplaylist::find(playlist, focus)) focus = playlist.items.front().id;
        swui::section(tr("Wallpapers"));
        for (const auto& item : playlist.items) {
            ImGui::PushID(item.id.c_str());
            const auto label = playlist_title(item);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##entry", focus == item.id, 0, ImVec2(0, ImGui::GetTextLineHeight()))) focus = item.id;
            ImGui::GetWindowDrawList()->AddText(pos, ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
            if (item.conditions.time) {
                const auto [from, until] = *item.conditions.time;
                ImGui::TextDisabled("%02u:%02u - %02u:%02u", from / 60, from % 60, until / 60, until % 60);
            }
            ImGui::PopID();
        }
        auto index = *swplaylist::find(playlist, focus);
        ImGui::BeginDisabled(playlist.items.size() >= swplaylist::maxItems);
        if (ImGui::Button(tl_id("Add wallpaper", "playlist.add"))) {
            swplaylist::Entry item;
            for (size_t n = 1;; ++n) {
                item.id = "wallpaper-" + std::to_string(n);
                if (!swplaylist::find(playlist, item.id)) break;
            }
            item.selection.wallpaper = swselection::defaultWallpaper;
            focus = item.id;
            playlist.items.push_back(std::move(item));
            index = playlist.items.size() - 1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(playlist.items.size() <= 1);
        if (ImGui::Button(tl_id("Remove", "playlist.remove"))) {
            playlist.items.erase(playlist.items.begin() + static_cast<ptrdiff_t>(index));
            index = std::min(index, playlist.items.size() - 1);
            focus = playlist.items[index].id;
        }
        ImGui::EndDisabled();
        if (playlist.items.size() > 1) {
            ImGui::BeginDisabled(index == 0);
            if (ImGui::Button(tl_id("Move up", "playlist.up"))) {
                std::swap(playlist.items[index], playlist.items[index - 1]);
                --index;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(index + 1 == playlist.items.size());
            if (ImGui::Button(tl_id("Move down", "playlist.down"))) {
                std::swap(playlist.items[index], playlist.items[index + 1]);
                ++index;
            }
            ImGui::EndDisabled();
            bool shuffle = playlist.order == swplaylist::Order::Shuffle;
            const std::string orderLabel = tr("Shuffle");
            swui::form("playlist-order", {swui::toggle({orderLabel.c_str(), "playlist.shuffle"}, shuffle, tr("Pick the next wallpaper at random instead of in order."))});
            playlist.order = shuffle ? swplaylist::Order::Shuffle : swplaylist::Order::Sequential;
            int seconds = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(playlist.duration).count());
            if (ImGui::InputInt(tl_id("Change every (seconds)", "playlist.interval"), &seconds, 60, 600)) playlist.duration = std::chrono::seconds(std::clamp(seconds, 1, 86400));
        }
        auto& entry = playlist.items[index];
        ImGui::PushID(entry.id.c_str());
        auto asset = playlist_asset(entry.selection.wallpaper, s.hdr);
        const auto palette = appearance.colors();
        int chosen = -1;
        for (size_t i = 0; i < library.size(); ++i)
            if (asset && library[i].payload.lexically_normal() == asset->payload) {
                chosen = static_cast<int>(i);
                break;
            }
        const auto views = swgallery::views_of(library);
        const int selected = swgallery::picker(views, wallpaperFilter, chosen, palette, [&](const auto& item, ImVec2 lo, ImVec2 hi) {
            const auto* candidate = swgallery::entry_for(library, item);
            if (!candidate) return swgallery::Image{ImTextureID_Invalid, true};
            swparam::Overrides values;
            if (asset && candidate->payload.lexically_normal() == asset->payload && parameterSchemaKnown && parameterPath == asset->payload) {
                try {
                    values = swplaylist::resolve_parameters(entry, asset->identity, &parameterSchema, presetStoreKnown ? &presetStore : nullptr,
                        [&](std::string_view a, std::string_view b) { return same_playlist_asset(a, b); })
                                 .values;
                } catch (const std::exception&) {
                    return swgallery::lookup(galleryCache, device, *candidate);
                }
            }
            return hover_image(candidate->payload, values, true, lo, hi, swgallery::lookup(galleryCache, device, *candidate), s.exposureEV);
        });
        if (selected >= 0 && selected != chosen) {
            const auto& candidate = library.at(static_cast<size_t>(selected));
            if (fs::is_regular_file(candidate.payload) && sweditor::supported(candidate.payload)) {
                entry.selection = {swselection::reference_for(candidate), {}};
                entry.parameters.clear();
                release_preview();
            }
        }
        if (ImGui::Button(tl_id("Browse shader file...", "playlist.browse"))) {
            swsettings::Settings temp = s;
            temp.shader = asset ? swutf8::path(asset->payload) : std::string{};
            const auto before = temp.shader;
            browse(temp, false);
            if (temp.shader != before && !temp.shader.empty()) {
                entry.selection = {std::string(swidentity::filePrefix) + swutf8::path(fs::absolute(swutf8::widen(temp.shader)).lexically_normal()), {}};
                entry.parameters.clear();
            }
        }
        if (ImGui::CollapsingHeader(tl_id("Conditions", "playlist.conditions"))) {
            if (ImGui::Button(tl_id("Always", "playlist.always"))) entry.conditions = {};
            ImGui::SameLine();
            if (ImGui::Button(tl_id("Daytime only", "playlist.day"))) entry.conditions.time = swplaylist::TimeRange{420, 1140};
            ImGui::SameLine();
            if (ImGui::Button(tl_id("Nighttime only", "playlist.night"))) entry.conditions.time = swplaylist::TimeRange{1140, 420};
            bool timed = entry.conditions.time.has_value();
            if (ImGui::Checkbox(tl_id("Only between these times", "playlist.timed"), &timed)) {
                if (timed)
                    entry.conditions.time = swplaylist::TimeRange{420, 1140};
                else
                    entry.conditions.time.reset();
            }
            if (entry.conditions.time) {
                auto [from, until] = *entry.conditions.time;
                int start[2]{static_cast<int>(from / 60), static_cast<int>(from % 60)};
                int end[2]{static_cast<int>(until / 60), static_cast<int>(until % 60)};
                bool changed = ImGui::InputInt2(tl_id("From (hour, minute)", "playlist.from"), start);
                changed |= ImGui::InputInt2(tl_id("Until (hour, minute)", "playlist.until"), end);
                if (changed) {
                    unsigned first = static_cast<unsigned>(std::clamp(start[0], 0, 23) * 60 + std::clamp(start[1], 0, 59));
                    unsigned last = static_cast<unsigned>(std::clamp(end[0], 0, 24) * 60 + (end[0] >= 24 ? 0 : std::clamp(end[1], 0, 59)));
                    if (first != last) entry.conditions.time = swplaylist::TimeRange{first, last};
                }
                if (entry.conditions.time->from > entry.conditions.time->until) swui::caption(tr("Continues into the following day."));
            }
            const char* const days[]{tr("Monday"), tr("Tuesday"), tr("Wednesday"), tr("Thursday"), tr("Friday"), tr("Saturday"), tr("Sunday")};
            for (unsigned d = 0; d < 7; ++d) {
                ImGui::PushID(static_cast<int>(d));
                bool on = (entry.conditions.days & (1u << d)) != 0;
                const std::string dayLabel = std::string(days[d]) + "###weekday";
                if (ImGui::Checkbox(dayLabel.c_str(), &on)) {
                    auto mask = on ? entry.conditions.days | (1u << d) : entry.conditions.days & ~(1u << d);
                    if (mask) entry.conditions.days = mask;
                }
                ImGui::PopID();
            }
            if (playlist.items.size() > 1) {
                bool customDuration = entry.duration.has_value();
                if (ImGui::Checkbox(tl_id("Custom duration", "playlist.duration-override"), &customDuration)) {
                    if (customDuration)
                        entry.duration = playlist.duration;
                    else
                        entry.duration.reset();
                }
                if (entry.duration) {
                    int seconds = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(*entry.duration).count());
                    if (ImGui::InputInt(tl_id("Duration (seconds)", "playlist.duration"), &seconds, 60, 600)) entry.duration = std::chrono::seconds(std::clamp(seconds, 1, 86400));
                }
            }
        }
        asset = playlist_asset(entry.selection.wallpaper, s.hdr);
        if (asset)
            shader_parameters(asset->payload, entry.parameters, &entry, asset->identity);
        else
            swui::caption(tr("Wallpaper is unavailable. Select another wallpaper to replace it."));
        ImGui::PopID();
        ImGui::PopID();
        return asset ? asset->payload : fs::path{};
    }


    void wallpaper_picker(swsettings::Settings& s, bool saver = false) {
        if (!libraryLoaded) {
            libraryLoaded = true;
            action([&] { refresh_library(); }, tr("Could not refresh the Library."));
        }
        swui::section(tr("Wallpapers"));
        wallpaper_row(s, saver);
        const int chosen = find_wallpaper(s);
        const auto palette = appearance.colors();
        const auto views = swgallery::views_of(library);
        const int selected = swgallery::picker(views, wallpaperFilter, chosen, palette, [&](const auto& item, ImVec2 lo, ImVec2 hi) {
            const auto* entry = swgallery::entry_for(library, item);
            if (!entry) return swgallery::Image{ImTextureID_Invalid, true};
            const bool configured = chosen >= 0 && library.at(static_cast<size_t>(chosen)).folder == entry->folder;
            return hover_image(entry->payload, configured ? s.parameters : swparam::Overrides{}, !saver, lo, hi, swgallery::lookup(galleryCache, device, *entry), s.exposureEV);
        });
        if (selected >= 0 && selected != chosen) select_wallpaper(s, library.at(static_cast<size_t>(selected)), saver);
    }

    // `playlist` may be null for the screensaver, which keeps a single wallpaper
    // and preset controls rather than acquiring cycling it cannot support.
    void monitor_settings(swsettings::Settings& s, swplaylist::Playlist* playlist, int di) {
        std::filesystem::path path;
        if (playlist)
            path = playlist_editor(*playlist, s, "display-playlist");
        else {
            wallpaper_picker(s);
            try {
                path = resolve(s);
            } catch (const std::exception&) {
            }
            shader_parameters(path, s.parameters);
        }
        swui::section(tr("Rendering"));
        const auto extension = swlibrary::extension(path);
        // Cursor and multi-pass controls follow the format registry, so a new
        // multi-pass or metadata-bearing format needs no edit here.
        const bool known = parameterPath == path && parameterError.empty() && parameterStamp.has_value();
        const bool cursorKnown = known && swformat::has(extension, swformat::Metadata);
        const bool exposureAvailable = known && parameterExposure;
        swui::display_controls(s, draft.adapterBudget, swformat::has(extension, swformat::MultiPass), cursorKnown, parameterSchema.cursor, exposureAvailable, display_refresh(di), display_text());
        if (!exposureAvailable && s.exposureEV != 0) swui::caption(tr("Saved wallpaper brightness is inactive for this shader."));
        // Report the mode that will actually be used. The permission alone is not
        // the effective mode: Windows must also report HDR active on this display.
        if (di >= 0 && static_cast<size_t>(di) < hdrStates.size()) {
            const int osState = hdrStates[static_cast<size_t>(di)];
            if (swui::hdr_effective(s.hdr, osState) != s.hdr) swui::caption(tr("Windows HDR is disabled. Using SDR output."));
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
    std::string diagnostic_display_name(unsigned slot) const {
        const std::string label = diagnosticHistory.series.at(slot).back().row.label;
        std::optional<size_t> match;
        for (size_t di = 0; di < displays.size(); ++di) {
            if (diagnostic_for_display(static_cast<int>(di)) != slot) continue;
            if (match) return label;
            match = di;
        }
        if (!match || *match >= descriptions.size() || descriptions[*match].empty() || descriptions[*match] == label) return label;
        return descriptions[*match] + " (" + label + ")";
    }
    double display_refresh(int di) const {
        if (di >= 0 && static_cast<size_t>(di) < displays.size()) return swrefresh::sanitize(displays[static_cast<size_t>(di)].refreshHz);
        double highest = displays.empty() ? swrefresh::fallbackHz : 1.;
        for (const auto& d : displays) highest = std::max(highest, swrefresh::sanitize(d.refreshHz));
        return highest;
    }
    double saver_refresh() const {
        double lowest = displays.empty() ? swrefresh::fallbackHz : swrefresh::maxFps;
        for (const auto& d : displays) lowest = std::min(lowest, swrefresh::sanitize(d.refreshHz));
        return lowest;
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
        auto nextPlaylist = oi >= 0 ? draft.outputs.at(static_cast<size_t>(oi)).playlist : draft.defaultPlaylist;
        const auto initialPlaylist = nextPlaylist;
        ImGui::PushID(utf8(m.id.empty() ? m.name : m.id).c_str());
        // A schema that changed under a saved profile leaves repaired overrides
        // in `next`; report that when there is no other unsaved change to show.
        const bool repaired = parameterRecovery;
        parameterRecovery = false;
        monitor_settings(next, &nextPlaylist, di);
        if (repaired && swsettings::same(next, initial) && !dirty()) {
            status = tr("Saved wallpaper parameters were adjusted for the installed shader. Apply to save the change.");
            notices.active.detail = parameterNote;
            error = false;
        }
        ImGui::PopID();
        action_if_changed(initial, next, di, oi);
        // The playlist is committed separately from the settings because it is a
        // different value, and adding or reordering entries must not depend on a
        // shader setting having changed.
        if (!swplaylist::same(nextPlaylist, initialPlaylist)) {
            action([&] {
                swplaylist::validate(nextPlaylist);
                ensure_output(di, oi);
                draft.outputs.at(static_cast<size_t>(oi)).playlist = std::move(nextPlaylist);
            });
        }
    }
    void action_if_changed(const swsettings::Settings& initial, swsettings::Settings& next, int di, int oi) {
        if (swsettings::same(next, initial)) return;
        action([&] {swsettings::validate(next);ensure_output(di,oi);next.monitor=draft.outputs.at(static_cast<size_t>(oi)).settings.monitor;draft.outputs.at(static_cast<size_t>(oi)).settings=std::move(next); });
    }
    void performance() {
        swui::section(tr("Performance"));
        auto& s = draft.defaults;
        const auto old = s;
        // The backend is a process-wide preference, so it sits with the desktop defaults rather
        // than per output.
        swui::form("backend", {{fl("Renderer", "perf.renderer"), [&](float width) {
                                    static const char* const modes[] = {"Automatic", "Direct3D 12", "Direct3D 11"};
                                    static const char* const keys[] = {"perf.renderer-auto", "perf.renderer-d3d12", "perf.renderer-d3d11"};
                                    static const char* const values[] = {"auto", "d3d12", "d3d11"};
                                    int index = 0;
                                    for (int i = 0; i < 3; ++i)
                                        if (s.backend == values[i]) index = i;
                                    ImGui::SetNextItemWidth(width);
                                    if (ImGui::BeginCombo("##backend-renderer", tr(keys[index]))) {
                                        for (int i = 0; i < 3; ++i) {
                                            const bool selected = i == index;
                                            if (ImGui::Selectable(tr(keys[i]), selected)) s.backend = values[i];
                                            if (selected) ImGui::SetItemDefaultFocus();
                                        }
                                        ImGui::EndCombo();
                                    }
                                }}});
        swui::form("workload", {swui::toggle(fl("Pause during games and GPU workloads", "perf.pause-workloads"), s.pauseGpu, "Pause all animated wallpapers while a Steam game or competing GPU workload is detected."), swui::toggle(fl("Pause during fullscreen applications", "perf.pause-fullscreen"), s.pauseFullscreen, "Pause wallpapers during fullscreen applications and presentations, even when GPU usage is low."), swui::text(fl("Additional applications", "perf.pause-apps"), s.pauseApps, "Optional", "Always pause wallpapers while these applications are running. Separate executable names with semicolons, for example game.exe;editor.exe.")});
        swui::form("threshold", {swui::enabled_field(swui::range(fl("Background GPU threshold (%)", "perf.gpu-threshold"), s.pauseGpuThreshold, 1, 100, 1, "%.0f", "Pause wallpapers when a background application reaches this utilisation on a graphics or compute engine. Foreground applications use a separate threshold of 3%."), s.pauseGpu, "Enable Pause during games and GPU workloads to use this setting.")}, 148);
        for (auto& p : draft.outputs) {
            if (s.pauseGpu != old.pauseGpu) p.settings.pauseGpu = s.pauseGpu;
            if (s.pauseGpuThreshold != old.pauseGpuThreshold) p.settings.pauseGpuThreshold = s.pauseGpuThreshold;
            if (s.pauseFullscreen != old.pauseFullscreen) p.settings.pauseFullscreen = s.pauseFullscreen;
            if (s.pauseApps != old.pauseApps) p.settings.pauseApps = s.pauseApps;
        }
        // Existing per-profile advanced overrides remain in the file; only edited
        // global fields are propagated. No changes just by opening General.
        bool shared = draft.adapterBudget > 0;
        swui::form("adapter", {swui::toggle(fl("Limit wallpaper GPU time", "perf.limit-gpu-time"), shared, "Share a GPU execution-time budget between active animated wallpapers on each graphics card.")});
        if (shared != (draft.adapterBudget > 0)) draft.adapterBudget = shared ? 50 : 0;
        if (shared) swui::form("cap", {swui::range(fl("GPU time per adapter (ms/s)", "perf.adapter-budget"), draft.adapterBudget, 1, 1000, 1, "%.0f", "Target GPU execution time per second. ShaderWall reduces wallpaper frame rates to meet this target where possible. For example, 50 ms/s corresponds to 5% of one second.")});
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

    // Catalogue selection. The manifest is the install folder, so a picker entry
    // always names a catalogue that exists; "system" defers to Windows and is the
    // default. A rejected catalogue is reported in English, because the message
    // must not depend on the catalogue it describes, and it never replaces the
    // catalogue that is currently drawing.
    void load_language() {
        languageWarning.clear();
        swlang::Preferences prefs;
        try {
            if (swfile::regular_file(languagePath)) prefs = swlang::load(languagePath);
        } catch (const std::exception& e) {
            languageWarning = std::string("The language preference could not be read: ") + e.what();
        }
        languagePref = prefs.language;
        languageHandled = languagePref;
        if (!loc.apply(dir, languagePref) && !loc.error.empty()) languageWarning = loc.error;
        languages = loc.available;
        if (!languageWarning.empty()) status = languageWarning;
    }
    // Applied between frames, never during one: every label in the frame being
    // built comes from a single catalogue, so half a page cannot change language.
    // Only a catalogue that actually loaded rewrites the preference file, so a
    // broken catalogue cannot overwrite a working choice.
    bool apply_language(const std::string& preference) {
        languageHandled = preference;
        if (!loc.apply(dir, preference)) {
            status = loc.error;
            notices.active.detail = "The previous language remains in use.";
            error = true;
            languages = loc.available;
            return false;
        }
        try {
            swsettings::atomic_save_bytes(languagePath, swlang::serialize(swlang::Preferences{preference}));
        } catch (const std::exception& e) {
            status = std::string("The language changed but the preference could not be saved: ") + e.what();
            error = true;
        }
        languages = loc.available;
        return true;
    }

    void general() {
        const std::string application = loc.tr("Application");
        swui::section(application.c_str());
        poll_startup();
        bool enabled = startupRegistered.value_or(false);
        const std::string reason = custom           ? loc.tr("Start at sign-in uses the default profile.")
            : !startupRegistered                    ? loc.tr("Windows startup registration could not be read.")
            : !enabled && !original                 ? loc.tr("Apply the default profile before enabling start at sign-in.")
            : !enabled && !startupLauncherAvailable ? loc.tr("The ShaderWall startup launcher is missing.")
                                                    : std::string{};
        const std::string startupLabel = loc.tr("Start at sign-in");
        const std::string startupHelp = loc.tr("Automatically start ShaderWall when you sign in to Windows.");
        // The picker lists the installed manifest, so an entry only ever names a
        // catalogue that exists. Follow Windows resolves through the OS interface
        // language at a frame boundary; English always works without a file.
        const std::string systemEntry = loc.tr("Follow Windows") + " · " + swlang::resolve(swlang::system_tag, languages, swlocale::system_languages());
        const std::string languageLabel = loc.tr("Language");
        const std::string languageHelp = loc.tr("Choose the language of the settings interface. A language is listed once its catalogue is installed.");
        std::vector<std::string> languageValues{swlang::system_tag}, languageNames{systemEntry};
        for (const auto& tag : languages) {
            languageValues.push_back(tag);
            languageNames.push_back(tag == swlang::source_tag ? std::string("English") : tag);
        }
        int languageIndex = 0;
        for (size_t i = 0; i < languageValues.size(); ++i)
            if (languageValues[i] == languagePref) languageIndex = static_cast<int>(i);
        swui::form("startup", {{{startupLabel.c_str(), "app.start-at-signin"}, [&](float) {
                                    ImGui::BeginDisabled(!reason.empty() || fixtureMode);
                                    const bool changed = ImGui::Checkbox("##value", &enabled);
                                    ImGui::EndDisabled();
                                    if (changed) {
                                        (void)autostart(enabled);
                                        startupPoll = {};
                                        poll_startup();
                                    }
                                },
                                   reason.empty() ? startupHelp.c_str() : reason.c_str()},
                                  {{languageLabel.c_str(), "app.language"}, [&](float w) {
                                       ImGui::SetNextItemWidth(w);
                                       if (ImGui::BeginCombo("##language", languageNames[static_cast<size_t>(languageIndex)].c_str())) {
                                           for (int i = 0; i < static_cast<int>(languageValues.size()); ++i)
                                               if (ImGui::Selectable(languageNames[static_cast<size_t>(i)].c_str(), i == languageIndex)) languagePref = languageValues[static_cast<size_t>(i)];
                                           ImGui::EndCombo();
                                       }
                                   },
                                      languageHelp.c_str()}});
    }
    void display_preferences() {
        // Every label below is a named local: swui stores some of them in slot
        // callbacks that run after the event that created them, so a temporary
        // would dangle. Widget identity comes from the ### id or the Field id, not
        // from the displayed text, so a translation cannot rename a widget.
        const std::string displaysHeading = loc.tr("Displays");
        swui::section(displaysHeading.c_str());
        bool all = draft.all;
        const std::string manageLabel = loc.tr("Manage all displays");
        const std::string manageHelp = loc.tr("Automatically manage every connected display, including newly connected displays. When disabled, only displays configured in this profile are managed.");
        swui::form("mode", {swui::toggle({manageLabel.c_str(), "displays.manage-all"}, all, manageHelp.c_str())});
        if (all != draft.all) action([&] {auto next=draft;next.all=all;swmulti::validate(next);draft=std::move(next); });
        const std::string refreshLabel = loc.label("Refresh displays", "displays.refresh"), refreshHelp = loc.tr("Detect connected displays again without restarting ShaderWall.");
        swui::row({swui::button(refreshLabel.c_str(), [&] { refreshRequested = true; }, true, nullptr, refreshHelp.c_str())});
        const std::string defaultsLabel = loc.label("Defaults for new displays", "displays.defaults"), defaultsHelp = loc.tr("Settings inherited by displays without an individual configuration.");
        const bool defaults = swui::disclosure(defaultsLabel.c_str());
        swui::help_tip(defaultsHelp.c_str());
        if (defaults) {
            auto nextDefaults = draft.defaults;
            auto nextPlaylist = draft.defaultPlaylist;
            monitor_settings(nextDefaults, &nextPlaylist, -1);
            if (!swsettings::same(nextDefaults, draft.defaults)) draft.defaults = std::move(nextDefaults);
            if (!swplaylist::same(nextPlaylist, draft.defaultPlaylist)) draft.defaultPlaylist = std::move(nextPlaylist);
        }
        const std::string profileHeading = loc.tr("Profile");
        swui::section(profileHeading.c_str());
        const auto configText = swutf8::path(config);
        ImGui::TextWrapped("%s", configText.c_str());
        // The display name is a machine identifier and stays untranslated, so the
        // state marker is its own message with context rather than a sentence
        // built from two halves.
        const std::string disconnected = loc.trc("display state", "(disconnected)");
        for (size_t i = 0; i < draft.outputs.size(); ++i)
            if (display_index(draft.outputs[i].settings) < 0) {
                ImGui::PushID(static_cast<int>(i));
                ImGui::TextWrapped("%s %s", draft.outputs[i].name.c_str(), disconnected.c_str());
                const std::string removeLabel = loc.label("Remove", "profile.remove"), removeHelp = loc.tr("Remove this disconnected display's saved configuration.");
                const bool remove = ImGui::Button(removeLabel.c_str());
                swui::help_tip(removeHelp.c_str());
                if (remove) {
                    const std::string removeSummary = loc.tr("Could not remove display configuration.");
                    action([&] { sweditor::remove(draft, i); }, removeSummary.c_str());
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
    }

    void library_detail() {
        const int chosen = swlibrary::find_folder(library, libraryBrowseFolder);
        if (chosen < 0) {
            swui::caption(tr("Select a wallpaper."));
            return;
        }
        const auto& entry = library.at(static_cast<size_t>(chosen));
        ImGui::PushFont(swtheme::semiboldFont, 18);
        ImGui::TextWrapped("%s", entry.title.c_str());
        ImGui::PopFont();
        const float width = std::max(1.f, std::min(swui::dp(560), ImGui::GetContentRegionAvail().x));
        swgallery::thumbnail_view(ImVec2(width, width * 9.f / 16.f), appearance.colors(), [&](ImVec2 lo, ImVec2 hi) {
            return hover_image(entry.payload, {}, true, lo, hi, swgallery::lookup(galleryCache, device, entry));
        });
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
            const auto row = [this](const char* label, const char* value) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                // The key is matched in English, because that is what the library
                // reports. Only the heading is displayed in the chosen language.
                const std::string key(label);
                const char* help = key == "Output" ? "The wallpaper's authored output range, independent of the display's HDR settings."
                    : key == "Encoding"            ? "The colour encoding expected from the shader."
                    : key == "Colour gamut"        ? "The colour primaries used by the shader."
                    : key == "Passes"              ? "Number of rendering passes in the shader package."
                    : key == "Assets"              ? "Number of embedded texture assets in the shader package."
                                                   : nullptr;
                const std::string heading = inspector_heading(key);
                const char* helpTip = help ? tr(help) : nullptr;
                swui::caption(heading.c_str());
                if (helpTip) swui::help_tip(helpTip);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextWrapped("%s", value);
                if (help) swui::help_tip(helpTip);
            };
            row("Output", entry.hdr ? "HDR" : "SDR");
            row("Format", swlibrary::inspector_source(entry.payload));
            for (const auto& item : inspectorRows) row(item.first.c_str(), item.second.c_str());
            ImGui::EndTable();
        }
        if (!inspectorError.empty()) {
            swui::caption(tr("Could not read shader metadata."));
            if (ImGui::Button(tl_id("Details", "metadata-error"))) {
                detailsNotice = {tr("Could not read shader metadata."), inspectorError, true};
                ImGui::OpenPopup("Error details");
            }
            swui::help_tip(tr("Show additional information about this message."));
            error_details_dialog();
        }
    }
    void library_tab() {
        swui::split("library-browser", [&] { library_panel(); }, [&] { library_detail(); });
    }

    void screensaver_page() {
        if (!saverWarning.empty()) swui::caption(saverWarning.c_str());
        if (!saverLoaded) return;
        swsettings::Settings selection;
        selection.shader = saverDraft.shader;
        selection.parameters = saverDraft.parameters;
        wallpaper_picker(selection, true);
        std::filesystem::path path;
        try {
            path = resolve(selection, true);
        } catch (const std::exception&) {
            // An unresolvable bundled id is reported on Apply; the controls just
            // have no shader metadata to show until it is corrected.
        }
        shader_parameters(path, selection.parameters);
        swui::section(tr("Rendering"));
        const auto saverText = display_text();
        swui::form("screensaver-display", {swui::frame_rate(saverDraft.fps, saver_refresh(), saverText), swui::render_scale(saverDraft.scale, saverText), swui::allow_hdr(saverDraft.allowHDR, saverText)});
        swui::form("screensaver-output", {swui::hdr_output(saverDraft.packedHDR, saverDraft.allowHDR, saverText)});
        saverDraft.shader = std::move(selection.shader);
        saverDraft.parameters = std::move(selection.parameters);
        swui::row({swui::button(tl("Preview", "saver.preview"), [&] { action([&] {swspreview::launch(dir / L"ShaderWall.scr", saverDraft, saverPreviewProcess);release_preview(); }, tr("Could not preview wallpaper.")); }, !fixtureMode && !saver_preview_running(), nullptr, "Run the screensaver with the current settings."), swui::button(tl("Restore defaults", "appearance.restore"), [&] { saverDraft = {}; release_preview(); }, true, nullptr, "Restore the default screensaver wallpaper and rendering settings. Changes are saved when you select Apply.")});
        // Registration is explicit because Windows owns it: the saver only runs
        // when SCRNSAVE.EXE names it, and Screen Saver Settings lists only the
        // copies in System32. A rebuild that replaces the registered file clears
        // the selection, so the current state is shown rather than assumed.
        {
            const auto saver = dir / L"ShaderWall.scr";
            const bool selected = swsaverreg::is_selected(saver);
            const bool listed = swsaverreg::listed(saver);
            swui::row({swui::button(selected ? "Registered" : "Use as Windows screensaver", [&] { action([&] { swsaverreg::select(saver); }, tr("Could not register the screensaver.")); }, !fixtureMode && !selected, nullptr, "Make ShaderWall the screen saver Windows launches when idle. No elevation is needed."), swui::button(listed ? "Listed in Settings" : "Add to Screen Saver list", [&] { action([&] { const auto target = swsaverreg::install_system(saver); swsaverreg::select(target); }, tr("Could not add the screensaver to the Windows list.")); }, !fixtureMode && !listed, nullptr, "Copy the saver into System32 so Screen Saver Settings offers it. Windows will ask for elevation.")});
            if (!selected)
                swui::caption(tr("Windows is not launching ShaderWall as the screen saver."));
            else if (!listed)
                swui::caption(tr("Registered and working. Add it to the Screen Saver list to select it from Windows Settings."));
        }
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
        swui::form("appearance", {{fl("Theme", "appearance.theme"), [&](float w) {const char* current=p.theme=="system"?"Follow Windows":swtheme::preset(p.theme).name;ImGui::SetNextItemWidth(w);if(ImGui::BeginCombo("##palette",current)){if(ImGui::Selectable("Follow Windows",p.theme=="system"))p.theme="system";for(const auto& t:swtheme::presets)if(ImGui::Selectable(t.name,p.theme==t.id))p.theme=t.id;ImGui::EndCombo();} }, "Choose the appearance of the settings interface."}, swui::toggle(fl("Custom accent", "appearance.custom-accent"), p.customAccent, "Override the theme's accent colour."), {fl("Accent colour", "appearance.accent"), [&](float) {ImGui::BeginDisabled(!p.customAccent);auto rgb=swtheme::color(p.accent);float v[]{rgb.x,rgb.y,rgb.z};if(ImGui::ColorEdit3("##accent",v,ImGuiColorEditFlags_NoInputs))p.accent=(static_cast<swtheme::RGB>(std::lround(v[0]*255))<<16)|(static_cast<swtheme::RGB>(std::lround(v[1]*255))<<8)|static_cast<swtheme::RGB>(std::lround(v[2]*255));ImGui::EndDisabled(); }, p.customAccent ? "Colour used for selections, focus and primary controls." : "Enable Custom accent to change this colour."}, swui::toggle(fl("Compact layout", "appearance.compact"), p.compact, "Reduce spacing and control heights."), swui::range(fl("UI scale (%)", "appearance.ui-scale"), p.scale, .85, 1.5, 100, "%.0f", "Adjust the size of text and controls independently of Windows display scaling.")});
        swui::row({swui::button(tl("Restore defaults", "appearance.restore"), [&] { p = swtheme::Preferences{}; }, true, nullptr, "Restore ShaderWall's default appearance."), swui::button(tl("Import theme...", "appearance.import"), [&] { action([&] {auto f=pick_theme(false);if(f)p=swtheme::load(*f); }, tr("Could not import theme.")); }, true, nullptr, "Load appearance settings from a file."), swui::button(tl("Export theme...", "appearance.export"), [&] { action([&] {auto f=pick_theme(true);if(f){for(const auto& protectedPath : {config,saverPath,appearance.path}){std::error_code ec;if(fs::equivalent(*f,protectedPath,ec)||fs::absolute(*f).lexically_normal()==fs::absolute(protectedPath).lexically_normal())throw std::runtime_error("Choose a separate export file");}swsettings::atomic_save_bytes(*f,swtheme::serialize(p));} }, tr("Could not export theme.")); }, true, nullptr, "Save the current appearance settings to a file.")});
    }
    // Page order is defined once, in build_pages(). Navigation, the scope map and
    // the export self-test resolve indices through these two helpers rather than
    // recomputing "display count + N".
    std::vector<swui::Page> build_pages() const {
        std::vector<swui::Page> pages;
        pages.reserve(displays.size() + 5);
        pages.push_back({"general", loc.tr("General")});
        pages.push_back({"library", loc.tr("Library")});
        pages.push_back({"screensaver", loc.tr("Screensaver")});
        for (size_t i = 0; i < displays.size(); ++i) {
            auto id = utf8(displays[i].id.empty() ? displays[i].name : displays[i].id);
            pages.push_back({id, i < descriptions.size() && !descriptions[i].empty() ? descriptions[i] : utf8(displays[i].name), std::to_string(displays[i].area.right - displays[i].area.left) + swutf8::bytes(u8" × ") + std::to_string(displays[i].area.bottom - displays[i].area.top) + swrefresh::suffix(displays[i].refreshHz), loc.tr("Displays"), "group-displays"});
        }
        if (appearance_enabled()) pages.push_back({"appearance", loc.tr("Appearance"), {}, loc.tr("Settings"), "group-settings"});
        pages.push_back({"diagnostics", loc.tr("Diagnostics"), {}, loc.tr("Utilities"), "group-utilities"});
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
        begin_frame_text();
        // A catalogue swap lands between frames. An open draft is untouched,
        // because language is not part of any profile document.
        if (languagePref != languageHandled) apply_language(languagePref);
        notices.select(page_scope(section));
        if (seedLibrary) {
            swscope::Notices::Guard scope(notices, swscope::Scope::Library);
            seedLibrary = false;
            libraryLoaded = true;
            action([&] {library=swlibrary::scan(library_root(), shaderCatalog, app_dir());seed_library(library);library=swlibrary::scan(library_root(), shaderCatalog, app_dir());queue_thumbnails(); });
        }
        poll_saver_preview();
        retire_hover_job();
        pump_thumbnails();
        hover.begin_frame();
        galleryCache.begin_frame();
        if (refreshRequested) {
            swscope::Notices::Guard scope(notices, swscope::Scope::Desktop);
            refreshRequested = false;
            auto old = activeDisplay;
            if (refresh()) {
                // Remap by page identity, not by "display count + N": the page
                // list owns the order, and the display pages start at
                // first_display() rather than at 1.
                section = page_index(old.c_str());
                if (page_id(section) != old) section = 0;
                const auto first = static_cast<int>(first_display(static_cast<int>(displays.size())));
                for (size_t i = 0; i < displays.size(); ++i)
                    if (utf8(displays[i].id.empty() ? displays[i].name : displays[i].id) == old) section = first + static_cast<int>(i);
                lastTab = -1;
            }
        }
        {
            swscope::Notices::Guard scope(notices, swscope::Scope::Library);
            if (refreshLibraryPending) {
                refreshLibraryPending = false;
                action([&] { refresh_library(); }, tr("Could not refresh the Library."));
            }
            // A rejected catalogue falls back to the built-in default; say so in
            // the scope that owns the bundled entries rather than only on stderr.
            if (!shaderCatalogWarning.empty() && status.empty()) {
                status = tr("The bundled wallpaper catalogue could not be read.");
                notices.active.detail = shaderCatalogWarning;
                error = true;
                shaderCatalogWarning.clear();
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
        // A rejected settings file keeps defaults and must say so. The repair
        // state that enables Apply belongs to every editable scope, not only the
        // screensaver.
        const bool repairing = (desktop && this->desktop.repair) || (saver && saverRepair) || (theme && appearance.repair);
        // Footer sentences are translated here: the scope adapter carries the
        // rule, the catalogue owner carries the wording.
        const std::string unsavedWord = loc.tr("Unsaved changes");
        const std::string restartWord = loc.tr("Unsaved changes · Restart required");
        const std::string createWord = loc.tr("Apply to create the profile.");
        const std::string repairWord = loc.tr(swscope::repair_text(scope));
        const swui::FooterWords footerWords{unsavedWord.c_str(), restartWord.c_str(), createWord.c_str(), repairWord.c_str()};
        const auto footer = swscope::footer(scope, notices.active, modified, desktop ? loaded : saver ? saverLoaded
                                                                                                      : theme,
            desktop ? loaded && !original : saver && saverLoaded && !saverOriginal, repairing, desktop && modified && !sweditor::live_compatible(base, draft), &footerWords);
        std::string summary = footer.text;
        if (summary.empty() && scope == swscope::Scope::Library) summary = std::to_string(library.size()) + (library.size() == 1 ? " wallpaper" : " wallpapers");
        if (summary.empty() && scope == swscope::Scope::Diagnostics) {
            swwin::Handle owner(OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\ShaderWall.DesktopOwner"));
            if (owner.valid()) summary = "ShaderWall running";
        }
        const auto statusColor = error ? palette.error : modified || repairing ? palette.warning
                                                                               : palette.muted;
        // A Slot callback outlives the call that creates it, so every localised
        // string it captures is owned here for the whole frame. The ### id keeps
        // each command's identity unchanged across languages.
        const std::string detailsWord = loc.label("Details", "footer.details"), revertWord = loc.label("Revert", "footer.revert"), applyWord = loc.label("Apply", "footer.apply");
        const std::string detailsHelp = loc.tr("Show additional information about this message.");
        const std::string revertHelp = loc.tr("Discard unsaved changes and restore saved settings.");
        const std::string applyHelp = desktop ? loc.tr("Save all desktop wallpaper settings, including changes made on other display pages.")
            : saver                           ? loc.tr("Save settings for the next time the screensaver starts.")
                                              : loc.tr("Save the current appearance settings.");
        std::vector<swui::Slot> actions{swui::status_slot(summary, statusColor)};
        if (!notices.active.detail.empty()) actions.push_back(swui::button(detailsWord.c_str(), [&] { detailsNotice = notices.active; ImGui::OpenPopup("Error details"); }, true, nullptr, detailsHelp.c_str()));
        if (footer.controls) {
            actions.push_back(swui::button(revertWord.c_str(), [&, scope] { discardScope = scope; ImGui::OpenPopup("Discard changes?"); }, footer.revert, nullptr, footer.revert ? revertHelp.c_str() : nullptr));
            actions.push_back(swui::button(applyWord.c_str(), [&, scope] { if (scope == swscope::Scope::Desktop) save(); else if (scope == swscope::Scope::Screensaver) save_saver(); else save_appearance(); }, footer.apply, &palette, footer.apply ? applyHelp.c_str() : nullptr));
        }
        swui::Chrome chrome;
        chrome.appName = "ShaderWall";
        chrome.version = SW_VERSION_LABEL;
        chrome.mark = reinterpret_cast<ImTextureID>(headerMark);
        chrome.icon = [](const swui::Page& page, ImVec2 pos, float size, ImU32 color) {
            if (page.groupId == "group-displays") return swui::icon::monitor(pos, size, color);
            if (page.id == "library") return swui::icon::gallery(pos, size, color);
            if (page.id == "screensaver") return swui::icon::clock(pos, size, color);
            if (page.id == "appearance") return swui::icon::sliders(pos, size, color);
            if (page.id == "diagnostics") return swui::icon::pulse(pos, size, color);
            swui::icon::list(pos, size, color);
        };
        swui::workspace(tabs, section, lastTab, chrome, [&](int tab) {
            const auto& page = tabs.at(static_cast<size_t>(tab));
            if (activeDisplay != page.id) {
                hover.clear();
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
            swui::row({swui::button(tl("Discard", "dialog.discard"), [&] {const bool ok=discardScope==swscope::Scope::Desktop?reload():discardScope==swscope::Scope::Screensaver?reload_saver():revert_appearance();if(ok)ImGui::CloseCurrentPopup(); }), swui::button(tl("Cancel", "import.dismiss"), [] { ImGui::CloseCurrentPopup(); })});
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
            if (closeError) ImGui::TextWrapped("%s", tr("Could not save all changes."));
            swui::row({swui::button(tl("Cancel", "import.dismiss"), [] { ImGui::CloseCurrentPopup(); }), swui::button(tl("Discard", "dialog.discard"), [&] {closeApproved=true;ImGui::CloseCurrentPopup(); }), swui::button(tl("Save", "dialog.save"), [&] {if(save_all_dirty()){closeApproved=true;ImGui::CloseCurrentPopup();}else closeError=true; }, true, &palette)});
            ImGui::EndPopup();
        }
        ImGui::End();
        hover.end_frame();
    }
};
// Private directory and app-owned WARP surface; no user library access.
void session_log_self_test() {
    auto root = fs::temp_directory_path() / fs::path(swutf8::widen("ShaderWall-log-" + swlibrary::new_id()));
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
    auto root = fs::temp_directory_path() / fs::path(swutf8::widen("ShaderWall-library-" + swlibrary::new_id()));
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
        if (!a.renderer->set_exposure(-1) || !a.renderer->needs_frame() || a.renderer->ps.Get() != shader) throw std::runtime_error("Exposure edit did not rearm static shader");
        const auto dim = draw(a);
        if (std::abs(int(dim[0]) - 44) > 1 || std::abs(int(dim[1]) - 44) > 1 || std::abs(int(dim[2]) - 188) > 1 || dim[3] != 255 || draw(b) != base) throw std::runtime_error("Exposure is not linear-light or leaked between outputs");
        if (a.renderer->set_exposure(-1) || a.renderer->needs_frame() || !a.renderer->set_exposure(0) || draw(a) != base) throw std::runtime_error("Exposure reset or static latch mismatch");
        auto settings = swsettings::Settings{};
        settings.exposureEV = -1.25;
        if (swsettings::parse(swsettings::serialize(settings)).exposureEV != settings.exposureEV || swsettings::same(settings, swsettings::Settings{})) throw std::runtime_error("Exposure settings roundtrip failed");
        auto profile = swmulti::migrate(settings);
        profile.outputs.front().settings.exposureEV = .5;
        const auto restored = swmulti::parse(swmulti::serialize(profile));
        if (restored.defaults.exposureEV != -1.25 || restored.outputs.front().settings.exposureEV != .5) throw std::runtime_error("Per-monitor exposure roundtrip failed");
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
    static constexpr UINT_PTR resizeTimer = 1;
    bool sizing = false, inFrame = false;
    std::exception_ptr resizeError;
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
        if (inFrame) return;
        struct FrameGuard {
            bool& active;
            explicit FrameGuard(bool& flag) : active(flag) { active = true; }
            ~FrameGuard() { active = false; }
        } guard(inFrame);
        if (resizeW && resizeH) {
            const UINT width = std::exchange(resizeW, 0), height = std::exchange(resizeH, 0);
            ctx->OMSetRenderTargets(0, nullptr, nullptr);
            rt.Reset();
            require(swap->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0), "Settings resize");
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
            // The custom-painted toggle and primary button are gone, so this probe
            // drives their portable replacements, including the disabled state.
            bool enabled = true;
            swui::form("##validation-toggle", {swui::toggle("Adaptive performance", enabled)});
            ImGui::BeginDisabled();
            swui::form("##validation-toggle-disabled", {swui::toggle("Disabled option", enabled)});
            ImGui::EndDisabled();
            const auto validationPalette = appearance.colors();
            swui::row({swui::button("Apply", [] {}, true, &validationPalette)});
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
                const auto cardViews = swgallery::views_of(cards);
                (void)swgallery::grid_view(cardViews, {0, 1}, 0, appearance.colors(), [&](const auto& item, ImVec2, ImVec2) {
                    const auto* entry = swgallery::entry_for(cards, item);
                    return entry ? swgallery::lookup(testGallery, dev.Get(), *entry) : swgallery::Image{ImTextureID_Invalid, true};
                });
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
    if (m == sweditor::settings_activate) {
        if (gui && gui->editor && !gui->testing) {
            if (a) gui->editor->section = gui->editor->page_index("screensaver");
            if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
            const HWND popup = GetLastActivePopup(w);
            const HWND target = popup && IsWindowVisible(popup) ? popup : w;
            if (!SetForegroundWindow(target)) FlashWindow(w, TRUE);
        }
        return 0;
    }
    if (gui && gui->imgui && ImGui_ImplWin32_WndProcHandler(w, m, a, b)) return TRUE;
    switch (m) {
    case WM_ENTERSIZEMOVE:
        if (gui && gui->editor && !gui->testing && !gui->inFrame) {
            gui->sizing = SetTimer(w, Gui::resizeTimer, 16, nullptr) != 0;
        }
        return 0;
    case WM_EXITSIZEMOVE:
        if (gui && gui->sizing) {
            KillTimer(w, Gui::resizeTimer);
            gui->sizing = false;
        }
        return 0;
    case WM_TIMER:
        if (a == Gui::resizeTimer && gui && gui->sizing) {
            // The system move/size loop blocks our outer pump. Native file
            // dialogs can dispatch nested messages, so never enter an active frame.
            if (!gui->inFrame && !gui->closeRequested && !gui->resizeError && gui->resizeW && gui->resizeH && !IsIconic(w)) {
                try {
                    gui->frame(false);
                } catch (...) {
                    gui->resizeError = std::current_exception();
                    KillTimer(w, Gui::resizeTimer);
                    gui->sizing = false;
                }
            }
            return 0;
        }
        break;
    case WM_SIZE:
        if (gui && a != SIZE_MINIMIZED) {
            gui->resizeW = LOWORD(b);
            gui->resizeH = HIWORD(b);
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
    std::unique_ptr<sweditor::SettingsLease> settingsLease;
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
        if (!test) {
            settingsLease = std::make_unique<sweditor::SettingsLease>(config);
            if (!settingsLease->acquire(config, openSaver)) {
                CoUninitialize();
                return 0;
            }
        }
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
            // A fixed name keeps the export reproducible: the General page prints
            // this path. A plain self-test takes a process-unique name instead, so
            // two concurrent runs cannot share a probe; both drop it on the way out.
            auto probe = exportDir.empty() ? fs::temp_directory_path() / (L"ShaderWall-event-selftest-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".toml")
                                           : fs::temp_directory_path() / L"ShaderWall-event-selftest.toml";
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
                    // A profile that fails to parse keeps usable defaults and must
                    // report why. action() clears the notice detail of a successful
                    // call, so the repair reason has to survive the load. Self-test
                    // mode has no profile file, so this writes one and removes it
                    // again afterwards.
                    {
                        const auto valid = swmulti::serialize(fixture.draft);
                        auto write = [&](const std::string& text) {
                            std::ofstream out(probe, std::ios::binary | std::ios::trunc);
                            out << text;
                        };
                        write(valid);
                        fixture.reload();
                        if (fixture.desktop.repair) throw std::runtime_error("A valid profile was flagged for repair");
                        write("not a profile");
                        fixture.reload();
                        if (!fixture.desktop.repair || fixture.notices.active.detail.empty()) throw std::runtime_error("Rejected profile did not report a repair reason");
                        write(valid);
                        fixture.reload();
                        if (fixture.desktop.repair) throw std::runtime_error("Restored profile still flagged repair");
                        std::error_code ec;
                        fs::remove(probe, ec);
                        fixture.reload();
                    }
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
                    // Language lives in its own document, so switching it must leave an
                    // open profile draft exactly as it was and persist the choice where a
                    // profile never reaches.
                    {
                        const auto priorLanguagePref = fixture.languagePref;
                        const auto priorHandled = fixture.languageHandled;
                        const auto priorLanguagePath = fixture.languagePath;
                        struct LanguageRestore {
                            Editor& target;
                            std::string pref, handled;
                            fs::path path;
                            ~LanguageRestore() {
                                target.languagePref = pref;
                                target.languageHandled = handled;
                                target.languagePath = path;
                            }
                        } restoreLanguage{fixture, priorLanguagePref, priorHandled, priorLanguagePath};
                        fixture.languagePath = fs::path(probe.wstring() + L".language.toml");
                        decltype(cleanup) cleanLanguage{fixture.languagePath};
                        const auto draftBefore = swmulti::serialize(fixture.draft);
                        const bool dirtyBefore = fixture.dirty();
                        if (!fixture.apply_language(swlang::source_tag)) throw std::runtime_error("Selecting the source language failed");
                        if (swmulti::serialize(fixture.draft) != draftBefore || fixture.dirty() != dirtyBefore) throw std::runtime_error("Changing language disturbed the open draft");
                        if (!swfile::regular_file(fixture.languagePath) || swlang::load(fixture.languagePath).language != swlang::source_tag) throw std::runtime_error("Language preference was not persisted");
                        if (!fixture.loc.english() || fixture.loc.tr("Apply") != "Apply") throw std::runtime_error("Source language did not fall back to the built-in strings");
                    }
                    // Appearance is not copyable: it holds references into its
                    // document, so the guard puts back the four fields this block
                    // edits when it leaves scope. The block is closed before the
                    // assertions below so they judge the restored state.
                    {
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
                    // The restore guard must leave the fixture's own appearance
                    // untouched: the reference members make the type non-copyable,
                    // so the guard is the only thing putting the fields back.
                    if (!swtheme::same(fixture.appearance.prefs, fixture.appearance.saved))
                        throw std::runtime_error("Appearance restore left the draft diverged from the saved state");
                    if (fixture.appearance_dirty())
                        throw std::runtime_error("Appearance restore left the preferences dirty");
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
                    if (!fixture.select_wallpaper(selected, entry) || selected.shader != swutf8::path(shader) || fixture.section != 2 || !swmulti::same(fixture.draft, before) || !swsaver::same(fixture.saverDraft, beforeSaver)) throw std::runtime_error("Local wallpaper selection changed navigation or another profile");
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
                    if (!fixture.select_wallpaper(saverSelection, other, true) || !saverSelection.parameters.empty() || saverSelection.shader != swutf8::path(otherShader)) throw std::runtime_error("Changed shader retained old parameters");
                    const swlibrary::Entry missing{shader.parent_path(), shader.parent_path() / L"missing-ui-fixture.hlsl", "Missing", false};
                    const auto unchanged = saverSelection;
                    if (fixture.select_wallpaper(saverSelection, missing, true) || !swsettings::same(saverSelection, unchanged)) throw std::runtime_error("Invalid selection modified settings");
                    fixture.draft = before;
                    fixture.saverDraft = beforeSaver;
                    fixture.section = 0;
                    fixture.error = false;
                    fixture.status = fixture.tr("Profile loaded.");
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
                    // A fixed topology: the export must not depend on the host's
                    // monitors, or page names, sizes and HDR captions would differ
                    // per machine. The ids match the fixture profile's devices, so
                    // both outputs stay assigned.
                    fixture.displays = {{{0, 0, 2560, 1440}, {0, 0, 2560, 1400}, L"\\\\?\\DISPLAY#DELD1B9", L"\\\\?\\DISPLAY#DELD1B9#5&11551abe&0&UID4352#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}", true, 60.},
                        {{2560, 0, 4480, 1080}, {2560, 0, 4480, 1080}, L"\\\\?\\DISPLAY#EVE0001", L"\\\\?\\DISPLAY#EVE0001#5&11551abe&0&UID4357#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}", false, 60.}};
                    fixture.descriptions = {"Dell S3225QC", "Spectrum One"};
                    fixture.hdrStates = {0, 0};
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
            // setup() stores the parse failure on the document; the notice detail is
            // how the Appearance page reports the reason.
            if (state.appearance.repair) {
                swscope::Notices::Guard scope(model.notices, swscope::Scope::Appearance);
                model.notices.active.detail = state.appearance.warning;
            }
            state.editor = &model;
            const auto tag = sweditor::settings_tag(config);
            if (!SetPropW(hwnd, tag.c_str(), reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(1)))) throw std::runtime_error("Cannot register settings window identity");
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
                if (state.resizeError) std::rethrow_exception(state.resizeError);
                if (!state.close) state.process_close();
                if (state.close) break;
                if (!IsIconic(hwnd))
                    state.frame(false);
                else {
                    model.clear_preview();
                    model.galleryCache.clear();
                }
                DWORD delay = IsIconic(hwnd) ? 500 : (activity || model.hover.target() ? 16 : 100);
                if (MsgWaitForMultipleObjectsEx(0, nullptr, delay, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) throw std::runtime_error("Settings message wait failed");
            }
            RemovePropW(hwnd, tag.c_str());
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
