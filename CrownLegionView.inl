// Included only after LegionDeviceView's shared pose baker and GPU dispatcher.
// The arena owns this separate immutable roster. It never spawns an ECS actor,
// takes the field roster, or borrows the field camera, clock, HDR or renderer.
#include "Res/fracture_units.hlsli"

namespace CrownCity {
namespace {
constexpr unsigned armySize=1000;
constexpr float archerFallSeconds=2.85f; // LegionDeviceView::Atlas::DressVisual

// Local visual keys only. The same pair is stamped on Outfit and LegionUnit.
constexpr EcsEntity ArmyKey(unsigned i) { return {0x40000001u+i,1u}; }

bool DressArcher(LegionDeviceView::Atlas& atlas,unsigned i,bool townsfolk) {
	const auto key=ArmyKey(i);
	EcsBattlefieldTacticComponent tactic{};
	tactic.role=EcsBattlefieldTacticRole::Archer;
	EcsBattlefieldVoxelVisualComponent visual{};
	visual.role=static_cast<unsigned>(GameplayVoxelActorRole::Adventurer);
	visual.species=EcsVoxelSpecies::Human;
	visual.profession=EcsVoxelProfession::Ranger;
	visual.equipmentMask=townsfolk?0u:CombatPresentedEquipmentMask(0x04u,false);
	// One geometry/clip profile. Human hair-cap bit 5 stays clear and bit 0
	// cancels the ID parity in BattlefieldActorClipVariant. Colour, idle phase
	// and fall variant still follow the individual row.
	const unsigned seed=(i+1u)*747796405u+2891336453u;
	visual.paletteSeed=(seed&~33u)|(key.id&1u);
	if(townsfolk){visual.combatStance=EcsVoxelCombatStance::Townsfolk;visual.profession=EcsVoxelProfession::Civilian;visual.paletteSeed^=(seed>>9)&1u;}
	visual.phaseOffset=std::fmod(float(seed&0xffffu)*.0137f,DirectX::XM_2PI);
	auto palette=LegionRosterPalette(&visual,&tactic);
	palette.tunic={.95f,.59f,.105f,1};
	palette.sleeve={.88f,.82f,.65f,1};
	palette.metal={.95f,.71f,.31f,1};
	if(townsfolk){
		// Wool and linen, each their own.
		static constexpr float cloth[8][3]={{.42f,.24f,.16f},{.22f,.31f,.40f},{.50f,.41f,.24f},{.29f,.36f,.23f},{.55f,.30f,.24f},{.36f,.29f,.38f},{.60f,.52f,.40f},{.25f,.22f,.21f}};
		static constexpr float shirt[4][3]={{.82f,.77f,.66f},{.70f,.62f,.50f},{.58f,.60f,.58f},{.76f,.66f,.52f}};
		const auto& a=cloth[(seed>>7)&7u];const auto& b=shirt[(seed>>13)&3u];
		static constexpr float locks[6][3]={{.13f,.09f,.07f},{.30f,.18f,.10f},{.46f,.24f,.11f},{.68f,.50f,.24f},{.50f,.48f,.45f},{.20f,.15f,.12f}};
		const auto& h=locks[(seed>>17)%6u];
		palette.tunic={a[0],a[1],a[2],1};
		palette.sleeve={b[0],b[1],b[2],1};
		palette.hair={h[0],h[1],h[2],1};
		palette.metal={.34f,.27f,.20f,1};
		// The five who have names are known by what they wear (CrownDays.inl `citizens`):
		// grey hair and a plum shawl; a leather apron; stone dust; the guard's red; flour.
		struct Dress { float hair[3],tunic[3],sleeve[3],trousers[3],leather[3]; };
		static constexpr Dress known[5]={
			{{.80f,.79f,.76f},{.34f,.16f,.30f},{.52f,.42f,.52f},{.24f,.20f,.24f},{.30f,.22f,.18f}},
			{{.55f,.27f,.10f},{.56f,.34f,.15f},{.80f,.72f,.52f},{.28f,.31f,.22f},{.44f,.24f,.10f}},
			{{.10f,.09f,.09f},{.55f,.57f,.58f},{.38f,.41f,.44f},{.33f,.33f,.34f},{.46f,.44f,.40f}},
			{{.20f,.13f,.08f},{.62f,.10f,.08f},{.70f,.71f,.72f},{.16f,.16f,.19f},{.18f,.12f,.09f}},
			{{.88f,.66f,.28f},{.94f,.91f,.82f},{.86f,.62f,.30f},{.46f,.30f,.18f},{.90f,.86f,.76f}}};
		if(i<5u){
			const auto& k=known[i];
			palette.hair={k.hair[0],k.hair[1],k.hair[2],1};
			palette.tunic={k.tunic[0],k.tunic[1],k.tunic[2],1};
			palette.sleeve={k.sleeve[0],k.sleeve[1],k.sleeve[2],1};
			palette.trousers={k.trousers[0],k.trousers[1],k.trousers[2],1};
			palette.leather={k.leather[0],k.leather[1],k.leather[2],1};
			if(i==3u)palette.metal={.74f,.75f,.77f,1};
		}
	}
	return atlas.DressVisual(key,visual,townsfolk?nullptr:&tactic,palette);
}

struct ArmyViewState {
	LegionDeviceView::DeviceState gpu;
	PrimitiveRenderer* owner=nullptr;
	PrimitiveRenderDesc material{};
	bool active=false,townsfolk=false;

