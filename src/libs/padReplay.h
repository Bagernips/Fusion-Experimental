#pragma once

#include "libs/padData.h"
#include "libs/padInputTrace.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <vector>

namespace Libs::Controller::PadReplay {

enum class Api : uint8_t { State = 1, History = 2, Connection = 3, End = 255 };

// The tape is little-endian and uses the guest's zero-filled 120-byte PadData ABI.
struct Record {
	uint32_t flip;
	Api api;
	uint8_t count, requested, reserved;
	uint64_t poll_us;
};
static_assert(sizeof(Record) == 16 && offsetof(Record, poll_us) == 8);
static constexpr char Magic[] = "FPAD0001";

[[noreturn]] inline void Fail(const char* reason) {
	std::fprintf(stderr, "[pad-replay] error=%s\n", reason);
	std::fflush(stderr);
	std::_Exit(EXIT_FAILURE);
}

class Tape {
public:
	Tape(const char* record, const char* replay, const PadData& initial): m_initial(initial) {
		if (record && replay) Fail("record and replay are mutually exclusive");
		if (record) {
			m_writer = std::fopen(record, "wbx");
			if (!m_writer) Fail("cannot create a new recording");
			Write(Magic, 8);
			Write(&m_initial, sizeof(m_initial));
			std::fprintf(stderr, "[pad-replay] mode=record version=1 port=1 file=%s\n", record);
		} else {
			Load(replay);
			std::fprintf(stderr, "[pad-replay] mode=replay version=1 port=1 file=%s end_flip=%u polls=%llu\n",
			             replay, m_end, static_cast<unsigned long long>(m_polls));
		}
	}

	bool Replaying() const { return m_replay; }

	void Flip() {
		std::lock_guard lock(m_mutex);
		if (m_finished) return;
		++m_flip;
		if (m_replay && m_flip == m_end) {
			// Account for the final frame even if the guest never called one of the APIs there.
			for (auto& lane: m_lanes) Advance(lane);
			std::fprintf(stderr, "[pad-replay] eof flip=%u holds=%llu skipped_polls=%llu skipped_changed_polls=%llu\n",
			             m_flip, static_cast<unsigned long long>(m_holds), static_cast<unsigned long long>(m_skips),
			             static_cast<unsigned long long>(m_skipped_changes));
			std::fflush(stderr);
		}
	}

	void Finish() {
		std::lock_guard lock(m_mutex);
		if (m_finished) return;
		m_finished = true;
		if (m_writer) {
			const Record end {m_flip + 1, Api::End, 0, 0, 0, 0};
			Write(&end, sizeof(end));
			if (std::fclose(m_writer) != 0) Fail("recording flush failed");
			m_writer = nullptr;
			std::fprintf(stderr, "[pad-replay] saved end_flip=%u polls=%llu\n", end.flip,
			             static_cast<unsigned long long>(m_polls));
		} else if (m_flip < m_end) {
			std::fprintf(stderr, "[pad-replay] incomplete flip=%u end_flip=%u\n", m_flip, m_end);
		}
		std::fflush(stderr);
	}

	void Capture(Api api, uint8_t requested, const PadData* states, uint8_t count, uint64_t now) {
		std::lock_guard lock(m_mutex);
		if (m_finished) return;
		const Record record {m_flip, api, count, requested, 0, now};
		Write(&record, sizeof(record));
		Write(states, sizeof(*states) * count);
		++m_polls;
	}

	int Read(Api api, unsigned requested, PadData* out, uint64_t now) {
		std::lock_guard lock(m_mutex);
		auto& lane = m_lanes[static_cast<unsigned>(api) - 1];
		Advance(lane);
		if (lane.next < lane.events.size() && lane.events[lane.next].record.flip == m_flip) {
			auto& event = lane.events[lane.next];
			// A smaller request retains the rest of the guest's original batch for its next read.
			const unsigned count = std::min<unsigned>(requested, event.record.count - lane.offset);
			for (unsigned i = 0; i < count; ++i) {
				out[i] = event.states[lane.offset++];
				lane.last = out[i];
				out[i].timestamp = Timestamp(out[i].timestamp, event.record.poll_us, now);
				if (PadInputTrace::Enabled()) Observe(api, lane, out[i]);
			}
			lane.last_poll = event.record.poll_us;
			if (lane.offset == event.record.count) { ++lane.next; lane.offset = 0; }
			return static_cast<int>(count);
		}
		++m_holds;
		out[0] = lane.last;
		out[0].timestamp = Timestamp(out[0].timestamp, lane.last_poll, now);
		if (PadInputTrace::Enabled()) Observe(api, lane, out[0]);
		return 1;
	}

private:
	struct Event { Record record; std::vector<PadData> states; };
	struct Lane {
		std::vector<Event> events;
		size_t next = 0;
		unsigned offset = 0;
		PadData last {};
		uint64_t last_poll = 0;
		std::array<uint8_t, 10> observed_controls {};
		bool observed = false, observed_connected = false;
	};

