#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

// Diagnostic only. The signature compares stage, shader, registers, static key,
// shader base, workgroups, indirect address and submission. Guest words may
// change between the worker and the draw. Never use these tags to accept data.
namespace Libs::Graphics::FusionRefresh {
inline bool Enabled() {
	static const bool on = [] { const char* v = std::getenv("FUSION_REFRESH_TRACE"); return v && *v=='1'; }();
	return on;
}
using Count = std::atomic<uint64_t>;
inline Count attempts[2]{}, failures[2]{}, refresh[2]{}, bad[2]{}, demand{}, ready{}, skipped{}, taken{}, matched{}, late{}, uncertain{}, lost{};
inline constexpr auto relaxed = std::memory_order_relaxed;
// Direct-mapped, bounded, independent of the result cache. Each prior worker
// failure may be paired with at most one subsequent demand. A fingerprint
// collision can only affect these diagnostic counts.
struct Tag { Count pending{}, completed{}; };
inline Tag tags[16384]{};
inline void Summary() {
	if (!Enabled()) return;
	auto count = [](const Count& c) { return static_cast<unsigned long long>(c.load(relaxed)); };
	std::fprintf(stderr,"[fusion-refresh] demand=%llu ready=%llu skip=%llu verified_ahead=%llu demand_build=%llu demand_failed=%llu demand_refresh=%llu demand_bad=%llu ahead_build=%llu ahead_failed=%llu ahead_refresh=%llu ahead_bad=%llu later_ready=%llu prior_ready=%llu untagged=%llu overwritten=%llu\n",
		count(demand),count(ready),count(skipped),count(taken),count(attempts[0]),count(failures[0]),count(refresh[0]),count(bad[0]),
		count(attempts[1]),count(failures[1]),count(refresh[1]),count(bad[1]),count(matched),count(late),count(uncertain),count(lost));
}
struct Scope;
inline thread_local Scope* current = nullptr;
struct Scope {
	Scope* outer;
	uint64_t shader, submission, signature;
	unsigned stage;
	bool ahead, built=false, reused=false, success=false, read_failed=false, strict=false, clean=false;
	uint32_t slot=~0u;
	const char* reason="plan";
	template<class Signature>
	Scope(bool worker, unsigned stage_id, uint64_t hash, uint64_t seq, Signature&& make_key)
	    :outer(current),shader(hash),submission(seq),signature(0),stage(stage_id),ahead(worker) {
		if (!Enabled()) return;
		current=this;
		if (seq) signature=(make_key() ^ (seq*0x9e3779b97f4a7c15ull)) | 1ull;
		if (!worker) demand.fetch_add(1,relaxed);
	}
	Scope(const Scope&)=delete;
	void Ready() { success=true; }
	~Scope() {
		if (!Enabled()) return;
		current=outer;
		if (ahead) return;
		if (!success) { skipped.fetch_add(1,relaxed); return; }
		if (reused) taken.fetch_add(1,relaxed);
		if (signature) {
			auto& tag=tags[(signature>>1)&16383];
			tag.completed.store(signature,relaxed);
			auto key=signature;
			if (tag.pending.compare_exchange_strong(key,0,relaxed)) {
				matched.fetch_add(1,relaxed);
				std::fprintf(stderr,"[fusion-resolved] shader=%016llx seq=%llu tag=%016llx source=%s\n",
					(unsigned long long)shader,(unsigned long long)submission,(unsigned long long)signature,
					built?"demand":reused?"verified":"repeat");
			}
		}
		if ((ready.fetch_add(1,relaxed)&262143u)==262143u) Summary();
	}
};
inline void Miss() {
	auto* s=current;
	if (!s) return;
	bad[s->ahead].fetch_add(1,relaxed);
	bool prior=false;
	if (s->ahead) {
		if (!s->signature) uncertain.fetch_add(1,relaxed);
		else {
			auto& t=tags[(s->signature>>1)&16383];
			prior=t.completed.load(relaxed)==s->signature;
			if (prior) late.fetch_add(1,relaxed);
			else if (t.pending.exchange(s->signature,relaxed)) lost.fetch_add(1,relaxed);
		}
	}
	std::fprintf(stderr,"[fusion-miss] origin=%s shader=%016llx stage=%u seq=%llu tag=%016llx prior=%d reason=%s slot=%u clean=%d read_failed=%d strict=%d\n",
		s->ahead?"ahead":"demand",(unsigned long long)s->shader,s->stage,(unsigned long long)s->submission,
		(unsigned long long)s->signature,int(prior),s->reason,s->slot,int(s->clean),int(s->read_failed),int(s->strict));
}
}
