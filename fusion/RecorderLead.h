#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Recording only. A cut seals fully copied command packets. It never appends
// a packet, submits a queue, advances a timeline or touches pending resources.
namespace Libs::Graphics::RecorderLead {
using U = std::uint64_t;
inline bool Enabled() {
    static const bool active = [] {
        const auto* v=std::getenv("FUSION_RECORDER_LEAD");
        return v && std::strcmp(v,"1")==0;
    }();
    return active;
}

// Owned by the single command producer. No consumer access or stream ownership.
// The scheduler has already appended the immutable begin packet when we arm.
// Every allowed Cmd method must append one packet and finish its copy before
// Complete. Any gap (custom PutBack, descriptor update, raw checkpoint or new
// method not audited) blocks all further cuts for this command buffer.
struct Lead {
    const void* stream{};
    U known{}, last{}, work{}, cuts{};
    U buffers{}, eligible{}, published{}, skipped{}, opaque{}, packets{}, early{};
    static constexpr U Limit=4;

    template<class Stream>
    void Begin(Stream& s, bool enable) {
        stream=nullptr;
        if (!enable || !s.Appended()) return;
        stream=&s;
        known=s.Appended();   // the single command-buffer begin packet
        last=known-1;         // earlier work must retire before our first cut
        work=cuts=0;
        ++buffers;
    }

    template<bool workPacket, class Stream>
    void Complete(Stream& s) {
        if (stream!=&s || cuts==Limit) return;
        const U n=s.Appended();
        if (n!=known+1) {
            stream=nullptr;
            ++opaque;
            return;
        }
        known=n;
        if constexpr (!workPacket) return;
        ++work;
        // A maximum of four publications per command. The initial cut requires
        // 12 finished draws/dispatches and 64 packets. Subsequent cuts are
        // farther apart to limit transitions on unusually large commands.
        const U threshold=12u << cuts;
        if (work<threshold || n-last<64 || (work&3u)) return;
        ++eligible;
        if (s.Executed()<last) {
            ++skipped;
            return;  // leave a busy recorder alone; no wait or retry loop
        }
        s.Publish();
        packets+=n-last;
        ++published;
        ++cuts;
        work=0;
        last=n;
    }

    template<class Stream>
    void Finish(Stream& s) {
        if (stream!=&s) return;
        if (cuts && s.Executed()>=last) ++early;
        stream=nullptr;
    }

    void Report() const {
        if (!buffers) return;
        using V=unsigned long long;
        std::fprintf(stderr,"[recorder-lead] buffers=%llu eligible=%llu published=%llu busy=%llu"
                     " opaque=%llu packets=%llu early=%llu\n",
                     V(buffers),V(eligible),V(published),V(skipped),V(opaque),V(packets),V(early));
    }
};
inline thread_local Lead local{};
}
