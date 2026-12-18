#pragma once

#include "graphics/host_gpu/renderer/pipeline/shaderPrecompile.h"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Libs::Graphics::PredictGraphics {

inline constexpr size_t MaxJobs = 64;
inline constexpr size_t MaxFamilyJobs = 16;
inline constexpr uintmax_t PrivateLimit = 128ull << 20;
inline std::filesystem::path private_path;

inline bool Enabled(const char* name) {
	const auto* value = std::getenv(name);
	return value && std::string_view(value) == "1";
}

inline bool Active() {
	static const bool enabled = Enabled("FUSION_PREDICT_GRAPHICS") || Enabled("FUSION_PREDICT_LEARN");
	return enabled;
}

// Only called on the first encounter of a record. Allow one final complete frame rather
// than truncate it. JournalWriter flushes each frame before the next append.
inline bool CanAppend() {
	if (private_path.empty()) return true;
	std::error_code ec;
	return std::filesystem::file_size(private_path, ec) < PrivateLimit && !ec;
}

struct Target {
	uint64_t shader {};
	uint64_t pipeline {}; // zero only for historical traces without record keys
};

inline std::vector<Target> ReadTargets(const std::filesystem::path& file) {
	std::error_code ec;
	if (std::filesystem::file_size(file, ec) > 65536 || ec) return {};
	std::ifstream input(file);
	std::vector<Target> result;
	std::string line;
	if (!std::getline(input, line) || !line.starts_with("shader_hash,pipeline_key")) return {};
	auto parse = [](const char* p, uint64_t& value) {
		const auto r = std::from_chars(p, p + 16, value, 16);
		return r.ec == std::errc() && r.ptr == p + 16;
	};
	while (std::getline(input, line) && result.size() < 256) {
		Target t;
		if (line.size() < 33 || line[16] != ',' || (line.size() > 33 && line[33] != ',') ||
		    !parse(line.data(), t.shader) || !parse(line.data() + 17, t.pipeline) || !t.shader) continue;
		result.push_back(t);
	}
	return result;
}

inline bool Load(const std::filesystem::path& file, uint64_t device, uintmax_t limit, Precompile::Journal& j) {
	std::error_code ec;
	if (!std::filesystem::exists(file, ec)) return !ec;
	if (std::filesystem::file_size(file, ec) > limit || ec) return false;
	j = Precompile::ReadJournal(file, device);
	return j.found && !j.foreign && !j.torn && !j.rejected;
}

// The prediction file contains priorities only. All code and pipeline state must come
// from actual validated records. Never pair arbitrary stages or invent permutations.
inline Precompile::Journal Select(Precompile::Journal& all, const std::vector<Target>& targets) {
	std::unordered_map<uint64_t, uint64_t> shaders;
	for (auto& stage: all.stages) {
		if (!stage.code.empty() && stage.stage != ShaderType::Compute) shaders.emplace(stage.Key(), stage.shader_hash);
	}
	Precompile::Journal result;
	std::unordered_set<uint64_t> selected, needed;
	std::unordered_map<uint64_t, size_t> family_counts;
	for (auto t: targets) {
		if (selected.size() == MaxJobs) break;
		for (const auto& job: all.pipelines) {
			if (!t.pipeline && family_counts[t.shader] >= MaxFamilyJobs) break;
			if (!job.pixel || !job.vertex[0]) continue;
			const auto ps = shaders.find(job.pixel);
			if (ps == shaders.end() || ps->second != t.shader) continue;
			const auto key = job.Key();
			if (!key || (t.pipeline && key != t.pipeline)) continue;
			bool complete = true;
			for (auto v: job.vertex) if (v && !shaders.contains(v)) complete = false;
			if (!complete || !selected.insert(key).second) continue;
			result.pipelines.push_back(job);
			needed.insert(job.pixel);
			for (auto v: job.vertex) if (v) needed.insert(v);
			if (!t.pipeline) ++family_counts[t.shader];
			if (t.pipeline || selected.size() == MaxJobs) break;
		}
	}
	for (auto& stage: all.stages) {
		if (needed.erase(stage.Key())) result.stages.push_back(std::move(stage));
	}
	return result;
}

