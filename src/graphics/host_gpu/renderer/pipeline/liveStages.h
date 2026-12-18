#pragma once
#include <condition_variable>
#include <atomic>
#include <deque>
#include <thread>
#include <mutex>
#include <xxhash.h>
#include "graphics/host_gpu/renderer/pipeline/stageStore.h"
#include "graphics/shader/recompiler/ir/Serialize.h"

namespace Libs::Graphics {
// Only consumed translations are published by the GPU thread. Workers may read. Each file belongs to
// one title, build, device profile and set of translation options. Keep the full
// input next to every payload, so a hash collision can only cause a cache miss.
class LiveStages {
    using Bytes=std::vector<uint8_t>;
    using Plan=ShaderRecompiler::IR::ResourcePlan;
    using Spec=ShaderRecompiler::IR::ResourceSpecialization;
    using Info=ShaderRecompiler::IR::CompiledShaderInfo;
    using Writer=ShaderRecompiler::IR::Writer;
    using Reader=ShaderRecompiler::IR::Reader;
    Precompile::StageStore store;
    std::mutex lock;
    std::condition_variable wake;
    struct Record {uint64_t key; Bytes bytes;};
    std::deque<Record> queue;
    size_t pending{};
    bool done{};
    std::thread worker;
    std::atomic<unsigned> plan_hits{},module_hits{},requests{},rejected{};
    std::atomic<unsigned> worker_plan_hits{},worker_module_hits{},consumed{};
    unsigned saved{},drops{};
    std::unordered_set<uint64_t> queued;
    static uint64_t Hash(const Bytes& id){return XXH3_64bits(id.data(),id.size());}
    void Write(const Bytes& id,Writer& w) {
        if(!w.ok || w.bytes.empty())return;
        const auto key=Hash(id);
        if(queued.contains(key)) return;
        std::lock_guard guard(lock);
        if(pending+w.bytes.size()>64u*1024*1024 || store.Bytes()>512u*1024*1024){++drops;return;}
        queued.insert(key);
        pending+=w.bytes.size();
        queue.push_back({key,std::move(w.bytes)});
        ++saved;
        wake.notify_one();
    }
    std::optional<Bytes> Read(const Bytes& id) {
        auto bytes=store.Find(Hash(id));
        if(!bytes)return PreparedRead(id);
        if(bytes->size()<=id.size() || !std::equal(id.begin(),id.end(),bytes->begin())){++rejected;return {};}
        return bytes;
    }
    static Bytes ModuleId(const Bytes& id,const Spec& spec,uint32_t cursor) {
        Writer w;
        w.bytes=id;
        w.bytes[0]=2;
        ShaderRecompiler::IR::IoAll(w,cursor,spec);
        if(!w.ok)return {};
        return std::move(w.bytes);
    }
public:
// Separate transient store. The native live bank remains demand-only.
// Readers are started after startup joins all preparers. No eviction while in use.
private:
    struct Prepared { Bytes zipped; size_t size; };
    std::unordered_map<uint64_t,Prepared> prepared;
    std::mutex prepare_lock;
    size_t prepare_bytes{};
    std::atomic<unsigned> prepared_hits{},cursor_hits{};
    static Prepared Pack(Bytes& bytes){
        if(bytes.empty() || bytes.size()>(64u<<20))return {};
        Bytes buf(ZSTD_compressBound(bytes.size()));
        auto n=ZSTD_compress(buf.data(),buf.size(),bytes.data(),bytes.size(),1);
        if(ZSTD_isError(n))return {};
        buf.resize(n);buf.shrink_to_fit();
        return {std::move(buf),bytes.size()};
    }
    std::optional<Bytes> PreparedRead(const Bytes& id){
        if(prepared.empty())return {};
        auto entry=prepared.find(Hash(id));
        if(entry==prepared.end())return {};
        const auto& v=entry->second;
        Bytes raw(v.size);
        if(ZSTD_decompress(raw.data(),raw.size(),v.zipped.data(),v.zipped.size())!=v.size ||
            raw.size()<=id.size() || !std::equal(id.begin(),id.end(),raw.begin()))return {};
        ++prepared_hits;
        return raw;
    }
public:
    bool Prime(const Bytes& id,const Plan& plan,const Spec& spec,uint32_t cursor,
               const std::vector<uint32_t>& words,const Info& info){
        using Push=ShaderRecompiler::IR::PushData;
        if(id.empty() || !plan.source_reads.empty() ||
            info.bindings.push_data_start_dword!=Push::StartFor(cursor,info.bindings.ShaderDataDwords()))return false;
        auto mid=ModuleId(id,spec,cursor);
        if(mid.empty())return false;
        auto planBytes=ShaderRecompiler::IR::SaveResourcePlan(plan);
        if(planBytes.empty())return false;
        Plan test;
        if(!ShaderRecompiler::IR::LoadResourcePlan(planBytes,test) || !test.source_reads.empty())return false;
        Writer p,m;p.bytes=id;p.Raw(planBytes.data(),planBytes.size());
        m.bytes=mid;ShaderRecompiler::IR::IoAll(m,words,info);
        if(!p.ok||!m.ok)return false;
        auto a=Pack(p.bytes),b=Pack(m.bytes);
        if(a.zipped.empty()||b.zipped.empty())return false;
        std::lock_guard guard(prepare_lock);
        const auto pk=Hash(id),mk=Hash(mid);
        if(pk==mk || prepared.contains(mk))return false;
        const auto cost=b.zipped.size()+(prepared.contains(pk)?0:a.zipped.size());
        if(prepare_bytes+cost>(160u<<20))return false;
        // StageStore owns the build, device and option identity and atomic index.
        // Startup workers only publish validated plans and modules. Leave space for demand.
        if(store.Bytes()<(320ull<<20)){
            store.Append(pk,p.bytes);
            store.Append(mk,m.bytes);
        }
        if(!prepared.contains(pk))prepared.emplace(pk,std::move(a));
        prepared.emplace(mk,std::move(b));prepare_bytes+=cost;
        return true;
    }
    void PreparedStats(){
        if(!prepared.empty())std::fprintf(stderr,"[early-cache] entries=%zu bytes=%zu reads=%u cursor=%u\n",
            prepared.size(),prepare_bytes,prepared_hits.load(),cursor_hits.load());
    }

