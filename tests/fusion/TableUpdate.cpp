#include "graphics/host_gpu/renderer/cache/tableUpdate.h"
#include <array>
#include <vector>
#include <cassert>
#include <cstdio>
#include <random>
namespace T=Libs::Graphics::TableUpdate;
int main(){
 struct Slot {uint64_t tick;size_t size;};
 std::array<Slot,4> pool{{{7,19},{6,10},{5,19},{0,0}}};
 assert(T::Acquire(pool,19,8,[](auto t){return t<=5;})==2);
 assert(T::Acquire(pool,19,8,[](auto t){return t<=4;})==3);
 pool[3].tick=8;
 assert(T::Acquire(pool,19,8,[](auto t){return t<=4;})==-1);
 assert(T::Acquire(pool,19,8,[](auto t){return t<=7;})==0);
 std::mt19937 r(1212);
 for(size_t n:{1,4095,4096,4097,744812,744860,1048576}){
   std::vector<uint8_t> words(n,12),shadow(n,3),dest(n+2,27);
   assert(T::Apply(words,shadow,dest.data()+1,false)==n);
   assert(!T::Apply(words,shadow,dest.data()+1,true));
   for(int i=0;i<256;i++){
     for(int j=0;j<i%13;j++)words[r()%n]=uint8_t(r());
     auto b=T::Apply(words,shadow,dest.data()+1,true);
     assert(b<=n && words==shadow && !std::memcmp(words.data(),dest.data()+1,n));
     assert(dest.front()==27 && dest.back()==27);
   }
 }
 puts("1792 incremental writes matched full copies. Busy slots and edge guards passed.");
}
