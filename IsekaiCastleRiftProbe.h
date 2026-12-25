#pragma once

#include "FractureVolume.h"
#include "IsekaiCastleRiftPassage.h"
#include "IsekaiSiegeTestMapId.h"

class EcsWorld;
class PhysicsWorld;

namespace IsekaiCastleRift {
struct ProbeStats {
	std::uint64_t step=0;
	unsigned tested=0, pending=0;
	const char* firstFailure=nullptr;
	std::uint64_t firstOwner=0;
};

// One instance per battle. Supply LOCAL dirty boxes only after their new
// collision has been published. Empty updates service retries and closures.
class Probe {
public:
	bool Update(const EcsWorld& world,const PhysicsWorld& physics,IsekaiSiegeTestMaps::Map map,
		std::uint64_t step,const std::vector<Fracture::Box>& changedLocal={},bool bayEdited=false);
	void Reset() { *this=Probe{}; }
	const std::vector<Passage>& Passages() const { return passages_; }
	const ProbeStats& Stats() const { return stats_; }
private:
	struct Column {
		unsigned wall;
		int index;
		IsekaiCastleMap::Point outside,inside;
		std::uint64_t due=0;
		unsigned retries=0;
		bool open=false;
		std::uint32_t anchor=0; // retained while this physical line is awaiting a retry
	};
	void Invalidate(const std::vector<Fracture::Box>& boxes,bool bayEdited);
	bool Publish();
	IsekaiSiegeTestMaps::Map map_=IsekaiSiegeTestMaps::Map::Original;
	const EcsWorld* world_=nullptr;
	std::uint64_t epoch_=0;
	std::uint32_t nextId_=1;
	std::size_t reviewCursor_=0;
	std::vector<Column> columns_;
	std::vector<Passage> passages_;
	ProbeStats stats_{};
};
} // namespace IsekaiCastleRift
