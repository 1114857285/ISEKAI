#pragma once

#include <algorithm>
#include <cstddef>
#include <tuple>
#include <vector>

namespace GltfForward {

struct ItemKey {
	int material;
	int skin;
	int submesh;
};

inline bool KeyLess(const ItemKey& a,const ItemKey& b) {
	return std::tie(a.material,a.skin,a.submesh)<std::tie(b.material,b.skin,b.submesh);
}

inline bool CanReuseIdentityPalette(bool rigidOpaque,int skinIndex,bool hasActivePalette,bool hasBoneProbe) {
	return rigidOpaque && skinIndex<0 && !hasActivePalette && !hasBoneProbe;
}

// Alpha MASK writes depth like other non-BLEND items and belongs to the
// authored opaque order. A single BLEND item keeps the entire legacy lane.
class OpaqueSubmissionPlan {
public:
	template<class IsBlend,class ReadKey>
	void Prepare(bool rigid,std::size_t itemCount,bool sortByKey,IsBlend isBlend,ReadKey readKey) {
		if (mPrepared) return;
		mPrepared=true;
		if (!rigid || !itemCount) return;
		for (std::size_t i=0;i<itemCount;++i) if (isBlend(i)) return;
		mOrder.reserve(itemCount);
		for (std::size_t i=0;i<itemCount;++i) mOrder.push_back(i);
		if (sortByKey) std::stable_sort(mOrder.begin(),mOrder.end(),[&](std::size_t a,std::size_t b) {
			return KeyLess(readKey(a),readKey(b));
		});
	}

	void Invalidate() { mOrder.clear(); mPrepared=false; }
	bool Prepared() const { return mPrepared; }
	bool Eligible() const { return !mOrder.empty(); }
	const std::vector<std::size_t>& Order() const { return mOrder; }

private:
	std::vector<std::size_t> mOrder;
	bool mPrepared=false;
};

} // namespace GltfForward