	bool Build(ID3D12GraphicsCommandList* cmd,PrimitiveRenderer& renderer) {
		const auto start=std::chrono::steady_clock::now();
		if (!gpu.EnsurePipelines()) return false;
		material=isekai::character::CharacterAtlasMaterial();
		gpu.work.atlasReady=renderer.PrepareCharacterAtlas(cmd,material) ? 1u : 0u;
		if (!gpu.work.atlasReady) {
			std::puts("[CrownArmy] character textures unavailable, using the field palette");
			material={};
		}
		// No projectile slots. The army's actual gameplay owns projectiles.
		LegionDeviceView::Atlas atlas;
		atlas.outfits.reserve(armySize);
		atlas.tints.reserve(armySize*LegionDeviceView::PaletteSize);
		for (unsigned i=0;i<armySize;++i)
			if (!DressArcher(atlas,i,townsfolk)) return false;
		if (!gpu.Publish(cmd,renderer,atlas,0,start)) return false;
		owner=&renderer;
		return true;
	}
};

ArmyViewState& ArmyView() {
	static ArmyViewState state;
	return state;
}

bool ArcherPresent(const SoldierView& row) {
	return row.airborne || row.hp>0.f ||
		(row.maxHp>0.f && row.deadTime>=0.f && row.deadTime<archerFallSeconds);
}

LegionDevice::LegionUnit PoseRow(unsigned i,const SoldierView& row) {
	LegionDevice::LegionUnit unit{};
	const auto key=ArmyKey(i);
	unit.id=key.id;
	unit.generation=key.generation;
	if (!ArcherPresent(row)) {
		// ChooseActor emits an empty packet. Every cascade and the main
		// view skip it without rebuilding the atlas or changing row indices.
		unit.combatFlags=32u;
		return unit;
	}
	unit.role=static_cast<unsigned>(EcsBattlefieldTacticRole::Archer);
	unit.root=row.foot;
	unit.facing=row.facing;
	unit.velocity={row.facing.x*row.speed,row.facing.y*row.speed};
	unit.phase=row.gait;
	unit.hp=row.hp;
	unit.maxHp=row.maxHp;
	if (row.airborne) {
		// Only actual gameplay contact may end Flight. The shader uses the
		// sign of airRemaining and samples the clip from velocity and age.
		unit.airRemaining=1.f;
		unit.airVelocity=row.airVelocity;
		// ChooseActor derives clip phase from (v.y + 18 * t). Remap only
		// that input, so the pose peaks when the solver velocity reaches 0.
		unit.airTime=(std::max)(0.f,row.airTime)*(Fracture::standardGravity/18.f);
	} else if (row.hp<=0.f) {
		unit.deadTime=row.deadTime;
	} else if (row.landingTime>0.f) {
		unit.landingTime=(std::min)(.55f,row.landingTime);
	} else if (row.work) {
		unit.action=row.work;
		unit.actionTime=std::clamp(row.workTime,0.f,1.f);
		unit.actionDuration=1.f;
	} else if (row.actionDuration>0.f) {
		unit.action=static_cast<unsigned>(EcsCombatActionId::EnemyShoot);
		unit.actionTime=std::clamp(row.actionTime,0.f,row.actionDuration);
		unit.actionDuration=row.actionDuration;
	} else {
		unit.stun=std::clamp(row.hitFlash,0.f,.18f)*(.52f/.18f);
	}
	return unit;
}
} // namespace

float TownWorkSeconds(unsigned work) {
	return work<std::size(LegionDeviceView::townWorks) && LegionDeviceView::townWorks[work].clip ? LegionDeviceView::TownClipSeconds(work) : 1.f;
}
TownsfolkGait MeasureTownsfolkGait() {
	BattlefieldVoxelPoseSample m{};
	ConfigureBattlefieldVoxelLocomotionClipMetrics(CubeRigV2AnimationSet::Ambient,m.ambientLocomotion,0,m);
	return {m.walkCycleDistance,m.walkCycleDistance/(std::max)(.01f,m.walkCycleDuration),
		m.runCycleDistance,m.runCycleDistance/(std::max)(.01f,m.runCycleDuration)};
}

bool PrepareArmy(ID3D12GraphicsCommandList* cmd,PrimitiveRenderer& renderer,const SoldierView* rows,
	unsigned count,DirectX::XMFLOAT3 eye,float clock,bool townsfolk) {
	auto& state=ArmyView();
	auto& gpu=state.gpu;
	state.active=false;
	if (!count) return true;
	if (!cmd || !rows || count!=armySize || !GetD3D12CommandRecordingSerial() ||
		!IsD3D12ActiveMainRecordingList(cmd) || IsDirect3DDeviceRemoved()) return false;
	if (std::none_of(rows,rows+count,ArcherPresent)) return true;
	if (state.owner!=&renderer || state.townsfolk!=townsfolk || gpu.work.actors!=count || gpu.slots.size()!=GetD3D12CommandSlotCount()) {
		LegionDeviceView::ResetState(gpu);
		state.owner=nullptr;
		state.townsfolk=townsfolk;
		if (!state.Build(cmd,renderer)) {
			LegionDeviceView::ResetState(gpu);
			std::puts("[CrownArmy] could not prepare the field animation atlas");
			return false;
		}
	}
	if (!renderer.PrepareGpuPrimitiveInstances(cmd,DXGI_FORMAT_R16G16B16A16_FLOAT,
		FrameBuffer::DepthViewFormat,DXGI_FORMAT_UNKNOWN,state.material,gpu.work.materialFlags) ||
		!gpu.BeginSlot(cmd) || gpu.selected) return false;
	// One contiguous upload, consumed once by SelectPoses. The selected GPU
	// packets feed every cascade and the camera without another CPU copy.
	const auto upload=UploadManager::AllocateTransient(count*sizeof(LegionDevice::LegionUnit),256);
	if (!upload) return false;
	for (unsigned i=0;i<count;++i) {
		const auto row=PoseRow(i,rows[i]);
		std::memcpy(upload.cpuAddress+i*sizeof(row),&row,sizeof(row));
	}
	gpu.work.camera=eye;
	gpu.work.seconds=clock;
	SetGpuMarker(cmd,L"Crown | field poses");
	gpu.SelectPoses(upload.gpuAddress,0);
	state.active=true;
	return true;
}

bool ShadowArmy(const ShadowRenderContext& ctx,PrimitiveRenderer& renderer,unsigned cascade) {
	auto& state=ArmyView();
	return !state.active || (state.owner==&renderer && cascade==ctx.cascadeIndex &&
		LegionDeviceView::DrawShadowFor(state.gpu,ctx,renderer)!=0);
}

bool DrawArmy(const RenderFrameContext& ctx,PrimitiveRenderer& renderer) {
	auto& state=ArmyView();
	return !state.active || (state.owner==&renderer &&
		LegionDeviceView::DrawMainFor(state.gpu,ctx,renderer,state.material,ctx.mainViewFrustumCullingEnabled)!=0);
}

void EndArmy() {
	auto& state=ArmyView();
	LegionDeviceView::ShutdownState(state.gpu);
	state.owner=nullptr;
	state.active=false;
	state.material={};
}
} // namespace CrownCity
