// Optional export of Fusion-owned presentation images. Never read from the desktop.
struct Film {
    using U=uint64_t;
    static constexpr unsigned N=10,W=1920,H=1080,bytes=W*H*4;
    GraphicContext& g;CommandScheduler& q;
    struct Slot {VkBuffer b{}; VmaAllocation a{};VmaAllocationInfo data{};U tick{}; U meta[4]{};};
    Slot ring[N]{};
    VkImage reducedImage{};VmaAllocation img{};
    U tail{},seq{};char kind{};
    std::atomic<U> head{},ready{};
    std::atomic_bool stop{},failed{};
    const char* gate=std::getenv("FUSION_TAKE_GATE"); FILE *log{},*stream{};
    std::thread worker;
    bool active{},begun{};
    Film(GraphicContext& gr,CommandScheduler& sch):g(gr),q(sch){
        auto v=std::getenv("FUSION_FILM_FD");
        if(!v||!gate)return;
        int fd=_open_osfhandle((intptr_t)std::strtoull(v,nullptr,10),_O_BINARY|_O_WRONLY);
        if(fd<0 || !(stream=_fdopen(fd,"wb")))return;
        setvbuf(stream,nullptr,_IONBF,0);
        log=std::fopen("film.csv","wbx");
        if(!log)return;
        VkImageCreateInfo ci{};ci.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ci.imageType=VK_IMAGE_TYPE_2D;ci.format=VK_FORMAT_B8G8R8A8_UNORM;ci.extent={W,H,1};
        ci.mipLevels=ci.arrayLayers=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VmaAllocationCreateInfo va{};va.usage=VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;va.flags=VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT;
        if(vmaCreateImage(g.allocator,&ci,&va,&reducedImage,&img,nullptr)!=VK_SUCCESS)return;
        VkBufferCreateInfo bi{};bi.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;bi.size=bytes;bi.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        va={};va.usage=VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
        va.flags=VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
        va.requiredFlags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        for(auto& s:ring) if(vmaCreateBuffer(g.allocator,&bi,&va,&s.b,&s.a,&s.data)!=VK_SUCCESS||!s.data.pMappedData)return;
        std::fprintf(log,"id,request,kind,tick\n");
        active=true;
        worker=std::thread([this]{
            for(;;){
                U n=head.load();
                if(n>=ready.load()){if(stop.load()&&n>=ready.load())break;std::this_thread::sleep_for(std::chrono::milliseconds(1));continue;}
                auto& s=ring[n%N];
                if(vmaInvalidateAllocation(g.allocator,s.a,0,VK_WHOLE_SIZE)!=VK_SUCCESS||
                   std::fwrite(s.meta,1,sizeof(s.meta),stream)!=sizeof(s.meta)||std::fwrite(s.data.pMappedData,1,bytes,stream)!=bytes){failed=true;return;}
                head.store(n+1);
            }
        });
        std::fprintf(stderr,"[film] online\n");
    }
    void drain(bool all=false){
        U i=ready.load();
        while(i<tail&&(all||q.IsFree(ring[i%N].tick)))++i;
        ready.store(i);
    }
    void arm(U request,char type){seq=request;kind=type;if(active)drain();}
    void copy(vk::CommandBuffer cmd,vk::Image src,unsigned w,unsigned h){
        if(!active||!kind||failed||_access(gate,0)!=0)return;
        U take=0;
        if(auto* f=std::fopen(gate,"rb")){ if(std::fread(&take,1,sizeof(take),f)!=sizeof(take))take=0; std::fclose(f); }
        if(!take)return;
        if(tail-head.load()>=N){std::fprintf(stderr,"[film] overrun %llu\n",(unsigned long long)seq);return;}
        auto& s=ring[tail%N];s.tick=q.CurrentTick();
        s.meta[0]=take;s.meta[1]=seq;s.meta[2]=kind;
        s.meta[3]=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        VkCommandBuffer cb=static_cast<VkCommandBuffer>(cmd);
        VkImageMemoryBarrier x{};x.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        x.oldLayout=begun?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED;
        x.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        x.srcAccessMask=begun?VK_ACCESS_TRANSFER_READ_BIT:0;x.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        x.srcQueueFamilyIndex=x.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;x.image=reducedImage;
        x.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        auto barrier=[&]{VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&x);};
        barrier();begun=true;
        VkImageBlit b{};b.srcSubresource=b.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        b.srcOffsets[1]={int(w),int(h),1};b.dstOffsets[1]={W,H,1};
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdBlitImage(cb,static_cast<VkImage>(src),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,reducedImage,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&b,VK_FILTER_LINEAR);
        x.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;x.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        x.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;x.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;barrier();
        VkBufferImageCopy row{};row.imageSubresource=b.dstSubresource;row.imageExtent={W,H,1};
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdCopyImageToBuffer(cb,reducedImage,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,s.b,1,&row);
        VkMemoryBarrier host{};host.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
        std::fprintf(log,"%llu,%llu,%c,%llu\n",(unsigned long long)tail,(unsigned long long)seq,kind,(unsigned long long)s.tick);
        ++tail;
    }
    ~Film(){
        if(active){q.Wait(q.CurrentTick()-1);drain(true);stop=true;worker.join();}
        if(stream)std::fclose(stream);
        if(log)std::fclose(log);
        for(auto&s:ring)if(s.b)vmaDestroyBuffer(g.allocator,s.b,s.a);
        if(reducedImage)vmaDestroyImage(g.allocator,reducedImage,img);
        if(active)std::fprintf(stderr,"[film] sent=%llu queued=%llu failure=%d\n",(unsigned long long)head.load(),(unsigned long long)tail,int(failed.load()));
    }
};
