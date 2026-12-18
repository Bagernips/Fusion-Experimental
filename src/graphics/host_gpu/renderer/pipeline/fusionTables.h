#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>
#include <cstring>
#include <algorithm>
namespace Libs::Graphics {
// The key is a cheap rejection filter only. Accept exclusively on a full byte
// comparison. Entries retained by BufferCache must stay immutable until teardown.
class FusionTables {
public:
    using Words=std::vector<uint32_t>;
    using Owner=std::shared_ptr<const Words>;
    struct Counters {
        uint64_t requests{}, bytes{}, hits{}, saved{}, compared{}, promotions{}, held{}, prefix{}, tail{}, misses{};
    } stats;
    static constexpr size_t Limit=32*1024*1024;
    static constexpr size_t Minimum=8192;
    static size_t Fingerprint(std::span<const uint32_t> words) {
        size_t f=words.size();
        for(size_t i=0;i<=16;i++) f=(f^words[((words.size()-1)*i)/16])*1099511628211ull;
        return f;
    }
    Owner Lookup(std::span<const uint32_t> words, bool diagnose=false) {
        const auto bytes=words.size_bytes();
        if(bytes<Minimum || bytes>Limit/2)return {};
        ++stats.requests;stats.bytes+=bytes;
        const auto key=Fingerprint(words);
        auto& e=entries[(key^(key>>32)^(key>>16))%entries.size()];
        if(e.words && e.words->size()==words.size()){
            if(e.key==key){
                stats.compared+=bytes;
                if(std::memcmp(e.words->data(),words.data(),bytes)==0){
                    if(!e.live){
                        if(stats.held+bytes>Limit)return {};
                        stats.held+=bytes;pending-=bytes;e.live=true;++stats.promotions;
                    }else{++stats.hits;stats.saved+=bytes;}
                    return e.words;
                }
            }
            if(diagnose) {
                ++stats.misses;
                if(!std::memcmp(e.words->data(),words.data(),bytes/2))++stats.prefix;
                if(!std::memcmp(e.words->data()+words.size()/2,words.data()+words.size()/2,bytes/2))++stats.tail;
            }
        }
        if(e.live || stats.held+bytes>Limit)return {};
        if(e.words){pending-=e.words->size()*4;e.words.reset();}
        if(pending+bytes>Limit){
            for(auto& slot:entries)if(!slot.live)slot.words.reset();
            pending=0;
        }
        e.key=key;
        e.words=std::make_shared<const Words>(words.begin(),words.end());
        pending+=bytes;
        return {};
    }
private:
    struct Entry{Owner words;size_t key{};bool live{};};
    std::array<Entry,257> entries{};
    size_t pending{};
};
}