    bool Open(const std::filesystem::path& path,Bytes header,bool heap) {
        header.insert(header.end(),{'l','i','v','e','1',static_cast<uint8_t>(heap)});
        for(auto* name:{"FUSION_EFFECT_SLOTS","FUSION_COMPACT_IMAGES"}){
            const auto* v=std::getenv(name); header.push_back(v && v[0]=='1');
        }
        if(!store.Open(path,header,true))return false;
        std::fprintf(stderr,"[fusion-live] records=%zu bytes=%llu\n",store.Size(),static_cast<unsigned long long>(store.Bytes()));
        worker=std::thread([this]{
            for(;;){
                std::unique_lock guard(lock);
                wake.wait(guard,[&]{return done || !queue.empty();});
                if(queue.empty())break;
                auto r=std::move(queue.front());queue.pop_front();
                pending-=r.bytes.size();
                guard.unlock();
                store.Append(r.key,r.bytes);
            }
        });
        return true;
    }
    ~LiveStages(){
        if(!worker.joinable())return;
        {std::lock_guard guard(lock);done=true;}
        wake.notify_one();
        worker.join();
        Summary();
    }
    static bool Share(){
        static const bool on=[]{
            const char* flag=std::getenv("FUSION_SHARE_STAGES");
            return flag && *flag=='1' && !flag[1];
        }();
        return on;
    }
    void Accepted(){++consumed;}
    void WorkerPlan(){++worker_plan_hits;}
    void WorkerModule(){++worker_module_hits;}
    void Summary(){
        PreparedStats();
        std::fprintf(stderr,"[fusion-shared] enabled=%d consumed=%u worker_plans=%u worker_modules=%u\n",
            int(Share()),consumed.load(),worker_plan_hits.load(),worker_module_hits.load());
        std::fprintf(stderr,"[fusion-live] requests=%u plan_hits=%u module_hits=%u queued=%u drops=%u rejected=%u records=%zu bytes=%llu\n",
          requests.load(),plan_hits.load(),module_hits.load(),saved,drops,rejected.load(),store.Size(),static_cast<unsigned long long>(store.Bytes()));
    }
    template<class Params,class Stage>
    Bytes Identity(Stage stage,const Params& p,const std::vector<uint32_t>& key) {
        ++requests;
        if(p.code.empty() || Precompile::CodeHash(p.code,p.back_code)!=p.hash)return {};
        Writer w;
        w.bytes.push_back(1);
        auto a=static_cast<uint64_t>(p.code.size()), b=static_cast<uint64_t>(p.back_code.size());
        ShaderRecompiler::IR::IoAll(w,stage,p.hash,p.user_data_count,key,a,b);
        w.Raw(p.code.data(),p.code.size()*sizeof(uint32_t));
        if(b) w.Raw(p.back_code.data(),p.back_code.size()*sizeof(uint32_t));
        if(!w.ok)return {};
        return std::move(w.bytes);
    }
    std::unique_ptr<Plan> FindPlan(const Bytes& id) {
        if(id.empty())return {};
        auto r=Read(id);
        if(!r)return {};
        auto plan=std::make_unique<Plan>();
        try {
            Common::ScopedExitThrows throws;
            if(!ShaderRecompiler::IR::LoadResourcePlan(std::span(*r).subspan(id.size()),*plan) || !plan->source_reads.empty()){++rejected;return {};}
        } catch(const Common::ExitException&){++rejected;return {};}
        ++plan_hits;
        return plan;
    }
    bool FindModule(const Bytes& id,const Spec& spec,uint32_t cursor,std::vector<uint32_t>& code,Info& info){
        if(id.empty())return false;
        auto key=ModuleId(id,spec,cursor);
        if(key.empty())return false;
        auto bytes=Read(key);
        bool canonical=false;
        if(!bytes && cursor!=ShaderRecompiler::IR::PushData::NoStart){
            // The native journal canonicalizes modules without push data.
            auto alt=ModuleId(id,spec,ShaderRecompiler::IR::PushData::NoStart);
            if(!alt.empty())bytes=Read(alt);
            canonical=bytes.has_value();
        }
        if(!bytes)return false;
        Reader r{std::span(*bytes).subspan(key.size())};
        ShaderRecompiler::IR::IoAll(r,code,info);
        auto& b=info.bindings;
        if(canonical && (!r.ok || b.UsesPushData()))return false;
        if(!r.ok || !r.bytes.empty() || code.size()<5 || code[0]!=0x07230203 ||
           b.push_data_start_dword!=ShaderRecompiler::IR::PushData::StartFor(cursor,b.ShaderDataDwords())){
            ++rejected;return false;
        }
        if(canonical)++cursor_hits;
        ++module_hits;
        return true;
    }
    void Remember(const Bytes& id,const Plan& plan,const Spec& spec,uint32_t cursor,
                  const std::vector<uint32_t>& code,const Info& info){
        if(id.empty() || code.empty() || !plan.source_reads.empty())return;
        if(!queued.contains(Hash(id))){
            try {
                Common::ScopedExitThrows throws;
                auto raw=ShaderRecompiler::IR::SaveResourcePlan(plan);
                if(raw.empty())return;
                Writer w;w.bytes=id;w.Raw(raw.data(),raw.size());Write(id,w);
            } catch(const Common::ExitException&){return;}
        }
        auto key=ModuleId(id,spec,cursor);
        if(key.empty())return;
        Writer w; w.bytes=key;
        ShaderRecompiler::IR::IoAll(w,code,info);
        Write(key,w);
    }
};
}
