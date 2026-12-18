#include "graphics/host_gpu/renderer/fusionCommandOverlap.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using Common::PacketStream;
using Libs::Graphics::FusionOverlap::Producer;

namespace {
struct Payload {
	uint64_t number;
	uint32_t bytes;
	uint32_t kind;
};
struct Sink {
	uint64_t next{}, submitted{}, marker{};
	bool recording{};
};

void Accept(const std::byte* bytes, void* ctx) {
	auto& sink = *static_cast<Sink*>(ctx);
	Payload p;
	std::memcpy(&p, bytes, sizeof(p));
	assert(p.number == sink.next++);
	assert((p.kind == 0) == !sink.recording);
	if (!p.kind) sink.recording = true;
	if (p.kind == 2) {
		++sink.submitted;
		sink.recording = false;
	}
	if (p.kind == 3) ++sink.marker;
	const auto expected = std::byte(p.number % 255);
	for (size_t i = sizeof(p); i < p.bytes; ++i) assert(bytes[i] == expected);
}

void Append(PacketStream& queue, uint32_t kind, uint32_t size = 16) {
	const Payload p{queue.Appended(), size, kind};
	auto* dst = queue.Append(&Accept, size);
	std::memcpy(dst, &p, sizeof(p));
	std::memset(dst + sizeof(p), int(p.number % 255), size - sizeof(p));
}

void Boundaries(uint32_t mode) {
	Sink sink;
	PacketStream stream(&sink, true, 4);
	stream.Start();
	Producer producer;
	producer.Begin(&sink,stream,mode);
	Append(stream, 0);
	for (unsigned i=0;i<8;++i) {
		for (unsigned j=0;j<4;++j) Append(stream, 1);
		producer.AfterWork(stream);
		if (i != 7) assert(producer.publications == 0);
	}
	if (mode == 1) {
		assert(producer.publications == 1);
		stream.WaitExecuted(stream.Appended());
		assert(sink.next == 33 && sink.recording && !sink.submitted);
	} else {
		assert(stream.Executed() == 0 && producer.publications == 0);
	}
	producer.Finish(stream);
	assert(producer.executed_early == (mode == 1 ? 33u : 0u));
	assert(producer.eligible_packets == (mode == 0 ? 0u : 33u));
	assert(producer.cuts == (mode == 0 ? 0u : 1u));
	Append(stream,2);
	stream.Drain();
	assert(!sink.recording && sink.submitted == 1);
	stream.Stop();
	assert(!stream.Mismatches() && !stream.ForeignAppends());
}

void Chain(uint32_t mode) {
	Sink sink;
	PacketStream stream(&sink, true, 3);
	PacketStream other(&sink, true, 2);
	Producer producer;
	stream.Start();
	// Mix direct spill payloads, inline packets, explicit sparse publication,
	// raw-handle drains, tiny/long buffers, backpressure and implicit block rollover.
	for (uint32_t batch=0;batch<240;++batch) {
		producer.Begin(&sink,stream,mode);
		Append(stream,0);
		const auto count = batch % 4 == 0 ? 0u : (batch * 17u) % 91u;
		for (uint32_t work=0;work<count;++work) {
			const auto n=(batch+work)%19+1;
			for (unsigned j=0;j<n;++j) {
				Append(stream,1, ((work+j)%43)==0 ? 16400u : 32u+16u*j);
			}
			producer.AfterWork(stream);
			producer.AfterWork(other);
			if (work == 19) { Append(stream,3); stream.Publish(); }
			if (work == 39) stream.Drain();
		}
		producer.Finish(stream);
		Append(stream,2);
		stream.Publish();
	}
	stream.Stop();
	assert(!stream.Mismatches() && !stream.ForeignAppends());
	assert(!sink.recording && sink.submitted == 240 && sink.next == stream.Appended());
	assert(producer.executed_early <= producer.eligible_packets);
	assert(!mode || producer.cuts);
	assert(producer.publications == (mode == 1 ? producer.cuts : 0));
	std::printf("mode %u packets %llu submits %llu sparse markers %llu early publications %llu\n",mode,
	             (unsigned long long)sink.next,(unsigned long long)sink.submitted,
	             (unsigned long long)sink.marker,(unsigned long long)producer.publications);
}
} // namespace

int main() {
	for (uint32_t mode=0;mode<3;++mode) {
		Boundaries(mode);
		Chain(mode);
	}
	std::puts("PASS packet order, publication boundaries, payload integrity, spills, drains and rollover");
}
