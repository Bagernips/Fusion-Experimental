// Standalone differential fixture. Build alongside IR Value.cpp, Block.cpp and
// opcodes/ValueOpcodes.cpp with the emulator's C++ include paths. Compare stdout
// with worklist disabled, enabled and enabled with verification. Include the
// pass to exercise its internal uniformity solver without exposing a public API.
#include "graphics/shader/recompiler/ir/passes/DeadCodeElimination.cpp"
#include <array>
#include <random>

namespace Common {
[[noreturn]] void DbgExitIfHandler(const char* expr, const char* file, int line) {
	std::fprintf(stderr, "%s:%d: %s\n", file, line, expr);
	std::abort();
}
}

using namespace Libs::Graphics::ShaderRecompiler::IR;
using Op = ValueOpcode;

void Check(bool valid) {
	if (!valid) std::abort();
}

struct Graph {
	std::array<Block, 6> nodes;
	BlockList order;
	BlockConditions conditions;
	~Graph() {
		for (auto& block: nodes)
			for (auto& inst: block) inst.DropArgs();
	}

	// Stable IDs in construction order. Compare the entire instruction stream
	// including the selected source of every rewritten use across processes.
	void Print(uint32_t count) {
		std::unordered_map<const Inst*, size_t> ids;
		for (auto& block: nodes)
			for (auto& inst: block) ids.emplace(&inst, ids.size());
		std::printf("rewritten=%u\n", count);
		for (auto& block: nodes) {
			for (auto& inst: block) {
				std::printf("%u", static_cast<unsigned>(inst.GetOpcode()));
				for (size_t i = 0; i < inst.NumArgs(); ++i) {
					const auto value = inst.Arg(i);
					if (auto* input = value.TryInstruction()) std::printf(" i%zu", ids.at(input));
					else if (value.GetType() == Type::U1) std::printf(" b%d", value.U1());
					else std::printf(" u%u", value.U32());
				}
				std::putchar('\n');
			}
		}
	}
};

void UniformCycle(bool varying) {
	Graph g;
	auto& b = g.nodes.front();
	auto& input = b.AppendNewInst(Op::GetExec);
	auto& root = b.AppendNewInst(Op::ConditionRef, {Value(&input)});
	auto& phi = b.AppendNewInst(Op::Phi);
	phi.SetFlags(Type::U1);
	auto& back = b.AppendNewInst(Op::LogicalNot, {Value(&phi)});
	phi.AddPhiOperand(&b, Value(varying ? &input : &root));
	phi.AddPhiOperand(&b, Value(&back));
	const auto result = UniformConditions({&b});
	Check(result.contains(&root) && !result.contains(&input));
	Check(result.contains(&phi) == !varying && result.contains(&back) == !varying);
}

void Test(unsigned seed) {
	Graph g;
	std::mt19937 rng(seed);
	for (auto& b: g.nodes) g.order.push_back(&b);
	std::shuffle(g.order.begin(), g.order.end(), rng);
	auto& entry = g.nodes.front();
	auto& flag = entry.AppendNewInst(Op::GetExec);
	auto& inverse = entry.AppendNewInst(Op::LogicalNot, {Value(&flag)});
	auto& other = entry.AppendNewInst(Op::GetExec);
	auto& both = entry.AppendNewInst(Op::LogicalAnd, {Value(&flag),Value(&other)});
	auto& vote = entry.AppendNewInst(Op::ConditionRef, {Value(&both)});
	const auto uniform = UniformConditions(g.order);
	Check(uniform.contains(&vote) && !uniform.contains(&both) && !uniform.contains(&inverse));
	Inst* predicates[] = {&flag, &inverse, &other, &both, &vote};
	std::vector<Value> values;
	values.emplace_back(&entry.AppendNewInst(Op::LaneId));
	auto choose = [&] { return values[rng() % values.size()]; };
	for (size_t i = 0; i < 6; ++i) {
		auto& b = g.nodes[i];
		if (i && rng() % 3) g.conditions[&b] = {predicates[rng() % 5]};
		for (unsigned j = 0; j < 20; ++j) {
			const auto lhs = choose();
			const auto rhs = rng() % 2 ? choose() : Value(static_cast<uint32_t>(rng()));
			auto& step = rng() % 3 ?
			    b.AppendNewInst(Op::SelectU32, {Value(predicates[rng() % 5]), lhs, rhs}) :
			    b.AppendNewInst(Op::IAdd32, {lhs, rhs});
			values.emplace_back(&step);
			if (rng() % 12 == 0) b.AppendNewInst(Op::ReferenceU32, {choose()});
		}
	}
	auto& last = g.nodes.back();
	auto& phi = last.AppendNewInst(Op::Phi);
	phi.SetFlags(Type::U32);
	phi.AddPhiOperand(&entry, values.back());
	auto& next = last.AppendNewInst(Op::SelectU32, {Value(&flag), Value(&phi), choose()});
	phi.AddPhiOperand(&last, Value(&next));
	last.AppendNewInst(Op::ReferenceU32, {Value(&next)});
	last.indirect_target = choose();
	Inst external(Op::ReferenceU32);
	external.SetArg(0, choose());
	g.Print(EliminateMaskedSelects(g.order, g.conditions));
}

int main() {
	UniformCycle(false);
	UniformCycle(true);
	for (unsigned i = 0; i < 256; ++i) Test(i);
	if (UseWorklist() && VerifyWorklist()) {
		Check(demand_checks.checks == 256 && uniform_checks.checks == 258);
		Check(demand_checks.mismatches == 0 && uniform_checks.mismatches == 0);
	}
}

