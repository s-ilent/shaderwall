#pragma once
// Included only by the nonresident settings editor, after shader_source/renderer.
#include "library_model.h"
#include "utf8_path.h"
#include "shader_compiler.h"
#include <future>
namespace swlibrary {
inline std::string new_id() {
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot create library ID");
    wchar_t b[40]{};
    if (!StringFromGUID2(id, b, 40)) throw std::runtime_error("Cannot format library ID");
    return swutf8::path(fs::path(b));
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
// The SWP8 header carries the shader-input metadata wire. It is copied out so a
// translated wallpaper keeps its parameters without keeping a compiled package.
inline std::string package_schema_wire(const fs::path& package) {
    std::ifstream in(package, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read compiled package");
    std::string header(16, '\0');
    if (!in.read(header.data(), 16)) throw std::runtime_error("Truncated shader package header");
    if (header.compare(0, 4, "SWP8") != 0) return {};
    std::string length(4, '\0');
    if (!in.read(length.data(), 4)) throw std::runtime_error("Truncated shader metadata size");
    swp::Reader reader{length};
    const auto n = reader.u32();
    if (!n || n > swparam::maxMetadataBytes) throw std::runtime_error("Invalid shader metadata size");
    std::string wire(n, '\0');
    if (!in.read(wire.data(), static_cast<std::streamsize>(n))) throw std::runtime_error("Truncated shader metadata");
    return wire;
}
inline void check_cancel(HANDLE stop) {
    if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) throw std::runtime_error("Import cancelled");
}
// One Python tool invocation for the importer: isolated, windowless, with its
// diagnostics captured to a log that is removed on success.
inline void run_tool(const fs::path& exeDir, const fs::path& script, const std::wstring& args, const fs::path& log, HANDLE stop) {
    auto python = shader_source::python_exe();
    auto cmd = shader_source::quote(python.wstring()) + L" -E -s " + shader_source::quote(script.wstring()) + L" " + args;
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    shader_source::Handle file(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    shader_source::Handle nul(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.h == INVALID_HANDLE_VALUE || nul.h == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create import diagnostic handles");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = si.hStdError = file.h;
    check_cancel(stop);
    const auto code = shader_source::run_compiler_job(python, std::move(cmd), exeDir, si, true, CREATE_NO_WINDOW, stop);
    file.reset();
    if (code != 0) throw std::runtime_error("Offline importer failed:\n" + compiler_log(log));
    std::error_code ec;
    fs::remove(log, ec);
}
inline void run_compiler(const fs::path& exeDir, const fs::path& input, const fs::path& output, const fs::path& assets, HANDLE stop) {
    auto script = exeDir / L"tools" / L"pack_wallpaper.py";
    if (!ordinary(script)) throw std::runtime_error("Import tools missing. Install the with-import-tools distribution and configure Python, glslangValidator and SPIRV-Cross; HLSL compiles through the bundled compiler.");
    auto args = shader_source::quote(input.wstring()) + L" -o " + shader_source::quote(output.wstring());
    if (!assets.empty()) args += L" --assets " + shader_source::quote(assets.wstring());
    run_tool(exeDir, script, args, output.parent_path() / L"compiler.log", stop);
}
// Translate without compiling. The package holds DXBC, which only Direct3D 11
// draws, while Direct3D 12 needs DXIL; keeping the HLSL lets either backend
// build the wallpaper later without the original download and without FXC.
inline void run_translator(const fs::path& exeDir, const fs::path& input, const fs::path& output, HANDLE stop) {
    auto script = exeDir / L"tools" / L"compile_shader.py";
    if (!ordinary(script)) throw std::runtime_error("Import tools missing. Install the with-import-tools distribution and configure Python, glslangValidator and SPIRV-Cross.");
    const auto args = shader_source::quote(input.wstring()) + L" --output " + shader_source::quote(output.wstring()) + L" --translate-only";
    run_tool(exeDir, script, args, output.parent_path() / L"translator.log", stop);
}
inline Entry import_wallpaper(const fs::path& root, const fs::path& exeDir, const fs::path& input, const fs::path& assets, const std::string& title, HANDLE stop) {
    validate_title(title);
    auto ext = extension(input), outExt = output_extension(input);
    if (!assets.empty() && ext != ".json") throw std::runtime_error("Asset maps are only used for Shadertoy JSON");
    if (!assets.empty()) (void)read(assets, maxSource);
    check_cancel(stop);
    Stage stage(root, new_id());
    auto out = stage.path / ("wallpaper" + outExt);
    auto source = read(input, maxSource);
    bool translated = false, translatedHdr = false;
    if (ext == ".json" || ext == ".glsl") {
        auto snapshot = stage.path / ("input" + ext);
        write(snapshot, source);
        // The package is built once to recover the shader-input schema and the
        // authored mode, then discarded. Shader source is authoritative: only
        // the translated HLSL and its schema are stored, never a compiled
        // binary, so either backend can build the wallpaper from it later.
        auto package = stage.path / "compiled.swp";
        run_compiler(exeDir, snapshot, package, assets, stop);
        const auto parsed = swp::parse(read(package, swp::MaxPackage));
        translatedHdr = parsed.hdr;
        write(stage.path / shader_source::schemaSidecar, package_schema_wire(package));
        auto hlsl = stage.path / "translated.hlsl";
        run_translator(exeDir, snapshot, hlsl, stop);
        write(out, std::string(shader_source::prewrappedMarker) + "\n" + read(hlsl, maxSource));
        std::error_code ec;
        fs::remove(package, ec);
        fs::remove(hlsl, ec);
        fs::remove(snapshot, ec);
        translated = true;
    } else {
        write(out, source);
        // A graph source is validated structurally here; its passes are compiled
        // by the runtime on first load, so a corrupt graph is rejected at import
        // rather than after it reaches the library.
        if (ext == ".swg") (void)swg::parse_source(source);
        if (ext == ".hlsl") {
            const auto metadata = swcolor::authored_metadata(source);
            auto wrapped = swnative::wrap(source, metadata);
            Microsoft::WRL::ComPtr<ID3DBlob> blob, errors;
            HRESULT hr = swcompile::compile_raw(wrapped.data(), wrapped.size(), swcompile::defaultProfile, blob, errors);
            if (FAILED(hr)) throw std::runtime_error("HLSL compilation failed:\n" + (errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), std::min<size_t>(errors->GetBufferSize(), 16384)) : std::string{}));
            (void)shader_source::inspect_bindings(std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize()), &metadata.schema);
        }
    }
    // Stage::commit already validates the complete payload before publication.
    bool hdr = false;
    if (translated)
        hdr = translatedHdr; // from the package that was built and then discarded
    else if (outExt == ".hlsl")
        hdr = swcolor::authored_metadata(source).description.color == swcolor::AuthoredColor::HDR_linear;
    else if (outExt == ".swg")
        hdr = swg::parse_source(source).hdr;
    check_cancel(stop);
    return stage.commit(title, hdr);
}
struct ImportJob {
    shader_source::Handle stop;
    std::future<Entry> future;
    ImportJob() : stop(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
        if (!stop.h) throw std::runtime_error("Cannot create import cancellation event");
    }
    ~ImportJob() noexcept {
        SetEvent(stop.h);
        try {
            if (future.valid()) future.wait();
        } catch (...) {
        }
    }
    bool active() const { return future.valid(); }
    void cancel() { SetEvent(stop.h); }
    void start(fs::path root, fs::path dir, fs::path input, fs::path assets, std::string title) {
        if (active()) throw std::runtime_error("Import already running");
        ResetEvent(stop.h);
        auto event = stop.h;
        future = std::async(std::launch::async, [root, dir, input, assets, title, event] { return import_wallpaper(root, dir, input, assets, title, event); });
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
