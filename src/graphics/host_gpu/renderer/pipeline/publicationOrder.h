#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <unordered_map>
#include <utility>

namespace Libs::Graphics {
// Caller owns the mutex and accounts for the lifetime of every returned item.
// Expire by publication, not just key. Taking and then reusing a key must not
// give the old queue item ownership of the new result.
template<class T, size_t Capacity>
class PublicationOrder {
	struct Record { uint64_t key, generation; };
	struct Slot { std::unique_ptr<T> value; uint64_t generation=0; bool protected_once=false; };
	std::unordered_map<uint64_t,Slot> slots;
	std::deque<Record> order;
	uint64_t sequence=0;
	bool protect;
public:
	uint64_t stale=0, recovered=0;
	explicit PublicationOrder(bool generations):protect(generations) {}
	size_t Size() const { return slots.size(); }

	template<class Discard, class Admit = void(*)(T&)>
	void Publish(uint64_t key, std::unique_ptr<T> value, Discard&& discard, Admit admit = [](T&) {}) {
		auto& slot=slots[key];
		if (slot.value) discard(std::move(slot.value));
		admit(*value);
		slot.value=std::move(value);
		slot.generation=++sequence;
		slot.protected_once=false;
		order.push_back({key,sequence});
		if (order.size()<=Capacity) return;
		const auto oldest=order.front();
		order.pop_front();
		const auto it=slots.find(oldest.key);
		if (it==slots.end()) return;
		if (it->second.generation!=oldest.generation) {
			++stale;
			if (protect) {
				it->second.protected_once=true;
				return;
			}
		}
		discard(std::move(it->second.value));
		slots.erase(it);
	}

	std::unique_ptr<T> Take(uint64_t key) {
		auto it=slots.find(key);
		if (it==slots.end()) return nullptr;
		if (it->second.protected_once) ++recovered;
		auto result=std::move(it->second.value);
		slots.erase(it);
		return result;
	}
};
}
