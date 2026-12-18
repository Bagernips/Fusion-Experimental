    bool enabled{},experiment{};
    FILE* hotLog{};
    Limit limit;
    unsigned compactRangeCount{},recorded{},probed{};
    U compactRangeBytes{},probeFrame{};
    std::array<Record*,Ring> finished{};
    bool takeSample(Resource& r,U f,U start,U bytes){
        if(f!=probeFrame){probed=0;probeFrame=f;}
        const bool focus=r.costlyFrame && f>=r.costlyFrame && f-r.costlyFrame<24;
        if(focus&&(start!=r.costlyBegin||start+bytes!=r.costlyEnd)&&f<r.sample+9)return false;
        if(f<r.sample+(focus?2:5)||probed>=(focus?3:2))return false;
        ++probed;return true;
    }
    bool allocate(Resource& r,VmaAllocation& mem,VmaAllocationInfo& info,bool remote){
        VkMemoryRequirements req{Tile,r.align,1u<<(remote?ref.info.memoryType:r.v.memoryType)};
        if(!(r.types&req.memoryTypeBits))return false;
        VmaAllocationCreateInfo opts{};
        opts.flags=VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT|VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        opts.requiredFlags=remote?(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT):VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        return vmaAllocateMemory(allocator,&req,&opts,&mem,&info)==VK_SUCCESS;
    }
    bool promote(Resource& r,unsigned i,U f,U tick){
        const auto guest=r.guest+i*Tile;
        if(!r.heat[i].eligible(f,r.state.pages[i])||!limit.allowed(guest,f))return false;
        limit.debit(guest,f);
        auto& part=r.parts[i];VmaAllocationInfo v{};
        if(!allocate(r,part,v,false)){
            limit.next=f+300;
            std::fprintf(hotLog,"budget,%llu,%llu,%u\n",f,r.id,i);
            return false;
        }
        ++limit.live;
        owner->BindSparseBuffer(r.buf,{i*Tile,Tile,vk::DeviceMemory(v.deviceMemory),v.offset});
        r.heat[i].replaced=true;
        auto& p=r.state.pages[i];
        p.physical=unsigned(r.state.pages.size())+i;p.bad=p.ok=0;
        ++r.state.moves;++r.state.epoch;
        std::fprintf(hotLog,"bind,%llu,%llu,%llu,%u,%llu,%llu,%u,%u\n",tick,f,r.id,i,r.state.epoch,U(uintptr_t(v.deviceMemory)),v.memoryType,limit.live);
        std::fflush(hotLog);
        return true;
    }


