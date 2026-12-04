#pragma once
#include <array>
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>
#include "metrics.h"
struct GpuTiming {
    struct Slot {Microsoft::WRL::ComPtr<ID3D11Query> disjoint,begin,end;bool pending=false;uint64_t frame=0;int phase=-1;};
    std::array<Slot,16> slots{};bool valid=true;unsigned skipped=0,rejected=0;
    explicit GpuTiming(ID3D11Device* d){for(auto& s:slots){D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT,0};if(FAILED(d->CreateQuery(&q,&s.disjoint)))valid=false;q.Query=D3D11_QUERY_TIMESTAMP;if(FAILED(d->CreateQuery(&q,&s.begin))||FAILED(d->CreateQuery(&q,&s.end)))valid=false;}}
    Slot* start(ID3D11DeviceContext* c,uint64_t frame,int phase){if(!valid)return nullptr;for(auto& s:slots)if(!s.pending){s.pending=true;s.frame=frame;s.phase=phase;c->Begin(s.disjoint.Get());c->End(s.begin.Get());return &s;}++skipped;return nullptr;}
    void end(ID3D11DeviceContext* c,Slot* s){if(s){c->End(s->end.Get());c->End(s->disjoint.Get());}}
    template<class F> void poll(ID3D11DeviceContext* c,F f){if(!valid)return;for(auto& s:slots)if(s.pending){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{};UINT64 a=0,b=0;auto read=[&](ID3D11Query* q,void* p,UINT n){return c->GetData(q,p,n,D3D11_ASYNC_GETDATA_DONOTFLUSH);};HRESULT x=read(s.disjoint.Get(),&d,sizeof d),y=read(s.begin.Get(),&a,sizeof a),z=read(s.end.Get(),&b,sizeof b);if(FAILED(x)||FAILED(y)||FAILED(z)){++rejected;s.pending=false;continue;}if(x!=S_OK||y!=S_OK||z!=S_OK)continue;s.pending=false;if(d.Disjoint||!d.Frequency||b<a){++rejected;continue;}f(s.phase,s.frame,1000.*double(b-a)/double(d.Frequency));}}
    unsigned pending()const{unsigned n=0;for(const auto& s:slots)n+=s.pending;return n;}
};
