#include "../../GltfOpaqueSubmissionPlan.h"
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <numeric>

namespace {
enum class Alpha { Opaque, Mask, Blend };

void Require(bool condition,const char* message) {
	if (!condition) { std::cerr<<message<<'\n'; std::exit(1); }
}

// Same stable comparison as the legacy renderer, independent of the new key helper.
std::vector<std::size_t> LegacyOrder(const std::vector<GltfForward::ItemKey>& keys,bool sortByKey) {
	std::vector<std::size_t> result(keys.size());
	std::iota(result.begin(),result.end(),std::size_t{0});
	if (sortByKey) std::stable_sort(result.begin(),result.end(),[&](std::size_t a,std::size_t b) {
		const auto& left=keys[a]; const auto& right=keys[b];
		if (left.material!=right.material) return left.material<right.material;
		if (left.skin!=right.skin) return left.skin<right.skin;
		return left.submesh<right.submesh;
	});
	return result;
}
}

int main() {
	for (int flags=0;flags<16;++flags) {
		const bool rigid=(flags&1)!=0,skin=(flags&2)!=0,palette=(flags&4)!=0,probe=(flags&8)!=0;
		Require(GltfForward::CanReuseIdentityPalette(rigid,skin?0:-1,palette,probe)==(flags==1),
			"only rigid draws without a skin, active palette or debug probe may share identity buffers");
	}
	std::uint32_t seed=74191;
	const auto choose=[&](int range) {
		seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
		return static_cast<int>(seed%static_cast<unsigned>(range));
	};
	std::size_t cases=0;
	for (int dataset=0;dataset<4096;++dataset) {
		const auto count=static_cast<std::size_t>(choose(96));
		std::vector<GltfForward::ItemKey> keys;
		std::vector<Alpha> alpha(count,Alpha::Opaque);
		for (std::size_t i=0;i<count;++i) {
			// Include default invalid material ids, MASK, and repeated/equal keys.
			keys.push_back({choose(5)-1,choose(3)-1,choose(7)-1});
			if (choose(2)) alpha[i]=Alpha::Mask;
		}
		for (bool sort:{false,true}) {
			GltfForward::OpaqueSubmissionPlan plan;
			std::size_t classifications=0;
			const auto blend=[&](std::size_t i) { ++classifications; return alpha[i]==Alpha::Blend; };
			const auto key=[&](std::size_t i) { return keys[i]; };
			Require(!plan.Prepared(),"new renderer already classified");
			plan.Prepare(true,count,sort,blend,key);
			Require(plan.Prepared() && plan.Eligible()==(count!=0),"MASK or empty input changed eligibility");
			Require(plan.Order()==LegacyOrder(keys,sort),"camera-invariant order differs from legacy opaque sequence");
			plan.Prepare(true,count,sort,blend,key);
			Require(classifications==count,"warm rigid batch reclassified items");
			if (count) {
				const auto middle=count/2;
				const auto original=alpha[middle];
				alpha[middle]=Alpha::Blend;
				plan.Invalidate();
				plan.Prepare(true,count,sort,blend,key);
				Require(plan.Prepared() && !plan.Eligible() && plan.Order().empty(),"a BLEND item must keep legacy routing");
				alpha[middle]=original;
			}
			plan.Invalidate();
			plan.Prepare(false,count,sort,blend,key);
			Require(plan.Prepared() && !plan.Eligible() && plan.Order().empty(),"animated assets must keep legacy routing");
			plan.Invalidate();
			plan.Prepare(true,count,sort,blend,key);
			Require(plan.Order()==LegacyOrder(keys,sort),"asset invalidation retained stale ordering");
			++cases;
		}
	}
	std::cout<<cases<<" rigid opaque-order fixtures match the original sequence; MASK, BLEND, ties and reload covered; 16 palette gates passed\n";
}
