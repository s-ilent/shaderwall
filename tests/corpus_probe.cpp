// Validate compiled bytecode creation on WARP; no window, no Draw, no desktop capture.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::cerr << "Supply one or more compiled DXBC paths\n";
        return 2;
    }
    ComPtr<ID3D11Device> dev;
    auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, nullptr);
    if (FAILED(hr)) {
        std::cerr << "WARP device creation failed\n";
        return 1;
    }
    for (int i = 1; i < argc; ++i) {
        std::filesystem::path p(argv[i]);
        std::error_code ec;
        auto size = std::filesystem::file_size(p, ec);
        if (ec || size < 32 || size > 8 * 1024 * 1024) {
            std::wcerr << L"Invalid bytecode size: " << p.wstring() << L'\n';
            return 1;
        }
        std::vector<char> bytes(static_cast<size_t>(size));
        std::ifstream in(p, std::ios::binary);
        if (!in.read(bytes.data(), static_cast<std::streamsize>(size))) {
            std::wcerr << L"Read failed: " << p.wstring() << L'\n';
            return 1;
        }
        ComPtr<ID3D11PixelShader> ps;
        hr = dev->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &ps);
        if (FAILED(hr)) {
            std::wcerr << L"CreatePixelShader failed: " << p.wstring() << L" HRESULT 0x" << std::hex << static_cast<unsigned long>(hr) << L'\n';
            return 1;
        }
        std::wcout << L"PASS create: " << p.wstring() << L'\n';
    }
    return 0;
}
