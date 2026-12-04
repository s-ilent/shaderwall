#pragma once
#include <array>
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>
#include "metrics.h"
struct GpuTiming {
    using Query = Microsoft::WRL::ComPtr<ID3D11Query>;
    struct Slot {
        Query disjoint, begin, end;
        std::array<Query, 5> passBegin{}, passEnd{};
        bool pending = false;
        uint64_t frame = 0;
        int phase = -1;
    };
    std::array<Slot, 16> slots{};
    std::array<bool, 5> passes{};
    bool valid = true;
    unsigned skipped = 0, rejected = 0;
    explicit GpuTiming(ID3D11Device* d, std::array<bool, 5> ids = {}) : passes(ids) {
        valid = allocate(d);
        if (!valid) slots = {}; // Do not retain a partially allocated, unusable ring.
    }

  private:
    bool allocate(ID3D11Device* d) {
        for (auto& s : slots) {
            D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
            if (FAILED(d->CreateQuery(&q, &s.disjoint))) return false;
            q.Query = D3D11_QUERY_TIMESTAMP;
            if (FAILED(d->CreateQuery(&q, &s.begin)) || FAILED(d->CreateQuery(&q, &s.end))) return false;
            for (unsigned i = 0; i < passes.size(); ++i)
                if (passes[i] && (FAILED(d->CreateQuery(&q, &s.passBegin[i])) || FAILED(d->CreateQuery(&q, &s.passEnd[i])))) return false;
        }
        return true;
    }

  public:
    Slot* start(ID3D11DeviceContext* c, uint64_t frame, int phase) {
        if (!valid) return nullptr;
        for (auto& s : slots)
            if (!s.pending) {
                s.pending = true;
                s.frame = frame;
                s.phase = phase;
                c->Begin(s.disjoint.Get());
                c->End(s.begin.Get());
                return &s;
            }
        ++skipped;
        return nullptr;
    }
    void pass_start(ID3D11DeviceContext* c, Slot* s, unsigned id) {
        if (s && passes[id]) c->End(s->passBegin[id].Get());
    }
    void pass_end(ID3D11DeviceContext* c, Slot* s, unsigned id) {
        if (s && passes[id]) c->End(s->passEnd[id].Get());
    }
    void end(ID3D11DeviceContext* c, Slot* s) {
        if (s) {
            c->End(s->end.Get());
            c->End(s->disjoint.Get());
        }
    }
    template <class F, class P>
    void poll(ID3D11DeviceContext* c, F f, P perPass) {
        if (!valid) return;
        for (auto& s : slots)
            if (s.pending) {
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};
                UINT64 a = 0, b = 0;
                std::array<UINT64, 5> pa{}, pb{};
                bool failed = false, waiting = false;
                auto read = [&](ID3D11Query* q, void* p, UINT n) {
                    HRESULT hr = c->GetData(q, p, n, D3D11_ASYNC_GETDATA_DONOTFLUSH);
                    failed |= FAILED(hr);
                    waiting |= hr != S_OK;
                };
                read(s.disjoint.Get(), &d, sizeof d);
                read(s.begin.Get(), &a, sizeof a);
                read(s.end.Get(), &b, sizeof b);
                for (unsigned i = 0; i < 5; ++i)
                    if (passes[i]) {
                        read(s.passBegin[i].Get(), &pa[i], sizeof(UINT64));
                        read(s.passEnd[i].Get(), &pb[i], sizeof(UINT64));
                    }
                if (failed) {
                    ++rejected;
                    s.pending = false;
                    continue;
                }
                if (waiting) continue;
                s.pending = false;
                bool bad = d.Disjoint || !d.Frequency || b < a;
                for (unsigned i = 0; i < 5; ++i)
                    if (passes[i] && (pa[i] < a || pb[i] > b || pb[i] < pa[i])) bad = true;
                if (bad) {
                    ++rejected;
                    continue;
                }
                auto ms = [&](UINT64 lo, UINT64 hi) { return 1000. * double(hi - lo) / double(d.Frequency); };
                f(s.phase, s.frame, ms(a, b));
                for (unsigned i = 0; i < 5; ++i)
                    if (passes[i]) perPass(s.phase, s.frame, i, ms(pa[i], pb[i]));
            }
    }
    template <class F>
    void poll(ID3D11DeviceContext* c, F f) {
        poll(c, f, [](int, uint64_t, unsigned, double) {});
    }
    unsigned pending() const {
        unsigned n = 0;
        for (const auto& s : slots) n += s.pending;
        return n;
    }
};
