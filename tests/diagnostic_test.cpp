#include "diagnostic_model.h"
#include <cassert>
#include <iostream>
#include <limits>
int main(){using namespace swdiag;unsigned n=0;auto check=[&](bool b){++n;assert(b);};
Lease l;check(!l.active(10));l.renew(10);check(l.active(10));check(l.active(3509));check(!l.active(3510));check(!l.active(9));l.renew(4000);check(l.active(5000));
Aggregate a;check(a.mean()==-1&&a.peak()==-1);a.add(0);a.add(2);a.add(4);a.add(-1);a.add(std::numeric_limits<double>::quiet_NaN());check(a.count==3&&a.mean()==2&&a.peak()==4);a.clear();check(a.count==0&&a.mean()==-1);
Frame f;f.pid=123;f.session=456;f.tick=1000;f.count=2;f.rows[0].slot=0;f.rows[1].slot=1;check(valid(f));History h;check(h.ingest(f));check(!h.ingest(f));check(h.series[0].size()==1&&h.series[1].size()==1);
for(unsigned i=0;i<300;++i){f.tick+=1000;f.rows[0].fps=20;check(h.ingest(f));check(h.series[0].size()<=120);check(h.last-h.series[0].front().tick<=historyMs);}check(h.series[0].size()==120);auto old=f;--old.tick;check(!h.ingest(old));f.tick+=4000;check(h.ingest(f));check(!contiguous(f.tick-4000,f.tick));check(contiguous(f.tick-2500,f.tick));check(!contiguous(f.tick,f.tick));
f.session++;f.tick=1000;check(h.ingest(f));check(h.series[0].size()==1);f.pid++;check(h.ingest(f));check(h.series[1].size()==1);
auto bad=f;bad.count=17;check(!valid(bad));bad=f;bad.rows[1].slot=0;check(!valid(bad));bad=f;bad.rows[1].slot=16;check(!valid(bad));bad=f;bad.rows[0].state=static_cast<State>(99);check(!valid(bad));bad=f;std::memset(bad.rows[0].label,'a',sizeof bad.rows[0].label);check(!valid(bad));bad=f;bad.rows[0].gpuMean=0;check(!valid(bad));bad.rows[0].gpuSamples=1;bad.rows[0].gpuMax=0;check(valid(bad));bad.rows[0].gpuMean=1;check(!valid(bad));bad=f;bad.rows[0].fps=std::numeric_limits<double>::infinity();check(!valid(bad));bad=f;bad.rows[0].intervalMean=-2;check(!valid(bad));bad=f;bad.collecting=2;check(!valid(bad));bad=f;bad.pid=0;check(!valid(bad));bad=f;bad.session=0;check(!valid(bad));bad=f;bad.tick=0;check(!valid(bad));
f.count=1;f.tick+=historyMs+1000;check(h.ingest(f));check(h.series[1].empty());check(h.series[0].size()==1);h.clear();check(h.last==0&&h.series[0].empty());std::cout<<"PASS: "<<n<<" diagnostic policy assertions\n";}