inline Precompile::Journal Prepare(const std::filesystem::path& seed, const std::filesystem::path& path,
                                   uint64_t device, std::unique_ptr<Precompile::JournalWriter>& writer,
                                   std::unordered_set<uint64_t>& stages, std::unordered_set<uint64_t>& pipelines) {
	Precompile::Journal local;
	std::error_code ec;
	if (seed == path || std::filesystem::equivalent(seed, path, ec) ||
	    !Load(path, device, PrivateLimit + (16ull << 20), local)) {
		std::fprintf(stderr, "[fusion-predict] refusing invalid or shared private journal\n");
		return {};
	}
	const bool rewrite = Precompile::MigrateBufferTable(local);
	auto output = std::make_unique<Precompile::JournalWriter>();
	if (!output->Open(path, device, local, rewrite)) {
		std::fprintf(stderr, "[fusion-predict] cannot open private journal\n");
		return {};
	}
	private_path = path;
	writer = std::move(output);
	for (const auto& stage: local.stages) stages.insert(stage.Key());
	for (const auto& job: local.pipelines) pipelines.insert(job.Key());

	const auto targets = Enabled("FUSION_PREDICT_GRAPHICS") ?
	    ReadTargets(path.parent_path() / "Fusion-predictions.csv") : std::vector<Target>{};
	Precompile::Journal result;
	if (!targets.empty()) {
		Precompile::Journal base;
		if (Load(seed, device, 256ull << 20, base)) {
			Precompile::MigrateBufferTable(base);
			for (auto& stage: base.stages) local.stages.push_back(std::move(stage));
			for (auto& job: base.pipelines) local.pipelines.push_back(std::move(job));
		} else {
			std::fprintf(stderr, "[fusion-predict] skipping incompatible or damaged read-only seed\n");
		}
        // A second controller session can reach different encounters. Read
        // its journal with the same device and size checks, never append to it.
        const auto prior_path=path.parent_path() / "Fusion-prior.journal";
        std::error_code prior_ec;
        if (std::filesystem::is_regular_file(prior_path,prior_ec) && !prior_ec) {
            Precompile::Journal prior;
            if (Load(prior_path,device,PrivateLimit + (16ull<<20),prior)) {
                Precompile::MigrateBufferTable(prior);
                std::fprintf(stderr, "[fusion-prior] stages=%zu jobs=%zu\n",prior.stages.size(),prior.pipelines.size());
                for(auto& stage:prior.stages) local.stages.push_back(std::move(stage));
                for(auto& job:prior.pipelines) local.pipelines.push_back(std::move(job));
            }
        }
		local.Dedupe();
		result = Select(local, targets);
	}
	std::fprintf(stderr, "[fusion-predict] targets=%zu private=%zu selected=%zu stages=%zu\n",
	             targets.size(), pipelines.size(), result.pipelines.size(), result.stages.size());
	return result;
}

inline void Created(uint64_t key) {
	std::fprintf(stderr, "[fusion-predict-created] key=%016llx\n", static_cast<unsigned long long>(key));
}

// Graphics demand only, after the existing exact-key and SPIR-V handover checks.
// taken includes all successful handovers, irrespective of which worker produced them.
inline void Observe(uint64_t shader, uint64_t key, bool taken) {
	static std::ofstream uses("graphics-use.csv", std::ios::trunc);
	static const bool initialized = bool(uses << "steady_ns,shader_hash,key,taken\n");
	if (!initialized || !uses) return;
	const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
	    std::chrono::steady_clock::now().time_since_epoch()).count();
	char row[96];
	const auto n = std::snprintf(row, sizeof(row), "%lld,%016llx,%016llx,%d\n",
	                             static_cast<long long>(ns), static_cast<unsigned long long>(shader),
	                             static_cast<unsigned long long>(key), int(taken));
	if (n > 0 && static_cast<size_t>(n) < sizeof(row)) uses.write(row, n);
}

} // namespace Libs::Graphics::PredictGraphics
