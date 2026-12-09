#include "verify_readback_batch.h"
#include <array>
#include <iostream>
#include <vector>
#include <tuple>
using namespace swverify;
void expect(bool ok) { if (!ok) throw std::runtime_error("batch invariant failed"); }
using Result = std::tuple<size_t, unsigned, unsigned>;
struct Mock {
    struct Lane { size_t job = 0; unsigned frame = 0, feedback = 0; uint64_t fence = 0; bool pending = false; };
    std::array<Lane, 4> lanes{};
    uint64_t issued = 0, complete = 0;
    std::vector<Result> results;
    size_t loads = 0, reads = 0, waits = 0;
    bool failWait = false, failRead = false, badFence = false;
    BatchCounts run(size_t n, size_t width, unsigned frames) {
        return readback_batches(n, width, frames,
            [&](size_t l, size_t j) { auto& a=lanes.at(l); expect(!a.pending); a={j}; ++loads; },
            [&](size_t l, size_t j, unsigned f) { auto& a=lanes.at(l); expect(!a.pending && a.job==j && a.frame==f); a.pending=true; a.feedback+=unsigned(j+1); a.fence=++issued; return badFence?uint64_t(0):a.fence; },
            [&](uint64_t fence) { expect(fence==issued); ++waits; if(failWait) throw std::runtime_error("wait failure"); complete=fence; },
            [&](size_t l, size_t j, unsigned f) { auto& a=lanes.at(l); expect(a.pending && a.fence<=complete && a.job==j && a.frame==f); if(failRead) throw std::runtime_error("read failure"); results.emplace_back(j,f,a.feedback); a.pending=false; ++a.frame; ++reads; });
    }
};
int main() {
    try {
        for (size_t n : {size_t(0),size_t(1),size_t(3),size_t(4),size_t(5),size_t(45)}) {
            Mock serial; auto s=serial.run(n,1,2);
            for(size_t w=1;w<=4;++w) {
                Mock batch; auto b=batch.run(n,w,2);
                expect(b.submissions==n*2 && b.reads==n*2 && b.waits==((n+w-1)/w)*2 && batch.loads==n);
                auto ref=serial.results; std::sort(ref.begin(),ref.end()); std::sort(batch.results.begin(),batch.results.end()); expect(ref==batch.results);
            }
            expect(s.waits==n*2);
        }
        for(int mode=0;mode<5;++mode) {
            Mock m; m.failWait=mode==0; m.failRead=mode==1; m.badFence=mode==2;
            bool threw=false; try { m.run(5,mode==3?0:mode==4?5:2,2); } catch(const std::exception&) { threw=true; }
            expect(threw && m.reads==0);
            if(mode<=2) expect(m.loads==2); else expect(m.loads==0);
        }
        std::cout << "PASS: 24 serial/batched equivalence cases, 5 failure cases; 45 x 2 draws: 90 vs 24 waits (width 4)\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
