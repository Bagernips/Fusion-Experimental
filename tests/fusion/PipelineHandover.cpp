#include "graphics/host_gpu/renderer/pipeline/pipelineHandover.h"
#include <array>
#include <cassert>

using namespace Libs::Graphics::PipelineHandover;

struct Entry {
    int id;
    int& destroyed;
    Entry(int id, int& destroyed): id(id), destroyed(destroyed) {}
    Entry(const Entry&) = delete;
    ~Entry() { ++destroyed; }
};

int main() {
    const std::array<uint32_t,3> first{0x07230203, 2, 3};
    const std::array<uint32_t,3> changed{0x07230203, 2, 4};
    Modules<2,24> ledger;
    ledger.Remember(10, first);
    ledger.Remember(11, changed);
    assert(Matches(first, ledger.Find(10)));
    assert(!Matches(first, ledger.Find(11)));
    assert(!Matches({}, {}));
    assert(!Matches(std::span(first).first(2), ledger.Find(10)));
    ledger.Remember(12, first);
    assert(ledger.Find(10).empty());
    assert(Matches(first, ledger.Find(12)));
    Modules<32,16> small;
    small.Remember(41, first);
    small.Remember(42, changed);
    assert(small.Find(41).empty() && Matches(changed, small.Find(42)));
    small.Remember(43, std::array<uint32_t,5>{});
    assert(small.Find(43).empty() && Matches(changed, small.Find(42)));

    int destroyed = 0;
    {
        Bounded<Entry,2,12> queue;
        std::vector<std::unique_ptr<Entry>> removed;
        auto insert = [&](int id, size_t size) {
            auto item=std::make_unique<Entry>(id, destroyed);
            assert(queue.Put(item, size, removed));
            assert(!item && queue.Size()<=2 && queue.Retained()<=12);
        };
        insert(1, 4);
        insert(2, 4);
        insert(3, 4);
        assert(removed.size()==1 && removed[0]->id==1 && !destroyed);
        auto take = [&](int id) {
            return queue.Take([id](const Entry& entry) { return entry.id == id; });
        };
        assert(!take(1) && queue.Size()==2 && queue.Retained()==8);
        auto taken = take(3);
        assert(taken && !take(3) && queue.Retained()==4);
        insert(4, 2);
        insert(5, 12);
        assert(removed.size()==3 && queue.Size()==1 && queue.Retained()==12);
        auto large = std::make_unique<Entry>(6, destroyed);
        assert(!queue.Put(large, 13, removed) && large);
        assert(queue.Size()==1 && !destroyed);
        removed.clear();
        assert(destroyed==3);
    }
    assert(destroyed==6);
}
