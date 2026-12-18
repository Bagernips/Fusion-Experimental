// Standalone differential test. Compile this translation unit (it includes
// the pass to exercise both paths in one process) via test_ir_fold.py.
// The driver links Block, Value, Type, ValueOpcodes and ResolveActiveU32.
#include "graphics/shader/recompiler/ir/passes/ConstantPropagation.cpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

#ifdef NDEBUG
#error Enable assertions when running the differential test
#endif

namespace Common {
void DbgExitIfHandler(const char* expr, const char* file, int line) {
	std::fprintf(stderr, "%s(%d) failed %s\n", file, line, expr);
	std::abort();
}
} // namespace Common

namespace {
using namespace Libs::Graphics::ShaderRecompiler::IR;
using O = ValueOpcode;
using V = Value;

void Populate(Block& block, uint32_t seed, unsigned size) {
	const auto add = [&](O op, std::initializer_list<V> args = {}) {
		return V(&block.AppendNewInst(op, args));
	};
	const V zero(0u), one(1u), lane = add(O::LaneId), active = add(O::GetExec);
	const V index = add(O::BitwiseAnd32, {lane, V(31u)});
	const V ballot = add(O::Ballot, {active});
	const V mask = add(O::CompositeExtractU32x4, {ballot, zero});
	// Cyclic use graph, including recursively projected boolean Phis on wave32.
	const V phi = add(O::Phi);
	phi.Instruction()->SetFlags(Type::U32);
	phi.Instruction()->AddPhiOperand(&block, mask);
	phi.Instruction()->AddPhiOperand(&block, add(O::BitwiseOr32, {phi, mask}));
	const V shift = add(O::ShiftRightLogical32, {phi, index});
	const V bit = add(O::BitwiseAnd32, {shift, one});
	const V test = add(O::INotEqual32, {bit, zero});
	add(O::Reference, {test});
	const V builtin = add(O::GetBuiltin, {V(static_cast<uint32_t>(StageInputKind::PackedAncillary)), zero});
	add(O::BitFieldUExtract, {builtin, V(8u), V(4u)});
	add(O::BitFieldSExtract, {builtin, V(16u), V(9u)});
	const V selected = add(O::SelectU32, {active, lane, one});
	const V resource = add(O::GetBufferResource, {zero, zero, zero, zero});
	add(O::StoreBufferU32, {resource, zero, zero, zero, selected, active});
	add(O::LogicalAnd, {active, add(O::IEqual32, {selected, zero})});
	add(O::SelectU1, {active, test, V(false)});
	add(O::BitCastF32U32, {lane});
	add(O::BitCastF32U32, {lane});
	std::mt19937 rng(seed);
	std::vector<V> pool{zero, one, lane, mask, phi, index, selected};
	for (unsigned i = 0; i < size; ++i) {
		const V a = pool[rng() % pool.size()];
		const V b = pool[rng() % pool.size()];
		switch (rng() % 10u) {
		case 0: pool.push_back(add(O::IAdd32, {a, zero})); break;
		case 1: pool.push_back(add(O::IAdd32, {a, b})); break;
		case 2: pool.push_back(add(O::BitFieldInsert, {a, zero, V(8u), V(6u)})); break;
		case 3: pool.push_back(add(O::BitwiseOr32, {a, b})); break;
		case 4: pool.push_back(add(O::SelectU32, {test, a, b})); break;
		case 5: pool.push_back(add(O::IMul32, {a, one})); break;
		case 6: pool.push_back(add(O::BitwiseAnd32, {a, a})); break;
		case 7: pool.push_back(add(O::ISub32, {a, b})); break;
		case 8: pool.push_back(add(O::BitwiseXor32, {a, b})); break;
		default: pool.push_back(add(O::ShiftLeftLogical32, {a, V(3u)})); break;
		}
	}
	uint32_t n = 0;
	for (auto& inst: block) {
		inst.SetDefinition(0, (++n % 3 == 0) ? 1u : n + 17u);
		inst.SetDefinition(1, ~n);
	}
}

void Compare(Block& a, Block& b) {
	assert(a.Instructions().size() == b.Instructions().size());
	std::unordered_map<Inst*, Inst*> paired;
	auto next = b.begin();
	for (auto& inst: a) paired.emplace(&inst, &*next++);
	for (auto& inst: a) {
		auto& other = *paired.at(&inst);
		assert(inst.GetOpcode() == other.GetOpcode());
		assert(inst.Flags<uint64_t>() == other.Flags<uint64_t>());
		assert(inst.Definition(0) == other.Definition(0));
		assert(inst.Definition(1) == other.Definition(1));
		assert(inst.NumArgs() == other.NumArgs());
		assert(inst.NumPhiBlocks() == other.NumPhiBlocks());
		for (size_t i = 0; i < inst.NumArgs(); ++i) {
			const auto arg = inst.Arg(i);
			if (arg.IsImmediate()) assert(arg == other.Arg(i));
			else assert(paired.at(arg.Instruction()) == other.Arg(i).Instruction());
			if (inst.GetOpcode() == O::Phi) assert(inst.PhiBlock(i) == &a && other.PhiBlock(i) == &b);
		}
		assert(inst.UseCount() == other.UseCount());
		for (size_t i = 0; i < inst.UseCount(); ++i) {
			assert(paired.at(inst.Uses()[i].user) == other.Uses()[i].user);
			assert(inst.Uses()[i].operand == other.Uses()[i].operand);
		}
	}
}

// Compare the actual queue order independently of the resulting graph.
// The producer has several users in a different block, one repeated edge,
// a loop back from the Phi and a second root already in its descendants.
template <class Worklist>
std::vector<Inst*> Frontier(const BlockList& blocks, Inst& initial, Inst& next) {
	Worklist work(blocks);
	for (auto* block: blocks)
		for (auto inst = block->begin(); inst != block->end(); ++inst) work.Register(inst);
	work.QueueUsers(initial.Uses());
	work.QueueUsers(next.Uses());
	work.QueueUsers(initial.Uses());
	for (auto id: work.pending) work.Take(id);
	work.pending.clear();
	work.FlushUsers();
	std::vector<Inst*> order;
	for (auto id: work.pending) order.push_back(&*work.Take(id));
	return order;
}

void CheckOrder() {
	Block first, second;
	auto& input = first.AppendNewInst(O::LaneId);
	auto& phi = first.AppendNewInst(O::Phi);
	phi.SetFlags(Type::U32);
	auto& a = second.AppendNewInst(O::IAdd32, {V(&input), V(&input)});
	auto& b = second.AppendNewInst(O::IMul32, {V(&input), V(&phi)});
	auto& c = second.AppendNewInst(O::IAdd32, {V(&a), V(&b)});
	phi.AddPhiOperand(&first, V(&input));
	phi.AddPhiOperand(&second, V(&c));
	auto& d = second.AppendNewInst(O::IAdd32, {V(&c), V(&b)});
	const BlockList blocks{&second, &first, &first};
	const auto expected = Frontier<FoldWorklist>(blocks, input, a);
	assert((expected == std::vector<Inst*>{&a, &b, &phi, &c, &d}));
	assert(Frontier<DenseFoldWorklist>(blocks, input, a) == expected);
	// Detach cross-block edges before either definition list is destroyed.
	for (auto& inst: first) inst.Invalidate();
	for (auto& inst: second) inst.Invalidate();
}

void CheckScope() {
	Block block, external;
	auto& initial = block.AppendNewInst(O::LaneId);
	initial.SetDefinition(0, 17);
	auto& outsider = external.AppendNewInst(O::ReferenceU32, {V(&initial)});
	outsider.SetDefinition(0, 1);
	try {
		DenseFoldWorklist work({&block});
		work.Register(block.begin());
		work.Register(block.begin());
		assert(work.pending.size() == 1);
		work.Take(work.pending.front());
		work.pending.clear();
		work.QueueUsers(initial.Uses());
		work.FlushUsers();
		assert(work.pending.empty());
		throw 1;
	} catch (int) {}
	assert(initial.Definition(0) == 17 && outsider.Definition(0) == 1);
}

template <class Worklist>
double Time(Block& block, uint32_t wave) {
	BlockList blocks{&block};
	const auto begin = std::chrono::steady_clock::now();
	RunConstantPropagation<Worklist>(blocks, wave);
	return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count();
}
} // namespace

int main() {
	CheckScope();
	CheckOrder();
	std::vector<double> old, dense;
	for (unsigned i = 0; i < 68; ++i) {
		Block a, b;
		const auto wave = i & 2u ? 32u : 64u;
		const auto size = i < 4u ? i : 4096u;
		// Alternate construction and execution independently of wave size.
		Populate(i & 4u ? b : a, i, size);
		Populate(i & 4u ? a : b, i, size);
		double x, y;
		if (i & 1u) {
			x = Time<FoldWorklist>(a, wave);
			y = Time<DenseFoldWorklist>(b, wave);
		} else {
			y = Time<DenseFoldWorklist>(b, wave);
			x = Time<FoldWorklist>(a, wave);
		}
		Compare(a, b);
		if (i >= 4) {
			old.push_back(x);
			dense.push_back(y);
		}
	}
	std::ranges::sort(old);
	std::ranges::sort(dense);
	std::printf("68 exact graphs passed. 64 synthetic 4096-op pass timings in us, median baseline %.1f dense %.1f, p95 baseline %.1f dense %.1f\n",
	             (old[31] + old[32]) / 2, (dense[31] + dense[32]) / 2, old[60], dense[60]);
}
