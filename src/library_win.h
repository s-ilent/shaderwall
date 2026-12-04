#pragma once
// Included only by the nonresident settings editor, after shader_source/renderer.
#include "library_model.h"
#include <future>
namespace swlibrary {
inline std::string new_id() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot create library ID");
    wchar_t b[40]{};
    if (!StringFromGUID2(id, b, 40)) throw std::runtime_error("Cannot format library ID");
    return fs::path(b).u8string();
}
inline std::string compiler_log(const fs::path& p) {
    try {
        std::ifstream in(p, std::ios::binary);
        std::string text(16384, '\0');
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(in.gcount()));
        for (auto& ch : text)
            if (static_cast<unsigned char>(ch) < 32 && ch != '\n' && ch != '\r' && ch != '\t') ch = '?';
        return text;
    } catch (...) {
        return {};
    }
}
inline void check_cancel(HANDLE stop) {
    if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) throw std::runtime_error("Import cancelled");
}
inline void run_compiler(const fs::path& exeDir, const fs::path& input, const fs::path& output, const fs::path& assets, bool hdr, HANDLE stop) {
    auto python = shader_source::python_exe();
    bool graph = extension(input) == ".json";
    auto script = exeDir / L"tools" / (graph ? L"pack_wallpaper.py" : L"compile_shader.py");
    if (!ordinary(script)) throw std::runtime_error("Import tools missing. Install the with-import-tools distribution and configure Python, glslang, SPIRV-Cross and FXC.");
    auto cmd = shader_source::quote(python.wstring()) + L" -E -s " + shader_source::quote(script.wstring()) + L" " + shader_source::quote(input.wstring()) + L" -o " + shader_source::quote(output.wstring()) + (hdr ? L" --hdr" : L"");
    if (graph && !assets.empty()) cmd += L" --assets " + shader_source::quote(assets.wstring());
    auto log = output.parent_path() / L"compiler.log";
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    shader_source::Handle file(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    shader_source::Handle nul(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.h == INVALID_HANDLE_VALUE || nul.h == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create import diagnostic handles");
    shader_source::Handle job(CreateJobObjectW(nullptr, nullptr));
    if (!job.h) throw std::runtime_error("Cannot create import job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &lim, sizeof lim)) throw std::runtime_error("Cannot configure import job");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = si.hStdError = file.h;
    PROCESS_INFORMATION pi{};
    check_cancel(stop);
    if (!CreateProcessW(python.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, exeDir.c_str(), &si, &pi)) throw std::runtime_error("Cannot start offline importer");
    shader_source::Handle proc(pi.hProcess), thread(pi.hThread);
    if (!AssignProcessToJobObject(job.h, proc.h) || ResumeThread(thread.h) == DWORD(-1)) {
        TerminateProcess(proc.h, 1);
        WaitForSingleObject(proc.h, 5000);
        throw std::runtime_error("Cannot start importer in cancellation job");
    }
    HANDLE waits[]{stop, proc.h};
    auto result = WaitForMultipleObjects(2, waits, FALSE, 180000);
    if (result != WAIT_OBJECT_0 + 1) {
        TerminateJobObject(job.h, 1);
        WaitForSingleObject(proc.h, 5000);
        throw std::runtime_error(result == WAIT_OBJECT_0 ? "Import cancelled" : "Offline importer timed out or wait failed");
    }
    DWORD code = 1;
    bool ok = GetExitCodeProcess(proc.h, &code) != FALSE && code == 0;
    CloseHandle(file.h);
    file.h = nullptr;
    if (!ok) throw std::runtime_error("Offline importer failed:\n" + compiler_log(log));
    std::error_code ec;
    fs::remove(log, ec);
}
inline Entry import_wallpaper(const fs::path& root, const fs::path& exeDir, const fs::path& input, const fs::path& assets, const std::string& title, bool hdr, HANDLE stop) {
    validate_title(title);
    auto ext = extension(input), outExt = output_extension(input);
    if (!assets.empty() && ext != ".json") throw std::runtime_error("Asset maps are only used for Shadertoy JSON");
    if (!assets.empty()) (void)read(assets, maxSource);
    check_cancel(stop);
    Stage stage(root, new_id());
    auto out = stage.path / ("wallpaper" + outExt);
    auto source = read(input, ext == ".swp" ? swp::MaxPackage : maxSource);
    if (ext == ".json" || ext == ".glsl") {
        auto snapshot = stage.path / ("input" + ext);
        write(snapshot, source);
        run_compiler(exeDir, snapshot, out, assets, hdr, stop);
        fs::remove(snapshot);
    } else {
        write(out, source);
        if (ext == ".hlsl") {
            auto wrapped = swnative::wrap(source, hdr);
            Microsoft::WRL::ComPtr<ID3DBlob> blob, errors;
            HRESULT hr = D3DCompile(wrapped.data(), wrapped.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
            if (FAILED(hr)) throw std::runtime_error("HLSL compilation failed:\n" + (errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), std::min<size_t>(errors->GetBufferSize(), 16384)) : std::string{}));
        }
    }
    validate_payload(out, hdr);
    if (outExt == ".dxbc") (void)shader_source::uses_date(read(out, maxSource));
    check_cancel(stop);
    return stage.commit(title, hdr);
}
struct ImportJob {
    shader_source::Handle stop;
    std::future<Entry> future;
    ImportJob() : stop(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
        if (!stop.h) throw std::runtime_error("Cannot create import cancellation event");
    }
    ~ImportJob() {
        SetEvent(stop.h);
        if (future.valid()) future.wait();
    }
    bool active() const { return future.valid(); }
    void cancel() { SetEvent(stop.h); }
    void start(fs::path root, fs::path dir, fs::path input, fs::path assets, std::string title, bool hdr) {
        if (active()) throw std::runtime_error("Import already running");
        ResetEvent(stop.h);
        auto event = stop.h;
        future = std::async(std::launch::async, [root, dir, input, assets, title, hdr, event] { return import_wallpaper(root, dir, input, assets, title, hdr, event); });
    }
    std::optional<Entry> poll() {
        if (!active() || future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return std::nullopt;
        return future.get();
    }
};
inline std::string capture(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* image) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Resource> resource;
    image->GetResource(&resource);
    ComPtr<ID3D11Texture2D> tex, stage;
    check(resource.As(&tex), "Thumbnail texture");
    D3D11_TEXTURE2D_DESC d{};
    tex->GetDesc(&d);
    if (d.Width != thumbWidth || d.Height != thumbHeight || d.Format != DXGI_FORMAT_R8G8B8A8_UNORM || d.ArraySize != 1 || d.MipLevels != 1 || d.SampleDesc.Count != 1) throw std::runtime_error("Invalid preview format for thumbnail");
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    check(dev->CreateTexture2D(&d, nullptr, &stage), "Thumbnail staging");
    ctx->CopyResource(stage.Get(), tex.Get());
    std::string pixels(thumbBytes, '\0');
    D3D11_MAPPED_SUBRESOURCE m{};
    check(ctx->Map(stage.Get(), 0, D3D11_MAP_READ, 0, &m), "Thumbnail readback");
    for (size_t y = 0; y < thumbHeight; ++y) std::memcpy(pixels.data() + y * thumbWidth * 4, static_cast<const char*>(m.pData) + y * m.RowPitch, thumbWidth * 4);
    ctx->Unmap(stage.Get(), 0);
    return pixels;
}
inline Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> load_thumbnail(ID3D11Device* dev, const fs::path& folder) {
    auto pixels = thumbnail(folder);
    D3D11_TEXTURE2D_DESC d{};
    d.Width = static_cast<UINT>(thumbWidth);
    d.Height = static_cast<UINT>(thumbHeight);
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial{pixels.data(), static_cast<UINT>(thumbWidth * 4), 0};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    check(dev->CreateTexture2D(&d, &initial, &texture), "Thumbnail upload");
    check(dev->CreateShaderResourceView(texture.Get(), nullptr, &view), "Thumbnail SRV");
    return view;
}
}
