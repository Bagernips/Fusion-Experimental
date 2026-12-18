#pragma once
#include "graphics/host_gpu/renderer/cache/streamBuffer.h"
#include "graphics/host_gpu/renderer/commandScheduler.h"
#include <vk_mem_alloc.h>
namespace Libs::Graphics::Residency {
using U=uint64_t;
void open(CommandScheduler*,const GraphicContext&);
void close(CommandScheduler*);
bool provision(Buffer*,GraphicContext&,CommandScheduler&,vk::BufferUsageFlags,vk::Buffer&,VmaAllocation&,vk::DeviceAddress&);
bool retire(Buffer*,GraphicContext&,vk::Buffer,VmaAllocation);
void begin(CommandScheduler*,Cmd,U);
void finish(CommandScheduler*,Cmd,U);
U dependency(CommandScheduler*,U);
bool interesting(CommandScheduler*,U);
bool write(CommandScheduler*,Cmd,vk::Buffer,U,U,U,U,U);
void written(Cmd);
bool inspect(CommandScheduler*);
void inspectBuffer(const Buffer&,U,U,U);
unsigned texture(CommandScheduler*,Cmd,vk::Image,vk::Buffer,U,U,U,U,U);
unsigned watchSpan(CommandScheduler*,Cmd,vk::Buffer,U,U,U,U,U,U,U);
void textureDone(Cmd,unsigned);
}