	void Observe(Api api, Lane& lane, const PadData& state) const {
		static_assert(offsetof(PadData, analog_buttons_r2) == 9);
		if (lane.observed && lane.observed_connected == state.connected &&
		    std::memcmp(lane.observed_controls.data(), &state, lane.observed_controls.size()) == 0) return;
		std::memcpy(lane.observed_controls.data(), &state, lane.observed_controls.size());
		lane.observed = true;
		lane.observed_connected = state.connected;
		std::fprintf(stderr, "[pad-delivered] flip=%u api=%u connected=%d buttons=0x%x sticks=%u,%u,%u,%u triggers=%u,%u\n",
		             static_cast<unsigned>(m_flip), static_cast<unsigned>(api), int(state.connected), state.buttons,
		             state.left_stick_x, state.left_stick_y, state.right_stick_x, state.right_stick_y,
		             state.analog_buttons_l2, state.analog_buttons_r2);
	}

	void Advance(Lane& lane) {
		while (lane.next < lane.events.size() && lane.events[lane.next].record.flip < m_flip) {
			auto& e = lane.events[lane.next++];
			++m_skips;
			for (unsigned i = lane.offset; i < e.record.count; ++i) {
				PadData sample = e.states[i];
				sample.timestamp = lane.last.timestamp;
				if (std::memcmp(&lane.last, &sample, sizeof(sample)) != 0) ++m_skipped_changes;
				lane.last = e.states[i];
			}
			lane.offset = 0;
			lane.last_poll = e.record.poll_us;
		}
	}

	// Preserve repeated timestamps and sample ordering. Keep a sample's recorded age whenever the
	// replay process clock allows, including historical samples read after a newer instantaneous poll.
	uint64_t Timestamp(uint64_t source, uint64_t poll, uint64_t now) {
		if (!source) return 0;
		auto next = m_timestamps.lower_bound(source);
		if (next != m_timestamps.end() && next->first == source) return next->second;
		const uint64_t age = poll >= source ? poll - source : 0;
		uint64_t adjusted = now > age ? now - age : 0;
		if (next != m_timestamps.end()) adjusted = std::min(adjusted, next->second);
		if (next != m_timestamps.begin()) adjusted = std::max(adjusted, std::prev(next)->second);
		return m_timestamps.emplace_hint(next, source, adjusted)->second;
	}

	void Write(const void* data, size_t size) {
		if (std::fwrite(data, 1, size, m_writer) != size) Fail("recording write failed");
	}

	static void ReadBytes(std::FILE* file, void* data, size_t size) {
		if (std::fread(data, 1, size, file) != size) Fail("truncated tape or missing footer");
	}

	static void ReadState(std::FILE* file, PadData& state) {
		std::array<unsigned char, sizeof(PadData)> bytes;
		ReadBytes(file, bytes.data(), bytes.size());
		if (bytes[offsetof(PadData, connected)] > 1 || bytes[offsetof(PadData, touch_data)] > 2)
			Fail("invalid guest pad state");
		std::memcpy(&state, bytes.data(), bytes.size());
	}

	void Load(const char* path) {
		auto* file = std::fopen(path, "rb");
		if (!file) Fail("cannot open replay");
		char magic[8];
		ReadBytes(file, magic, sizeof(magic));
		if (std::memcmp(magic, Magic, sizeof(magic)) != 0) Fail("unrecognized tape format");
		ReadState(file, m_initial);
		for (auto& lane: m_lanes) lane.last = m_initial;
		uint32_t previous = 0;
		uint64_t size = 0;
		for (;;) {
			Record record;
			ReadBytes(file, &record, sizeof(record));
			if (record.flip < previous || record.reserved) Fail("invalid flip order or record flags");
			if (record.api == Api::End) {
				if (record.flip <= previous || !m_polls || record.count || record.requested || record.poll_us ||
				    std::fgetc(file) != EOF || std::ferror(file)) Fail("invalid footer or trailing data");
				m_end = record.flip;
				break;
			}
			const auto api = static_cast<unsigned>(record.api);
			if (api < 1 || api > 3 || !record.count || record.count > record.requested || record.requested > 64 ||
			    (record.api != Api::History && record.requested != 1)) Fail("invalid poll header");
			size += sizeof(Record) + sizeof(PadData) * record.count;
			if (size > (512ull << 20)) Fail("tape exceeds size limit");
			Event event {record, std::vector<PadData>(record.count)};
			for (auto& state: event.states) ReadState(file, state);
			m_lanes[api-1].events.push_back(std::move(event));
			previous = record.flip;
			++m_polls;
		}
		std::fclose(file);
		m_replay = true;
	}

	std::mutex m_mutex;
	std::array<Lane, 3> m_lanes;
	std::map<uint64_t, uint64_t> m_timestamps;
	PadData m_initial {};
	std::FILE* m_writer = nullptr;
	uint64_t m_polls = 0, m_skips = 0, m_skipped_changes = 0, m_holds = 0;
	uint32_t m_flip = 0, m_end = 0;
	bool m_finished = false, m_replay = false;
};

inline std::atomic<Tape*> active {};
inline void RecordFlip() {
	if (auto* tape = active.load(std::memory_order_acquire)) tape->Flip();
}
inline void Finish() {
	if (auto* tape = active.load(std::memory_order_acquire)) tape->Finish();
}
} // namespace Libs::Controller::PadReplay
