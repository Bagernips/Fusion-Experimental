#include "graphics/host_gpu/renderer/pipeline/fusionTables.h"
#include <cassert>
#include <algorithm>
using T=Libs::Graphics::FusionTables;
int main(){
 T t;
 T::Words a(8192,0);
 assert(!t.Lookup(a));
 auto first=t.Lookup(a);
 assert(first && *first==a);
 assert(t.Lookup(a)==first);
 a[19]=5;
 assert(T::Fingerprint(a)==T::Fingerprint(*first));
 assert(!t.Lookup(a));
 assert((*first)[19]==0);
 a[19]=0;
 assert(t.Lookup(a)==first);
 assert(!t.Lookup({}));
 assert(!t.Lookup(std::span(a).first(200)));
 for(unsigned i=0;i<150;i++){
   T::Words x((i%8+1)*65536,i);
   t.Lookup(x);
   auto y=t.Lookup(x);
   assert(!y || *y==x);
   assert(t.stats.held<=T::Limit);
 }
 assert(t.Lookup(a)==first);
}
