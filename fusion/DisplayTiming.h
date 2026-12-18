#pragma once
// Included inside Libs::Graphics after Presenter::Frame and before LiveDisplay.
// One producer under present_mutex. Only read completed queries and drop a
// sample if no slot is available. The normal presenter lifetime owns the pool.
struct DisplayTiming {
    using U = uint64_t;
    static constexpr unsigned slots = 32, width = 4;
    struct Row {
        U tick{}, request{}, time{}, flip{}, current{}, prior{}, guide{};
        unsigned n{}, image{};
    };
    Row rows[slots]{};
    unsigned head{}, tail{}, missed{}, failures{};
    U seen[32]{};
    unsigned nseen{};
    FILE* file{};
    vk::QueryPool pool{};
    bool attempted{};
    double period{};
    unsigned bits{};

    static bool enabled() {
        static const bool on = []{
            const char* v = std::getenv("FUSION_DISPLAY_TRACE");
            return v && v[0]=='1' && v[1]==0;
        }();
        return on;
    }
    static U now() {
        return U(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    bool open(GraphicContext& g) {
        if (attempted) return bool(pool);
        attempted = true;
        uint32_t count{};
        g.physical_device.getQueueFamilyProperties(&count,nullptr);
        std::vector<vk::QueueFamilyProperties> props(count);
        g.physical_device.getQueueFamilyProperties(&count,props.data());
        if (g.queue_family>=count) return false;
        bits = props[g.queue_family].timestampValidBits;
        period = g.physical_device_properties.limits.timestampPeriod;
        if (!bits || bits>64 || !(period>0.0)) return false;
        vk::QueryPoolCreateInfo desc{};
        desc.queryType = vk::QueryType::eTimestamp;
        desc.queryCount = slots*width;
        if (g.device.createQueryPool(&desc,nullptr,&pool)!=vk::Result::eSuccess) {
            pool=nullptr;
            return false;
        }
        file = std::fopen("display-timing.csv","wbx");
        if (!file) {
            g.device.destroyQueryPool(pool,nullptr); // no commands recorded
            pool=nullptr;
            return false;
        }
        std::setvbuf(file,nullptr,_IOFBF,65536);
        std::fputs("present_tick,request,record_ns,flip,current_motion,prior_motion,guide,image,generated,bits,period_ns,begin_raw,blit_raw,native_raw,mid_raw,blit_ns,native_ns,mid_ns\n",file);
        return true;
    }
    // Key the live frame and motion resources by allocation handle. No extra
    // resource memory, guest access, resource-state transition or copy.
    void allocation(GraphicContext& g,const char* role,unsigned index,U owner,VmaAllocation a) {
        if (!a || !owner) return;
        VmaAllocationInfo info{};
        vmaGetAllocationInfo(g.allocator,a,&info);
        std::fprintf(stderr,"[display-backing] %s %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %u\n",
                     role,index,owner,U(uintptr_t(a)),U(uintptr_t(info.deviceMemory)),U(info.offset),U(info.size),info.memoryType);
    }
    bool first(U key) {
        if (!key) return false;
        for(unsigned j=0;j<nseen;++j) if(seen[j]==key) return false;
        if(nseen==32) return false;
        seen[nseen++]=key;
        return true;
    }
    void motion(GraphicContext& g,const LiveMotion::Token& m) {
        if (!m || !first(U(uintptr_t(m.get())))) return;
        for(unsigned j=0;j<3;++j) allocation(g,"motion",j,U(uintptr_t(m.get())),m->allocations[j]);
    }
    void drain(GraphicContext& g,U completed) {
        while (head!=tail) {
            const auto index=head%slots;
            auto& row=rows[index];
            if (row.tick>completed) break;
            std::array<U,width> raw{};
            auto result=g.device.getQueryPoolResults(pool,index*width,row.n,row.n*sizeof(U),raw.data(),
                                                    sizeof(U),vk::QueryResultFlagBits::e64);
            const U mask=bits==64?~U(0):(U(1)<<bits)-1;
            const bool wrapped=bits<64 && double(now()-row.time)>=(double(mask)+1)*period;
            if (result==vk::Result::eSuccess && !wrapped) {
                for(auto& v:raw) v&=mask;
                auto elapsed=[&](unsigned k){return double((raw[k]-raw[k-1])&mask)*period;};
                std::fprintf(file,"%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u,%u,%.12g,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%.3f,%.3f,%.3f\n",
                             row.tick,row.request,row.time,row.flip,row.current,row.prior,row.guide,row.image,
                             unsigned(row.n==4),bits,period,raw[0],raw[1],raw[2],raw[3],
                             elapsed(1),elapsed(2),row.n==4?elapsed(3):0.);
            } else ++failures;
            ++head;
        }
    }
    struct Sample {
        vk::QueryPool pool{};
        unsigned at{};
        void mark(vk::CommandBuffer cmd) {
            if (pool) cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eBottomOfPipe,pool,at++);
        }
    };
    Sample begin(GraphicContext& g,CommandScheduler& q,vk::CommandBuffer cmd,U request,unsigned image,
                 Presenter::Frame (&images)[4],const Presenter::Frame& src,const LiveMotion::Token& cur,
                 const LiveMotion::Token& prior,bool generated) {
        if(!enabled() || !open(g)) return {};
        drain(g,q.GetMasterSemaphore().KnownGpuTick());
        if (tail-head>=slots) {++missed;return {};}
        const U guide=U(uintptr_t(src.image.allocation));
        if(first(guide)) allocation(g,"source",0,guide,src.image.allocation);
        motion(g,cur);
        motion(g,prior);
        if (!tail) for(unsigned j=0;j<4;++j)
            allocation(g,"display",j,1,images[j].image.allocation);
        const auto index=tail++%slots;
        rows[index]={q.CurrentTick(),request,now(),cur->request,U(uintptr_t(cur.get())),U(uintptr_t(prior.get())),
                     guide,generated?4u:3u,image};
        const unsigned base=index*width;
        cmd.resetQueryPool(pool,base,width);
        cmd.writeTimestamp2(vk::PipelineStageFlagBits2::eTopOfPipe,pool,base);
        return {pool,base+1};
    }
    // Called only after the existing LiveDisplay destruction wait for the
    // last submitted presentation tick. No diagnostic wait or queue drain.
    void close(GraphicContext& g,CommandScheduler& q) {
        if (!pool) return;
        drain(g,q.GetMasterSemaphore().KnownGpuTick());
        std::fprintf(stderr,"[display-trace] recorded=%u retired=%u skipped=%u unavailable=%u\n",tail,head,missed,failures);
        std::fclose(file);
        file=nullptr;
        g.device.destroyQueryPool(pool,nullptr);
        pool=nullptr;
    }
};
