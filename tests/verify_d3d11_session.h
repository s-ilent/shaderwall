#pragma once
// Optional shared WARP ABI verification session; production code is untouched.
// Cases retain all their own graph state, shaders, targets and readback checks.
#include <d3d11.h>
#include <wrl/client.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
namespace swverify {
class D3D11Session {
    using Device = Microsoft::WRL::ComPtr<ID3D11Device>;
    using Context = Microsoft::WRL::ComPtr<ID3D11DeviceContext>;
    Device device_;
    Context context_;
    bool active_ = false, acquired_ = false;
    unsigned devices_ = 0, cases_ = 0;
    static void require(HRESULT hr, const char* message) {
        if (FAILED(hr)) throw std::runtime_error(message);
    }
public:
    D3D11Session() = default;
    D3D11Session(const D3D11Session&) = delete;
    D3D11Session& operator=(const D3D11Session&) = delete;
    ~D3D11Session() { if (context_) { context_->ClearState(); context_->Flush(); } }
    void begin_case() {
        if (active_) throw std::logic_error("ABI case already active");
        active_ = true;
        acquired_ = false;
    }
    // Every audited case uses these exact creation flags and WARP. Hardware
    // timing and debug-layer variations deliberately do not use this session.
    void acquire(Device& device, Context& context) {
        if (!active_ || acquired_ || device || context) throw std::logic_error("Invalid shared WARP acquire");
        if (!device_) {
            const auto start = std::chrono::steady_clock::now();
            require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                D3D11_SDK_VERSION, &device_, nullptr, &context_), "Shared ABI WARP device");
            ++devices_;
            std::cout << "ABI DEVICE ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count() << '\n';
        }
        require(device_->GetDeviceRemovedReason(), "Shared ABI device removed before case");
        context_->ClearState();
        acquired_ = true;
        device = device_;
        context = context_;
    }
    // Invoke only after the case returned, so its local COM resources have
    // been released. Clear the entire immediate context, not just PS bindings.
    void end_case() {
        if (!active_ || !acquired_) throw std::logic_error("ABI case did not acquire its session");
        context_->ClearState();
        context_->Flush();
        require(device_->GetDeviceRemovedReason(), "Shared ABI device removed after case");
        active_ = false;
        ++cases_;
    }
    unsigned devices() const { return devices_; }
    unsigned cases() const { return cases_; }
};
} // namespace swverify
