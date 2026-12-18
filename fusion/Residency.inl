#pragma once
#include "Residency.h"
#include "HotPolicy.h"
#include "common/debugCounters.h"
#include <chrono>
#include <memory>
#include <deque>
#include <unordered_map>
#include <cstdio>
#include <cstring>
#include <atomic>
namespace Libs::Graphics::Residency {
constexpr unsigned Ring=32,Stride=Group+10;
constexpr U Section=Group*Witness,Proof=2*Tile;
static_assert(Section==4096);
inline U now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline U flip(){return Common::DebugCounters::Get(Common::DebugCounters::Counter::FlipsRequested);}
struct Block{
    VkBuffer buf{};VmaAllocation alloc{};VmaAllocationInfo info{};
    bool init(const GraphicContext& g,U bytes,bool mapped){
        VkBufferCreateInfo bi{};bi.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;bi.size=bytes;
        bi.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VmaAllocationCreateInfo a{};a.flags=VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT|VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        if(mapped){
            a.flags|=VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
            a.requiredFlags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            auto& m=g.physical_device_memory_properties;
            for(unsigned i=0;i<m.memoryTypeCount;++i)if(!(m.memoryTypes[i].propertyFlags&vk::MemoryPropertyFlagBits::eDeviceLocal))a.memoryTypeBits|=1u<<i;
            if(!a.memoryTypeBits)return false;
        }else a.requiredFlags=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        if(vmaCreateBuffer(g.allocator,&bi,&a,&buf,&alloc,&info)!=VK_SUCCESS)return false;
        if(!mapped)return true;
        if(!info.pMappedData)return false;
        std::memset(info.pMappedData,0x45,bytes);
        return vmaFlushAllocation(g.allocator,alloc,0,VK_WHOLE_SIZE)==VK_SUCCESS;
    }
    void release(VmaAllocator a){if(buf)vmaDestroyBuffer(a,buf,alloc);*this={};}
};
struct Resource{
    Buffer* object{};vk::Buffer buf{};VmaAllocationInfo v{};U id{},size{},guest{},addr{},last{},sample{},cursor{};
    Ledger state;
    bool compactRange{};
    U align{};unsigned types{};
    std::vector<Heat> heat;
    std::vector<VmaAllocation> parts;
    VmaAllocation remote{};
    U lastBegin{},lastBytes{};
    U costlyFrame{},costlyBegin{},costlyEnd{};
    bool medium()const{return size<128*MiB && guest!=0;}
    bool overlaps(unsigned tile)const{
        const auto base=U(tile)*Tile;
        return base+Tile<=size && base<costlyEnd && base+Tile>costlyBegin;
    }
    vk::SparseMemoryBind binding(U logical,U physical) const{
        return {logical*Tile,Tile,vk::DeviceMemory(v.deviceMemory),v.offset+physical*Tile};
    }
    bool valid()const{return object&&!object->is_deleted&&object->Handle()==buf&&object->Size()==size&&object->CpuAddress()==guest;}
};
struct Span{
    vk::Buffer buf{};U guest{},bytes{},offset{},page{},bound{},alloc{},shader{};
};
struct Record{
    Span extra[2]{};
    U image{},other{},origin{},bytes{},mip{},copies{};
    U tick{},frame{},serial{},epoch{},shader{},groups{},start{},cpu{},offset{};
    unsigned slot{},count{},n{},first{},kind{}; // dispatch, survey, migration
    unsigned ids[Group]{};
};
struct Migration{
    Resource* r{};U start{},next{},id{},epoch{},frame{},base{},cpu{},sent{},serial{};
    Choice choice{};bool verify{},canary{},single{};
};
struct Service{
    CommandScheduler* owner{};vk::Device device{};VmaAllocator allocator{};vk::QueryPool pool{};
    double period{};Block scratch,readback,ref;FILE* log{};U nextId=0,lastSweep=0,issue=0,dependencyTick=0,submitted=0;
    U probeCount=0,probeBytes=0,copyBytes=0,probeCpu=0,moveCpu=0,probeGpu=0,moveGpu=0,done=0,errors=0;
    bool recover=false,verify=false,canary=false,disabled=false,initial=false,forced=false;
    std::unordered_map<U,std::unique_ptr<Resource>> resources;
    Record records[Ring]{};unsigned front=0,tail=0;Record* current=nullptr;
    std::unique_ptr<Buffer> testBuffer;
    bool creating=false,survey=false,extended=false;
#ifdef FUSION_TEST_STIMULUS
    U exerciseSize=0,exerciseTile=0;
#endif
    U lastImage=0,lastSpan=0,scan[2]{};
    unsigned imageCount=0;
    Resource* plan=nullptr;Choice choice{};Migration pending{};
    static U key(vk::Buffer b){return U(uintptr_t(VkBuffer(b)));}
    Resource* find(vk::Buffer b){auto i=resources.find(key(b));return i==resources.end()?nullptr:i->second.get();}
    Resource* lookup(U id){for(auto& p:resources)if(p.second->id==id)return p.second.get();return nullptr;}
    char* ptr(U offset){return static_cast<char*>(readback.info.pMappedData)+offset;}
#include "HotService.inl"
    void cleanup(){
        if(hotLog){std::fprintf(hotLog,"total,%u,%u,%llu\n",limit.used,limit.live,errors);std::fclose(hotLog);hotLog=nullptr;}
        if(log){std::fprintf(log,"total,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",probeCount,probeBytes,copyBytes,probeCpu,moveCpu,probeGpu,moveGpu,done,errors);std::fclose(log);}
        if(pool)device.destroyQueryPool(pool);
        for(auto* b:{&scratch,&readback,&ref})b->release(allocator);
        log=nullptr;
    }
    Record* acquire(U t){
        if(tail-front>=Ring)return nullptr;
        auto& q=records[tail%Ring];q={};q.tick=t;q.slot=tail%Ring;q.first=q.slot*Stride;q.offset=q.slot*Section;
        ++tail;return &q;
    }
    void mark(Cmd c,Record& q){c.writeTimestamp2(vk::PipelineStageFlagBits2::eBottomOfPipe,pool,q.first+q.n++);}
    void fence(Cmd c,bool host=false){
        vk::MemoryBarrier2 b{};b.srcStageMask=vk::PipelineStageFlagBits2::eAllCommands;
        b.dstStageMask=b.srcStageMask;
        b.srcAccessMask=b.dstAccessMask=vk::AccessFlagBits2::eMemoryWrite|vk::AccessFlagBits2::eMemoryRead;
        if(host){b.dstStageMask|=vk::PipelineStageFlagBits2::eHost;b.dstAccessMask|=vk::AccessFlagBits2::eHostRead;}
        vk::DependencyInfo d{};d.memoryBarrierCount=1;d.pMemoryBarriers=&b;c.pipelineBarrier2(d);
    }
    void read(Cmd c,Record& q,Resource& r){
        if(!initial){c.fillBuffer(vk::Buffer(scratch.buf),Tile,Test,0xa295bc81u);initial=true;}
        fence(c);mark(c,q);
        auto sample=[&](vk::Buffer from,U off){
            vk::BufferCopy copy{off,0,Test};
            c.copyBuffer(from,vk::Buffer(scratch.buf),1,&copy);fence(c);mark(c,q);
        };
        sample(vk::Buffer(scratch.buf),Tile);sample(vk::Buffer(ref.buf),0);
        const unsigned num=unsigned(r.state.pages.size());
        q.count=std::min(num,Group);
        if(r.compactRange){
            q.count=0;
            for(unsigned j=0;j<num&&q.count<Group;++j){
                unsigned id=(r.cursor+j)%num;
                if(covered(q.origin,q.bytes,id))q.ids[q.count++]=id;
            }
            // One independent neighbour control for the isolated GPU test.
            if(experiment&&testBuffer.get()==r.object&&q.count<Group)q.ids[q.count++]=0;
        }
        std::array<vk::BufferCopy,Group*Samples> spots{};
        for(unsigned k=0;k<q.count;++k){
            const unsigned id=r.compactRange?q.ids[k]:unsigned((r.cursor+k)%num);q.ids[k]=id;
            U base=U(id)*Tile;
            if((r.compactRange||r.medium()) && q.origin<base+Tile && q.origin+q.bytes>base){
                const auto start=std::max(base,q.origin);
                const auto end=std::min(base+Tile,q.origin+q.bytes);
                if(end-start>=Test && !(start&3))base=start;
            }
            sample(r.buf,base);
            for(unsigned u=0;u<Samples;++u){
                const U index=k*Samples+u;
                spots[index]=vk::BufferCopy{Tile*id+u*(Tile/Samples)+256,q.offset+index*Bytes,Bytes};
            }
        }
        c.copyBuffer(r.buf,vk::Buffer(readback.buf),q.count*Samples,spots.data());fence(c,true);mark(c,q);
        r.cursor=(r.cursor+q.count)%num;r.sample=q.frame;
        for(auto& e:q.extra)if(e.buf)sample(e.buf,e.offset);
        ++probeCount;probeBytes+=(q.count+2)*Test+q.count*Witness;
    }
    void consume(Record& q){
        const auto cpuStart=now();
        uint64_t t[Stride]{};
        const bool good=device.getQueryPoolResults(pool,q.first,q.n,sizeof(t),t,sizeof(U),vk::QueryResultFlagBits::e64)==vk::Result::eSuccess;
        auto ns=[&](unsigned a,unsigned b){return good&&t[b]>=t[a]?U((t[b]-t[a])*period):0ull;};
        if(q.kind==6){
            if(good && q.n==2) std::fprintf(log,"scope,%llu,%llu,%llu,%llu,%llu,%llu,%llx,%llu,%llu,%llu\n",
                q.tick,q.frame,q.image,q.origin,q.other,q.bytes,q.shader,q.groups,q.copies,ns(0,1));
            return;
        }
        if(q.kind==3)return;
        if(q.kind==4||q.kind==5){
            if(good)std::fprintf(log,"image,%llu,%llu,%u,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n",
                q.tick,q.frame,q.kind,q.image,q.origin,q.bytes,q.other,q.mip,q.copies,ns(0,1));
            return;
        }
        if(q.kind==2){
            bool pass=good;
            if(pending.verify){
                pass&=vmaInvalidateAllocation(allocator,readback.alloc,Ring*Section,2*Proof)==VK_SUCCESS;
                if(pass)pass=std::memcmp(ptr(Ring*Section),ptr(Ring*Section+Proof),pending.single?Tile:Proof)==0;
                if(pass&&pending.canary){
                    // The isolated test dispatch fills two distinct complete tiles, including their boundary bytes.
                    for(unsigned side=0;side<(pending.single?1:2);++side){
                        const auto* data=reinterpret_cast<const uint32_t*>(ptr(Ring*Section+Proof+side*Tile));
                        for(U i=0;i<Tile/4;++i)if(data[i]!=(side?0x68718342u:0xb92ca177u)){pass=false;break;}
                    }
                }
            }
            if(!pass){++errors;disabled=true;}
            ++done;moveGpu+=ns(0,1)+ns(2,3);moveCpu+=pending.cpu;
            std::fprintf(log,"commit,%llu,%llu,%llu,%d,%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%u,%u\n",
                q.tick,q.frame,q.serial,pending.choice.a,pending.choice.b,ns(0,1),ns(2,3),ns(1,2),pending.cpu,pending.base,
                pending.start,pending.next,unsigned(pending.verify),unsigned(pass),unsigned(pending.canary));
            std::fprintf(log,"checked,%llu,%llu,%llu,%llu\n",q.tick,q.serial,now()-cpuStart,pending.verify?(pending.single?Tile:Proof):0);
            std::fflush(log);pending={};return;
        }
        auto* r=lookup(q.serial);
        if(!good||!r||!r->valid())return;
        const auto d=ns(0,1);
        std::fprintf(log,"work,%llu,%llu,%llu,%llx,%llu,%llu,%u,%llu\n",q.tick,q.frame,q.serial,q.shader,q.groups,d,q.count,q.epoch);
        if(r->compactRange)std::fprintf(hotLog,"work,%llu,%llu,%llu,%llu,%llx,%llu,%llu,%llu,%llu\n",q.tick,q.frame,q.serial,q.epoch,q.shader,q.groups,q.origin,q.bytes,d);
        probeCpu+=q.cpu;
        if(r->medium() && q.epoch==r->state.epoch && d>4000000 && q.origin<r->size && q.bytes<=r->size-q.origin){
            r->costlyFrame=q.frame;r->costlyBegin=q.origin;r->costlyEnd=q.origin+q.bytes;
        }
        if(!q.count)return;
        probeGpu+=ns(2,q.n-1);
        if(q.epoch!=r->state.epoch||vmaInvalidateAllocation(allocator,readback.alloc,q.offset,Section)!=VK_SUCCESS)return;
        const double local=ns(2,3)/1000.,system=ns(3,4)/1000.;
        for(unsigned i=0;i<q.count;++i){
            auto id=q.ids[i];auto& page=r->state.pages[id];
            const auto* p=reinterpret_cast<const U*>(ptr(q.offset+i*Witness));
            U h=14695981039346656037ull;
            for(unsigned j=0;j<Witness/sizeof(U);++j)h=(h^p[j])*1099511628211ull;
            const double us=ns(4+i,5+i)/1000.;
            // Verification-only stimulus. The raw page latency stays in the probe record.
            double score=us;
#ifdef FUSION_TEST_STIMULUS
            if(verify && exerciseSize==r->size && exerciseTile==id && !r->state.moves){
                score=system;
                std::fprintf(log,"stimulus,%llu,%llu,%llu,%u,%.3f,%.3f\n",q.tick,q.frame,r->id,id,us,score);
            }
#endif
            // A discrete GPU can expose only local memory types for sparse binds.
            // Only the disposable canary uses the timed reference as a policy input.
            if(experiment&&testBuffer.get()==r->object&&!r->remote&&id==1&&!r->heat[id].replaced){
                score=system;
                std::fprintf(hotLog,"reference,%llu,%llu,%llu,%u,%.3f,%.3f\\n",q.tick,q.frame,r->id,id,us,score);
            }
            page.record(q.frame,score,local,system,h);
            std::fprintf(log,"probe,%llu,%llu,%llu,%u,%u,%.3f,%.3f,%.3f,%u,%u,%u,%llu,%llu,%llu\n",
                q.tick,q.frame,r->id,id,page.physical,local,system,us,page.bad,page.ok,unsigned(page.active),page.change,i?0:ns(2,q.n-1),i?0:q.cpu);
        }
        unsigned at=5+q.count;
        for(auto& e:q.extra)if(e.buf){
            std::fprintf(log,"span,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llx,%.3f,%.3f,%.3f\n",
                q.tick,q.frame,key(e.buf),e.guest,e.bytes,e.offset,e.page,e.bound,e.alloc,e.shader,local,system,ns(at,at+1)/1000.);
            ++at;
        }
        if(r->compactRange){
            for(unsigned j=0;j<q.count;++j){
                auto i=q.ids[j];auto& p=r->state.pages[i];
                if(!covered(q.origin,q.bytes,i))continue;
                auto& h=r->heat[i];h.note(q.frame,p.bad!=0);
                if(recover && verify && !disabled && !plan && !pending.r &&
                   h.eligible(q.frame,p) && limit.allowed(r->guest+i*Tile,q.frame)){
                    plan=r;choice={int(i),-1};
                }
            }
            return;
        }
        if(recover&&!disabled&&!plan&&!pending.r){
            const auto gap=U(16+10*((r->state.pages.size()+7)/8));
            auto cand=r->medium()?r->state.select(q.frame,gap,r->costlyBegin,r->costlyEnd):
                                  r->state.select(q.frame,gap);
            if(cand && r->medium()){
                // Require an actually expensive producer and an overlapping degraded,
                // recently changed tile. No promotion of a quiet, slow input tile.
                if(!r->costlyFrame || q.frame<r->costlyFrame || q.frame-r->costlyFrame>gap ||
                   !r->overlaps(unsigned(cand.a)) || r->overlaps(unsigned(cand.b)))return;
            }
            if(cand){plan=r;choice=cand;}
        }
        std::fflush(log);
    }
    void drain(U completed){
        while(front<tail){
            auto& q=records[front%Ring];
            if(q.tick>completed||!q.n)break;
            consume(q);++front;
        }
    }
    // Transfers are restricted to the two exchanged complete logical tiles. The authoritative
    // cache object and all GPU ownership, dirty and pending-download records remain in place.
    void transfer(Cmd c,Resource& r,bool restore,U base,vk::Buffer other){
        const auto& pick=pending.choice;
        vk::BufferCopy a[2];
        const unsigned count=pending.single?1:2;
        for(unsigned k=0;k<count;++k){
            auto from=U(k?pick.b:pick.a)*Tile,to=base+Tile*k;
            if(restore)std::swap(from,to);
            a[k]=vk::BufferCopy{from,to,Tile};
        }
        c.copyBuffer(restore?other:r.buf,restore?r.buf:other,count,a);
    }
    void save(Cmd c,U tick){
        auto* r=plan;plan=nullptr;
        if(!r||!r->valid()||pending.r||disabled||(!r->compactRange&&!choice))return;
        if(r->compactRange&&(!verify||choice.a<0||unsigned(choice.a)>=r->heat.size()||
            !r->heat[choice.a].eligible(flip(),r->state.pages[choice.a])||
            !limit.allowed(r->guest+choice.a*Tile,flip())))return;
        auto* q=acquire(tick+1);if(!q)return;
        auto cpu=now();
        q->kind=2;q->serial=r->id;q->frame=flip();
        pending.single=r->compactRange;
        pending.canary=testBuffer&&testBuffer.get()==r->object;
        pending.r=r;pending.id=r->id;pending.epoch=r->state.epoch;pending.base=r->addr;pending.choice=choice;
        pending.start=tick;pending.next=tick+1;pending.serial=q->slot;pending.verify=verify;pending.frame=q->frame;
        c.resetQueryPool(pool,q->first,Stride);fence(c);mark(c,*q);
        transfer(c,*r,false,0,vk::Buffer(scratch.buf));
        if(verify)transfer(c,*r,false,Ring*Section,vk::Buffer(readback.buf));
        fence(c,verify);mark(c,*q);
        copyBytes+=pending.single?Tile:Proof;pending.cpu=now()-cpu;
        std::fprintf(log,"save,%llu,%llu,%llu,%d,%d,%llu,%llu,%llu\n",tick,q->frame,q->serial,choice.a,choice.b,r->addr,r->guest,r->state.epoch);
        std::fflush(log);
    }
    void restore(Cmd c,U tick){
        auto& m=pending;
        if(!m.r||m.sent||m.next!=tick)return;
        auto cpu=now();
        auto* r=lookup(m.id);auto& q=records[m.serial];
        // Cancel before any bind if a cache replacement superseded the planned migration.
        if(!r||r!=m.r||!r->valid()||r->addr!=m.base||r->state.epoch!=m.epoch){
            std::fprintf(log,"cancel,%llu,%llu\n",tick,m.id);q.kind=3;m={};return;
        }
        const auto a=m.choice.a,b=m.choice.b;
        if(!m.single && r->medium() && (!m.verify || !r->overlaps(unsigned(a)) || r->overlaps(unsigned(b)))){
            std::fprintf(log,"cancel,%llu,%llu\n",tick,m.id);q.kind=3;m={};return;
        }
        if(m.single){
            if(!m.verify||!r->compactRange||!promote(*r,unsigned(a),flip(),tick)){
                std::fprintf(log,"cancel,%llu,%llu\n",tick,m.id);q.kind=3;m={};return;
            }
        }else for(int i:{a,b})owner->BindSparseBuffer(r->buf,r->binding(i,r->state.pages[i==a?b:a].physical));
        dependencyTick=tick;
        fence(c);mark(c,q);
        transfer(c,*r,true,0,vk::Buffer(scratch.buf));fence(c);
        if(m.verify){transfer(c,*r,false,Ring*Section+Proof,vk::Buffer(readback.buf));fence(c,true);}
        mark(c,q);
        if(!m.single)r->state.commit(m.choice,m.frame);
        r->costlyFrame=r->costlyBegin=r->costlyEnd=0;copyBytes+=m.single?Tile:Proof;m.sent=tick;m.cpu+=now()-cpu;
    }
};
inline Service s;
inline std::atomic<CommandScheduler*> primary{};
void open(CommandScheduler* who,const GraphicContext& g){
    auto* opt=std::getenv("FUSION_RESIDENCY_MODE");
    if(!opt||(!std::strcmp(opt,"off"))||primary.load()||!g.sparse_buffers||!g.sparse_buffers_aliased)return;
    if(std::strcmp(opt,"observe")&&std::strcmp(opt,"recover")&&std::strcmp(opt,"verify"))return;
    if(g.physical_device_properties.limits.nonCoherentAtomSize>Section)return;
    uint32_t n=0;g.physical_device.getQueueFamilyProperties(&n,nullptr);
    std::vector<vk::QueueFamilyProperties> f(n);g.physical_device.getQueueFamilyProperties(&n,f.data());
    if(g.queue_family>=n||f[g.queue_family].timestampValidBits!=64)return;
    // A second device must not reuse state or commands from a previous graphics lifetime.
    if(s.owner){
        if(!s.resources.empty()||s.log)return;
        s=Service{};
    }
    s.owner=who;s.device=g.device;s.allocator=g.allocator;s.period=g.physical_device_properties.limits.timestampPeriod;
    auto* survey=std::getenv("FUSION_RESIDENCY_SURVEY");
    s.survey=survey&&!std::strcmp(survey,"1");
    s.recover=std::strcmp(opt,"observe")!=0;s.verify=!std::strcmp(opt,"verify");
    const auto* extra=std::getenv("FUSION_MEDIUM_LEDGER");
    s.extended=s.verify && s.survey && extra && !std::strcmp(extra,"1");
#ifdef FUSION_TEST_STIMULUS
    if(auto* opt=std::getenv("FUSION_TEST_STIMULUS");opt&&s.verify){
        unsigned long long size=0,tile=0;
        if(std::sscanf(opt,"%llu,%llu",&size,&tile)==2&&size>=128*MiB&&tile<size/Tile){
            s.exerciseSize=size;s.exerciseTile=tile;
        }
    }
#endif
    auto* test=std::getenv("FUSION_RESIDENCY_TEST");s.canary=s.verify&&test&&!std::strcmp(test,"1");
    vk::QueryPoolCreateInfo p{};p.queryType=vk::QueryType::eTimestamp;p.queryCount=Ring*Stride;
    if(s.device.createQueryPool(&p,nullptr,&s.pool)!=vk::Result::eSuccess||
       !s.scratch.init(g,Proof,false)||!s.ref.init(g,Test,true)||!s.readback.init(g,Ring*Section+(s.verify?2*Proof:0),true)||
       !(s.log=std::fopen("recovery.csv","wbx"))){s.cleanup();return;}
    const char* hot=std::getenv("FUSION_HOT_RANGES");
    const char* experiment=std::getenv("FUSION_HOT_TEST");
    s.enabled=s.extended && !s.canary && hot && !std::strcmp(hot,"1") && (s.hotLog=std::fopen("hot.csv","wbx"));
    s.experiment=s.enabled && experiment && !std::strcmp(experiment,"1");
    if(s.enabled)std::fprintf(s.hotLog,"start,%u,%u,%llu\n",unsigned(s.experiment),Limit::Capacity,Tile);
    primary.store(who);std::fprintf(s.log,"start,%s,%llu,%llu,%u,%u\n",opt,Tile,Test,s.scratch.info.memoryType,s.ref.info.memoryType);
    std::fflush(s.log);
}
void close(CommandScheduler* who){
    if(primary.load()!=who)return;
    primary.store(nullptr);
    s.drain(who->CurrentTick()-1);
    s.testBuffer.reset();
    s.cleanup();
}
bool provision(Buffer* b,GraphicContext& g,CommandScheduler& sch,vk::BufferUsageFlags usage,vk::Buffer& h,VmaAllocation& a,vk::DeviceAddress& addr){
    if(primary.load()!=&sch||(!s.creating&&!b->CpuAddress())||b->Size()>=1024*MiB||!sch.Active()||
       (usage&AllFlags)!=AllFlags)return false;
    const bool compactRange=s.creating?s.experiment:b->Size()<(s.extended?96:128)*MiB;
    if(compactRange){
        if(!s.enabled||b->Size()<4*Tile||s.compactRangeCount>=64||s.compactRangeBytes+b->Size()>1536*MiB)return false;
    }else if(s.resources.size()-s.compactRangeCount>=32)return false;
    vk::BufferCreateInfo info{};info.flags=vk::BufferCreateFlagBits::eSparseBinding|vk::BufferCreateFlagBits::eSparseResidency|vk::BufferCreateFlagBits::eSparseAliased;
    info.usage=usage;info.size=(b->Size()+65535)&~U(65535);
    vk::Buffer handle{};if(g.device.createBuffer(&info,nullptr,&handle)!=vk::Result::eSuccess)return false;
    vk::MemoryRequirements req{};g.device.getBufferMemoryRequirements(handle,&req);
    if(!req.alignment||Tile%req.alignment||info.size%req.alignment||req.size!=info.size){
        g.device.destroyBuffer(handle);return false;
    }
    VmaAllocationCreateInfo opt{};opt.flags=VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT|VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    opt.requiredFlags=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryRequirements need{req.size,req.alignment,req.memoryTypeBits};VmaAllocation alloc{};VmaAllocationInfo v{};
    if(vmaAllocateMemory(g.allocator,&need,&opt,&alloc,&v)!=VK_SUCCESS){g.device.destroyBuffer(handle);return false;}
    vk::BufferDeviceAddressInfo bi{};bi.buffer=handle;auto ad=g.device.getBufferAddress(bi);
    if(!ad){g.device.destroyBuffer(handle);vmaFreeMemory(g.allocator,alloc);return false;}
    auto r=std::make_unique<Resource>();r->id=++s.nextId;r->buf=handle;r->object=b;r->v=v;r->guest=b->CpuAddress();
    r->size=b->Size();r->addr=ad;r->state=Ledger(r->size);
    if(compactRange){
        ++s.compactRangeCount;s.compactRangeBytes+=r->size;
        r->compactRange=true;r->align=req.alignment;r->types=req.memoryTypeBits;
        r->heat.resize(r->state.pages.size());r->parts.resize(r->heat.size());
        std::fprintf(s.hotLog,"alloc,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%llu\n",sch.CurrentTick(),flip(),r->id,r->size,r->guest,r->addr,U(uintptr_t(v.deviceMemory)),v.memoryType,v.offset);
    }
    VmaAllocationInfo other{};
    if(s.creating && s.experiment && s.allocate(*r,r->remote,other,true)){
        sch.BindSparseBuffer(handle,{0,Tile,vk::DeviceMemory(v.deviceMemory),v.offset});
        sch.BindSparseBuffer(handle,{Tile,Tile,vk::DeviceMemory(other.deviceMemory),other.offset});
        sch.BindSparseBuffer(handle,{2*Tile,req.size-2*Tile,vk::DeviceMemory(v.deviceMemory),v.offset+2*Tile});
        std::fprintf(s.hotLog,"remote,%llu,%llu,%u\n",r->id,U(uintptr_t(other.deviceMemory)),other.memoryType);
    }else sch.BindSparseBuffer(handle,{0,req.size,vk::DeviceMemory(v.deviceMemory),v.offset});
    h=handle;a=alloc;addr=ad;
    std::fprintf(s.log,"create,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%u,%llu\n",sch.CurrentTick(),flip(),r->id,r->size,r->guest,r->addr,req.size,v.memoryType,req.alignment);
    s.resources.emplace(Service::key(h),std::move(r));std::fflush(s.log);
    return true;
}
bool retire(Buffer* b,GraphicContext& g,vk::Buffer h,VmaAllocation a){
    if(!s.owner||s.allocator!=g.allocator||!h||!a)return false;
    auto* r=s.find(h);if(!r||r->object!=b)return false;
    if(s.plan==r)s.plan=nullptr;
    if(s.log)std::fprintf(s.log,"retire,%llu,%llu\n",flip(),r->id);
    g.device.destroyBuffer(h);
    if(r->compactRange){
        --s.compactRangeCount;s.compactRangeBytes-=r->size;
        for(auto part:r->parts)if(part){vmaFreeMemory(g.allocator,part);--s.limit.live;}
        if(r->remote)vmaFreeMemory(g.allocator,r->remote);
    }
    s.resources.erase(Service::key(h));vmaFreeMemory(g.allocator,a);return true;
}
void begin(CommandScheduler* who,Cmd c,U tick){
    if(primary.load()!=who)return;
    if(s.pending.r&&!s.pending.sent)s.restore(c,tick);
    if(s.front<s.tail && !(tick&31u))s.drain(who->GetMasterSemaphore().KnownGpuTick());
}
U dependency(CommandScheduler* who,U tick){
    return primary.load()==who&&s.dependencyTick==tick&&tick?tick-1:0;
}
bool interesting(CommandScheduler* who,U groups){
    return primary.load(std::memory_order_relaxed)==who&&groups>=512&&!s.current&&!s.disabled&&!s.resources.empty();
}
bool write(CommandScheduler* who,Cmd c,vk::Buffer buf,U offset,U range,U shader,U groups,U frame){
    if(primary.load()!=who||s.current||range<(s.enabled?1:s.extended?8:32)*MiB)return false;
    auto* r=s.find(buf);
    if(!r||!r->valid())return false;
    if(r->compactRange){
        if(offset>=r->size||range>r->size-offset||offset%4||s.tail-s.front>=Ring-8||
           (r->last==frame&&r->lastBegin==offset&&r->lastBytes==range))return false;
        if(!covered(offset,range,unsigned(offset/Tile))&&!covered(offset,range,unsigned(offset/Tile+1)))return false;
        if(offset/Tile>=r->heat.size()||(!covered(offset,range,unsigned(offset/Tile))&&offset/Tile+1>=r->heat.size()))return false;
        r->lastBegin=offset;r->lastBytes=range;
    }else if(r->last==frame||range<(s.extended?8:32)*MiB)return false;
    else if(r->medium()){
        if(!s.extended||offset>=r->size||range>r->size-offset)return false;
    }else if(range<32*MiB)return false;
    auto* q=s.acquire(who->CurrentTick());if(!q)return false;
    q->start=now();q->serial=r->id;q->frame=frame;q->epoch=r->state.epoch;q->shader=shader;q->groups=groups;
    q->origin=offset;q->bytes=range;
    s.current=q;r->last=frame;
    c.resetQueryPool(s.pool,q->first,Stride);s.mark(c,*q);return true;
}
// Additional classes are observation only. Inspect buffers in the same command that
// already uses them. Sparse reads are wholly inside one populated page, never a hole.
bool inspect(CommandScheduler* who){
    if(primary.load()!=who||!s.survey||!s.current||s.plan||s.pending.r)return false;
    auto* r=s.lookup(s.current->serial);
    return r&&!r->compactRange&&s.current->frame>=r->sample+5;
}
void inspectBuffer(const Buffer& b,U begin,U count,U shader){
    if(!s.current||!b.Handle()||b.is_deleted||!b.CpuAddress()||b.Usage()!=MemoryUsage::DeviceLocal||
       b.Size()<8*MiB||s.find(b.Handle())||begin>=b.Size()||begin%4)return;
    auto& q=*s.current;
    auto& e=q.extra[b.IsSparse()];
    if(e.buf)return;
    U page=b.PageSize(),stride=page?page:Tile;
    if(stride<Test||stride%4)return;
    U first=(begin+stride-1)/stride,end=begin+std::min(count,b.Size()-begin);
    if(end<first*stride+Test)return;
    const U num=(end-Test)/stride+1-first;
    auto& cursor=s.scan[b.IsSparse()];
    for(U n=0;n<std::min<U>(num,32);++n){
        U at=(first+(cursor++%num))*stride;
        if(!b.IsBacked(at))continue;
        auto a=page?b.m_pages[at/page]:b.m_allocation;
        if(!a)continue;
        e={b.Handle(),b.CpuAddress(),b.Size(),at,page,b.BackedBytes(),U(uintptr_t(a)),shader};
        if (!page) {
            static const bool mapping = []{
                const auto* trace=std::getenv("FUSION_DISPLAY_TRACE");
                return trace && trace[0]=='1' && trace[1]==0;
            }();
            static U lastAllocation{},lastBuffer{};
            const U handle=Service::key(e.buf);
            if(mapping && (lastAllocation!=e.alloc || lastBuffer!=handle)) {
                VmaAllocationInfo info{};
                vmaGetAllocationInfo(s.allocator,a,&info);
                using LL=unsigned long long;
                std::fprintf(stderr,"[display-backing] buffer 0 %llu %llu %llu %llu %llu %u\n",
                    LL(handle),LL(e.alloc),LL(uintptr_t(info.deviceMemory)),LL(info.offset),LL(info.size),info.memoryType);
                lastAllocation=e.alloc;
                lastBuffer=handle;
            }
        }
        break;
    }
}
unsigned texture(CommandScheduler* who,Cmd c,vk::Image im,vk::Buffer other,U guest,U bytes,U mip,U copies,U kind){
    if(primary.load()!=who||!s.survey||s.disabled||!guest||bytes<Test||!im||!other||s.pending.r||s.plan)return 0;
    const auto frame=flip();
    if(s.lastImage!=frame){s.lastImage=frame;s.imageCount=0;}
    if(s.imageCount>=3||s.tail-s.front>=Ring-5)return 0;
    auto* q=s.acquire(who->CurrentTick());if(!q)return 0;
    ++s.imageCount;
    q->frame=frame;q->kind=unsigned(kind);q->image=U(uintptr_t(VkImage(im)));q->other=Service::key(other);
    q->origin=guest;q->bytes=bytes;q->mip=mip;q->copies=copies;
    c.resetQueryPool(s.pool,q->first,Stride);s.mark(c,*q);return q->slot+1;
}

unsigned watchSpan(CommandScheduler* who,Cmd cmd,vk::Buffer buffer,U guest,U offset,U bytes,
                   U shader,U groups,U flags,U frame) {
    if(primary.load()!=who || !s.survey || s.disabled || !s.pool || s.current || s.plan || s.pending.r ||
       !buffer || !guest || !bytes || s.tail-s.front>=Ring-12) return 0;
    static U sampledFrame{};
    static unsigned sampledCount{};
    if(sampledFrame!=frame){sampledFrame=frame;sampledCount=0;}
    if(sampledCount>=12)return 0;
    auto* q=s.acquire(who->CurrentTick()); if(!q)return 0;
    ++sampledCount;
    // Store identity only. No handle or descriptor is dereferenced on retirement.
    q->kind=6;q->frame=frame;q->image=Service::key(buffer);
    q->origin=guest;q->other=offset;q->bytes=bytes;
    q->shader=shader;q->groups=groups;q->copies=flags;
    cmd.resetQueryPool(s.pool,q->first,Stride);
    s.mark(cmd,*q);
    return q->slot+1;
}

void textureDone(Cmd c,unsigned token){if(token)s.mark(c,s.records[token-1]);}
void written(Cmd c){
    if(s.current){s.mark(c,*s.current);s.current->cpu=now()-s.current->start;
        auto* r=s.lookup(s.current->serial);
        if(r&&r->compactRange){s.finished[s.recorded++]=s.current;s.current=nullptr;}
    }
}
void finish(CommandScheduler* who,Cmd c,U tick){
    if(primary.load()!=who)return;
    if(s.current){
        auto& q=*s.current;s.current=nullptr;
        auto* r=s.lookup(q.serial);
        if(r&&r->valid()&&q.frame>=r->sample+5&&!s.plan&&!s.pending.r){
            auto cpu=now();who->EndRendering();s.read(c,q,*r);q.cpu+=now()-cpu;
        }
    }
    if(s.experiment&&flip()>=15&&flip()<110&&who->Active()&&!s.pending.r&&!s.plan){
        if(!s.testBuffer){
            who->EndRendering();s.creating=true;
            s.testBuffer=std::make_unique<Buffer>(who->Graphics(),*who,MemoryUsage::DeviceLocal,0,
                AllFlags|vk::BufferUsageFlagBits::eShaderDeviceAddress,5*Tile+65536,false,false);
            s.creating=false;
        }
        auto* test=s.find(s.testBuffer->Handle());
        if(test&&test->last!=flip()){
            who->EndRendering();
            s.fence(c);
            c.fillBuffer(test->buf,0,Tile,0x68718342u);s.fence(c);
            if(write(who,c,test->buf,Tile,Tile,0,0,flip())){
                c.fillBuffer(test->buf,Tile,Tile,0xb92ca177u);
                written(c);s.fence(c);
            }
        }
    }
    for(unsigned j=0;j<s.recorded;++j){
        auto& q=*s.finished[j];auto* r=s.lookup(q.serial);
        if(r&&r->valid()&&!s.plan&&!s.pending.r&&s.takeSample(*r,q.frame,q.origin,q.bytes)){
            auto cpu=now();who->EndRendering();s.read(c,q,*r);q.cpu+=now()-cpu;
        }
    }
    s.recorded=0;
    if(s.canary&&!s.forced&&flip()>=15&&who->Active()&&!s.pending.r&&!s.plan){
        s.forced=true;who->EndRendering();s.creating=true;
        s.testBuffer=std::make_unique<Buffer>(who->Graphics(),*who,MemoryUsage::DeviceLocal,0,
            AllFlags|vk::BufferUsageFlagBits::eShaderDeviceAddress,32*MiB,false,false);
        s.creating=false;
        if(auto* test=s.find(s.testBuffer->Handle())){
            auto& state=test->state;
            // Only the disposable canary receives synthetic latency observations, never guest buffers.
            for(unsigned n=0;n<5;++n)for(unsigned j=0;j<state.pages.size();++j)
                state.pages[j].record(flip()-4+n,j?3.:45.,3.,45.,j?j:n);
            auto pick=state.select(flip(),24);
            if(pick){
                c.fillBuffer(test->buf,U(pick.a)*Tile,Tile,0xb92ca177u);
                c.fillBuffer(test->buf,U(pick.b)*Tile,Tile,0x68718342u);
                s.plan=test;s.choice=pick;
                std::fprintf(s.log,"canary,%llu,%llu,%d,%d\n",tick,test->id,pick.a,pick.b);
            }
        }
    }
    if(s.plan&&!s.pending.r){who->EndRendering();s.save(c,tick);}
}
}
