// Compiled in Scene.cpp after the production voxel/attachment builders.
// No CPU tick is required for an individual unit, attachment, body or shot.
#include "LegionDeviceView.h"
#include "CrownLegionView.h"
#include "CubeRigImpactClips.h"
#include "Res/legion_device_view_types.hlsli"
#include "UploadManager.h"
#include <wrl/client.h>

// These existing builders live just below the battlefield submission. Reuse
// their exact meshes, color choices and sockets without duplicating dimensions.
static void AppendProjectileVoxelArrowInstances(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&,
	EcsCombatFaction,EcsEntity,float,bool);
static void AppendProjectileMagicCoreInstances(const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&,
	EcsCombatFaction,EcsProjectileKind,EcsEntity);
bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace LegionDeviceView {
namespace {
using Lod = BattlefieldVoxelAnimationLod;
using Role = EcsBattlefieldTacticRole;
using Action = EcsCombatActionId;
using Anim = CubeRigV2AnimationSet;
using Impact = isekai::character::ImpactSide;
static_assert(uint(Impact::Unknown)==0 && uint(Impact::Front)==1 && uint(Impact::Right)==2 &&
	uint(Impact::Back)==3 && uint(Impact::Left)==4);
using Counts = std::array<uint,kPrimitiveMeshKindCount>;
using Bin = StaticWorldGpuBatch::Bin;
static_assert(sizeof(Bin) == 48 && sizeof(PrimitiveInstanceData) == 208);
static_assert(uint(Action::EnemyShoot)==11 && uint(Action::HitReact)==12 && uint(Action::Dead)==13 &&
	uint(Action::EnemyRetreatSlash)==18 && uint(EcsProjectileKind::EliteBurstArrow)+1 == ShotKinds);

struct Work {
	DirectX::XMFLOAT3 camera; float seconds;
	uint actors, shots, bins, materialFlags;
	uint atlasReady, stainFlag, view, clear;
	float projectionScale, guardBand; uint useFrustum, motionStride;
	DirectX::XMFLOAT4X4 worldToClip;
	DirectX::XMFLOAT3 sight; float clearTo;
};
static_assert(sizeof(Work)==144);
constexpr float Cycle = DirectX::XM_2PI;
static_assert(CharacterShieldDefense::kContactPulseSeconds == .18f);

// Tracer colors go through the actual CPU dress/rig builder once, just as
// in PrepareBattlefieldGpuFarProfile. Stable colors (e.g. eye whites) are
// kept as literals, and the three derived face inks vary with the wearer.
const BattlefieldVoxelVisualPalette tracer{
	{16,0,0,1},{17,0,0,1},{18,0,0,1},{19,0,0,1},{20,0,0,1},{21,0,0,1},
	{22,0,0,1},{23,0,0,1},{24,0,0,1},{25,0,0,1},{26,0,0,1}
};
std::array<float4,PaletteSize> WearerColors(const BattlefieldVoxelVisualPalette& palette) {
	const auto colors = PackBattlefieldGpuPalette(palette);
	static_assert(BattlefieldGpuVisualRig::PaletteCount+3 == PaletteSize);
	std::array<float4,PaletteSize> tints{};
	std::copy(colors.begin(),colors.end(),tints.begin());
	const auto& s=palette.skin;
	const auto& h=palette.hair;
	tints[11] = {(std::max)(.055f,h.x*.42f+s.x*.18f),(std::max)(.05f,h.y*.42f+s.y*.18f),
		(std::max)(.045f,h.z*.42f+s.z*.18f),1.f};
	tints[12] = {s.x*.95f,s.y*.91f,s.z*.87f,1.f};
	tints[13] = {s.x*.80f,s.y*.83f,s.z*.79f,1.f};
	return tints;
}

Style ReadStyle(const PrimitiveDirectInstanceDesc& part, EcsVoxelSpecies species,
	uint mask, bool compact, size_t count, bool shot) {
	Style s{part.color,part.metallic,part.roughness,part.alpha,(std::max)(.01f,part.textureTiling),
		uint(part.kind),PaletteSize,part.materialFlags,0,part.partId,0};
	if (shot) return s;
	static const auto markers=WearerColors(tracer);
	if (s.color.x >= 2.f) {
		for (uint i=0;i<PaletteSize;++i) {
			const auto& m = markers[i];
			if (std::fabs(m.x-s.color.x)<.0001f && std::fabs(m.y-s.color.y)<.0001f &&
				std::fabs(m.z-s.color.z)<.0001f) { s.tint=i; break; }
		}
	}
	s.weapon=BattlefieldVoxelPartReceivesWeaponBlood(mask,part.partId,count);
	using namespace isekai::character;
	const auto surface=part.kind==PrimitiveMeshKind::SiegeQuiverShell ||
		part.partId==siege_quiver::kHarnessPart || part.partId==siege_quiver::kHarnessPart+1u ?
		Surface::Leather : CharacterPartSurface(part.kind,part.partId,species,mask,compact,part.roughness);
	if (surface!=Surface::Flat) {
		s.roughness=SurfaceRoughness(surface);
		s.metallic=SurfaceMetallic(surface);
		if (!compact) {
			s.atlasFlags = SurfaceFlags(surface) | PaintPieceFlags(BaseGarmentPaint(surface,part.partId));
			if (IsAuthoredClothPanel(surface,part.partId)) s.atlasFlags |= PrimitiveMaterialFlag_CharacterPanelUv;
			if (part.kind==PrimitiveMeshKind::Cylinder) s.atlasFlags |= PrimitiveMaterialFlag_CharacterCylinderUv;
		}
	}
	return s;
}

struct Profile {
	uint clips=0;
	float idleCycle=Cycle/1.2f, guardCycle=Cycle/1.2f;
	Counts peak{};
};

// Use the native clip resolver rather than assuming a clip's ordinal is a
// direction. Staff has four different falls; other families can share tracks.
// Store the four canonical directions in the existing four defeat slots.
uint DefeatSlot(Anim set, uint source, uint variant) {
	using isekai::character::AuthoredDefeatClip;
	const char* path=AuthoredDefeatClip(set,Impact(source),variant);
	for (uint i=0;i<4;++i)
		if (std::strcmp(path,AuthoredDefeatClip(set,Impact(i+1u),0u))==0) return i;
	return 0;
}

uint CanonicalMotion(Anim set, uint motion) {
	if (motion>=Fall0 && motion<Fall0+4u)
		return Fall0+DefeatSlot(set,motion-Fall0+1u,0u);
	if (motion>=RecoverRight && motion<RecoverRight+3u) {
		const uint slot=DefeatSlot(set,motion-RecoverRight+2u,0u);
		return slot ? RecoverRight+slot-1u : Recover;
	}
	if (motion>=HitRight && motion<HitRight+3u) {
		using isekai::character::AuthoredImpactClip;
		const auto* path=AuthoredImpactClip(set,Impact(motion-HitRight+2u));
		const auto* front=AuthoredImpactClip(set,Impact::Front);
		if (!path || (front && std::strcmp(path,front)==0)) return uint(Action::HitReact);
	}
	return motion;
}

// AI_NAV_TOWN_WORK. What people of a town do with their hands: the farming, axe and gesture
// clips of the library, in the slots of the fighting that they never do, each with its tool.
enum class Tool : uint { None, Hoe, Bucket, Axe, Pick, Hammer, Box, Barrow, Mug };
struct TownWork { const char* clip; float from, to; Tool tool; };
constexpr TownWork townWorks[19]={
	{},{"lib_farming_pack_dig_and_plant_seeds",0,1,Tool::Hoe},{"lib_farming_pack_watering",0,1,Tool::Bucket},{"lib_farming_pack_pull_plant",0,1,Tool::None},
	{"lib_pro_melee_axe_pack_standing_melee_attack_downward",0,1,Tool::Axe},{"lib_pro_melee_axe_pack_standing_melee_attack_downward",0,1,Tool::Pick},
	{"lib_pro_melee_axe_pack_standing_melee_attack_downward",.12f,.86f,Tool::Hammer},{"lib_farming_pack_holding_walk",0,1,Tool::Box},
	{"lib_farming_pack_kneeling_idle",0,1,Tool::None},{"lib_gestures_pack_basic_happy_hand_gesture",0,1,Tool::None},{"lib_gestures_pack_basic_angry_gesture",0,1,Tool::None},
	{"lib_gestures_pack_basic_head_nod_yes",0,1,Tool::None},{},{},{"lib_gestures_pack_basic_shaking_head_no",0,1,Tool::None},{"lib_farming_pack_holding_idle",0,1,Tool::Box},
	{"lib_male_drunk_pack_drunk_idle",0,1,Tool::Mug},{"lib_farming_pack_wheelbarrow_walk",0,1,Tool::Barrow},{"lib_breakdance_pack_brooklyn_uprock",0,1,Tool::None}};
bool DoesTownWork(const EcsBattlefieldVoxelVisualComponent& visual,uint motion) {
	return visual.combatStance==EcsVoxelCombatStance::Townsfolk && motion<std::size(townWorks) && townWorks[motion].clip;
}
int TownClip(uint motion) {
	const auto& rows=CubeRigLibrary::Catalog();
	for (size_t i=0;i<rows.size();++i) if (rows[i].id==townWorks[motion].clip) return int(i);
	return -1;
}
float TownClipSeconds(uint motion) {
	const int row=TownClip(motion);
	return row<0 ? 1.f : CubeRigLibrary::Catalog()[row].duration*(townWorks[motion].to-townWorks[motion].from);
}
void AppendTool(Tool tool) {
	using namespace DirectX;
	const auto put=[&](FXMMATRIX frame,XMFLOAT3 at,XMFLOAT3 size,XMFLOAT4 color,float rough,float metal=0.f) {
		PrimitiveDirectInstanceDesc d;
		d.kind=PrimitiveMeshKind::Cube; d.color=color; d.roughness=rough; d.metallic=metal; d.partId=990u;
		XMStoreFloat4x4(&d.world,XMMatrixScaling(size.x,size.y,size.z)*XMMatrixTranslation(at.x,at.y,at.z)*frame);
		gBattlefieldVoxelRigInstances.push_back(d);
	};
	const XMFLOAT4 wood{.34f,.21f,.11f,1}, iron{.33f,.34f,.36f,1}, plank{.45f,.30f,.16f,1};
	const XMMATRIX grip=XMLoadFloat4x4(&gTownWork.grip);
	const XMVECTOR r=XMLoadFloat4x4(&gTownWork.right).r[3], l=XMLoadFloat4x4(&gTownWork.left).r[3];
	switch (tool) {
	case Tool::Hoe: put(grip,{0,.28f,.02f},{.045f,1.34f,.045f},wood,.8f); put(grip,{0,.94f,-.10f},{.20f,.035f,.24f},iron,.45f,.7f); break;
	case Tool::Axe: put(grip,{0,.22f,.02f},{.05f,1.0f,.05f},wood,.8f); put(grip,{0,.66f,-.10f},{.045f,.17f,.24f},iron,.4f,.8f); break;
	case Tool::Pick: put(grip,{0,.22f,.02f},{.05f,1.0f,.05f},wood,.8f); put(grip,{0,.70f,.02f},{.05f,.06f,.66f},iron,.45f,.7f); break;
	case Tool::Hammer: put(grip,{0,.10f,.02f},{.045f,.62f,.045f},wood,.8f); put(grip,{0,.42f,.02f},{.11f,.12f,.24f},iron,.4f,.8f); break;
	case Tool::Bucket: put(XMMatrixTranslationFromVector(r),{0,-.26f,.02f},{.25f,.26f,.25f},plank,.85f); put(XMMatrixTranslationFromVector(r),{0,-.06f,.02f},{.24f,.02f,.02f},iron,.5f,.7f); break;
	case Tool::Mug: put(XMMatrixTranslationFromVector(r),{0,.05f,.06f},{.10f,.14f,.10f},plank,.7f); break;
	case Tool::Box: {
		const XMMATRIX chest=XMMatrixTranslation(gTownWork.box.x,gTownWork.box.y,gTownWork.box.z);
		put(chest,{0,0,0},{.44f,.30f,.34f},plank,.85f); put(chest,{0,.13f,0},{.46f,.05f,.36f},wood,.85f); put(chest,{0,-.13f,0},{.46f,.05f,.36f},wood,.85f);
		break;
	}
	case Tool::Barrow: {
		// A shaft runs from each hand down to the axle; the wheel is on the ground, y=0 of this frame.
		const XMVECTOR hands=(r+l)*.5f;
		const float high=XMVectorGetY(hands)-.07f, back=XMVectorGetZ(hands), reach=1.22f, radius=.25f;
		const XMVECTOR axle=XMVectorSet(XMVectorGetX(hands),radius,back+reach,1);
		for (int k=0;k<2;++k) {
			const XMVECTOR from=XMVectorSetW((k?r:l)+XMVectorSet(0,-.07f,0,0),1), side=XMVectorSet(XMVectorGetX((k?r:l)-hands)>0 ? .15f : -.15f,0,0,0);
			const XMVECTOR to=axle+side, along=XMVector3Normalize(to-from);
			XMMATRIX beam=XMMatrixIdentity(); beam.r[2]=along; beam.r[0]=XMVector3Normalize(XMVector3Cross(XMVectorSet(0,1,0,0),along));
			beam.r[1]=XMVector3Cross(along,beam.r[0]); beam.r[3]=XMVectorSetW((from+to)*.5f,1);
			put(beam,{0,0,-.05f},{.05f,.05f,XMVectorGetX(XMVector3Length(to-from))+.14f},wood,.8f);
			const XMVECTOR leg=from+(to-from)*.40f;
			put(XMMatrixTranslationFromVector(leg),{0,-.5f*XMVectorGetY(leg)+.03f,0},{.05f,XMVectorGetY(leg)-.10f,.05f},wood,.8f);
		}
		const float dip=std::atan2(high-radius,reach);
		const XMMATRIX tray=XMMatrixRotationX(dip*.6f)*XMMatrixTranslationFromVector(XMVectorSet(XMVectorGetX(hands),high+(radius-high)*.58f+.13f,back+reach*.56f,1));
		put(tray,{0,0,0},{.46f,.17f,.62f},plank,.85f); put(tray,{0,.11f,0},{.38f,.12f,.50f},{.36f,.20f,.14f,1},.95f);
		for (int k=0;k<6;++k) put(XMMatrixRotationX(k*XM_PI/6)*XMMatrixTranslationFromVector(axle),{0,0,0},{.07f,radius*2.f,radius*2.f*.268f},wood,.8f);
		put(XMMatrixTranslationFromVector(axle),{0,0,0},{.36f,.05f,.05f},iron,.5f,.7f); break;
	}
	default: break;
	}
}

// Temporary CPU scratch exists only at roster/asset revision changes.
// Orders in all three tables are immutable and keyed by dense unit index.
struct Atlas {
	using StyleKey = std::array<uint,sizeof(Style)/sizeof(uint)>;
	using ProfileKey = std::array<uint,10>;
	std::map<StyleKey,uint> styleLookup;
	std::map<ProfileKey,Profile> profiles;
	std::vector<Outfit> outfits;
	std::vector<float4> tints;
	std::vector<Range> clips, frames;
	std::vector<LocalPart> parts;
	std::vector<Style> styles;
	Counts totals{};

	bool StoreFrame(const std::vector<PrimitiveDirectInstanceDesc>& list, size_t first,
		EcsVoxelSpecies species, uint mask, bool compact, Counts& peak, bool shot=false) {
		if (first>=list.size() || list.size()-first>UINT32_MAX/sizeof(LocalPart)-parts.size()) return false;
		Counts counts{};
		frames.push_back({uint(parts.size()),uint(list.size()-first)});
		for (size_t i=first;i<list.size();++i) {
			const auto& item=list[i];
			const auto& m=item.world;
			const auto style=ReadStyle(item,species,mask,compact,list.size()-first,shot);
			if (style.bin>=counts.size() || (style.color.x>=2.f && style.tint>=PaletteSize) ||
				std::fabs(m._14)>.00001f || std::fabs(m._24)>.00001f ||
				std::fabs(m._34)>.00001f || std::fabs(m._44-1.f)>.00001f) {
				std::printf("[LegionDeviceView] invalid local part id=%u bin=%u tint=%f w=%f\n",
					item.partId,style.bin,style.color.x,m._44);
				return false;
			}
			for (const auto& row : m.m) for (const auto v : row) if (!std::isfinite(v)) return false;
			StyleKey key{};
			std::memcpy(key.data(),&style,sizeof(style));
			const auto index=styleLookup.try_emplace(key,uint(styles.size()));
			if (index.second) styles.push_back(style);
			parts.push_back({{m._11,m._12,m._13,m._41},{m._21,m._22,m._23,m._42},
				{m._31,m._32,m._33,m._43},index.first->second});
			peak[style.bin]=(std::max)(peak[style.bin],++counts[style.bin]);
		}
		return true;
	}

	bool Shots(uint capacity) {
		Counts peak{};
		const auto first=gProjectileArrowInstances.size();
		for (auto team : {EcsCombatFaction::Player,EcsCombatFaction::Enemy}) {
			for (uint k=0;k<ShotKinds;++k) {
				const auto kind=EcsProjectileKind(k);
				if (kind==EcsProjectileKind::Arrow || kind==EcsProjectileKind::EliteBurstArrow)
					AppendProjectileVoxelArrowInstances({}, {0,0,1}, team, {}, 1.f, false);
				if (kind!=EcsProjectileKind::Arrow)
					AppendProjectileMagicCoreInstances({}, {0,0,1}, team, kind, {});
				const bool ok=StoreFrame(gProjectileArrowInstances,first,EcsVoxelSpecies::Unspecified,0,false,peak,true);
				gProjectileArrowInstances.resize(first);
				if (!ok) return false;
			}
		}
		// The named adventurer uses the thin five-part silhouette. Keep it
		// separate from the troop arrow and retain faction-colored fletching.
		for (auto team : {EcsCombatFaction::Player,EcsCombatFaction::Enemy}) {
			AppendProjectileVoxelArrowInstances({}, {0,0,1}, team, {}, 1.f, true);
			const bool ok=StoreFrame(gProjectileArrowInstances,first,EcsVoxelSpecies::Unspecified,0,false,peak,true);
			gProjectileArrowInstances.resize(first);
			if (!ok) return false;
		}
		for (size_t k=0;k<peak.size();++k) totals[k]=capacity*peak[k];
		return true;
	}

	// The role chooses a motion family. Timing (including the contact window)
	// is taken from the same action definitions used to build LegionCombatDef.
	bool Sample(EcsEntity entity, EcsBattlefieldVoxelVisualComponent visual,
		const EcsBattlefieldTacticComponent* tactic, EcsVoxelSpecies species, Anim set, uint variant,
		Lod lod, uint motion, float t, float seconds, Profile& profile, BattlefieldBlastRagdollState& ragdoll) {
		BattlefieldVoxelPoseSample pose{};
		if (DoesTownWork(visual,motion)) {
			const auto& work=townWorks[motion];
			pose.travelAnimationSet=set; pose.clipVariant=variant;
			const size_t from=gBattlefieldVoxelRigInstances.size(), fur=gBattlefieldFurCandidates.size();
			gTownWork={TownClip(motion),(work.from+(work.to-work.from)*t)*.9995f*(TownClipSeconds(motion)/(work.to-work.from))};
			gTownWork.hug=work.tool==Tool::Box;
			EcsCombatActionStateComponent none{};
			bool ok=gTownWork.row>=0 && AppendBattlefieldVoxelRigAuthoredPose(entity,visual,tactic,{},lod,pose,1.f,tracer,std::nullopt,std::nullopt,&none);
			if (ok && gTownWork.hands) AppendTool(work.tool);
			gTownWork={};
			ok=ok && StoreFrame(gBattlefieldVoxelRigInstances,from,species,visual.equipmentMask,false,profile.peak);
			gBattlefieldVoxelRigInstances.resize(from); gBattlefieldFurCandidates.resize(fur);
			return ok;
		}
		pose.travelAnimationSet=set;
		pose.clipVariant=variant;
		pose.authoredStanceSeconds=seconds;
		pose.walkPhase=t*Cycle;
		const bool walking=motion==Walk || motion==Run || motion==GuardWalk || motion==GuardRun;
		const bool guarding=motion>=Guard && motion<=GuardRun;
		pose.walk=walking ? 1.f : 0.f;
		pose.run=motion==Run || motion==GuardRun ? 1.f : 0.f;
		pose.bob=walking ? std::fabs(std::sin(pose.walkPhase))*(.04f+.03f*pose.run) : .01f*std::sin(pose.walkPhase);
		pose.shieldBrace=guarding ? isekai::character::RaisedShieldPoseWeight(0.f) : 0.f;
		if (motion==ShieldContact) {
			pose.shieldBrace=isekai::character::RaisedShieldPoseWeight(1.f-t);
			if (lod==Lod::Near && set==Anim::SwordShield) {
				pose.contextAction=CubeRigV2ContextAction::ShieldImpact;
				pose.contextActionProgress=t;
			}
		}
		pose.dead=motion>=Fall0 && motion<Fall0+4u;
		pose.deathProgress=pose.dead ? t : 0.f;
		pose.reviving=motion==Recover || (motion>=RecoverRight && motion<RecoverRight+3u);
		pose.reviveProgress=pose.reviving ? t : 0.f;
		pose.ranged=set==Anim::Archer || set==Anim::Mage;
		EcsCombatActionStateComponent action{};
		if (motion==Flight || motion==Landing) {
			// Normalize the visual response, not the physical trajectory. The GPU
			// samples this track using the actual vertical speed and contact time.
			// Keep the solver alive across the Flight -> Landing table boundary.
			const bool flying=motion==Flight;
			const bool elite=tactic && tactic->role>=Role::EliteSword;
			const float impulse=10.8f*(elite ? .52f : 1.f), duration=2.f*impulse/18.f;
			EcsBattlefieldTacticComponent sample{};
			sample.launchSpinSpeed=(variant&1u ? -5.f : 5.f)*(elite ? .52f : 1.f);
			sample.launchTimeRemaining=flying ? (std::max)(.001f,(1.f-t)*duration) : 0.f;
			sample.launchVelocity.y=impulse*(1.f-2.f*(flying ? t : 1.f));
			sample.launchAirTime=flying ? t*duration : duration;
			pose.airborne=flying ? (std::min)(1.f,sample.launchAirTime/.16f) : 0.f;
			pose.airborne=pose.airborne*pose.airborne*(3.f-2.f*pose.airborne);
			pose.landingRecovery=flying ? 0.f : 1.f-t;
			pose.blastPhase=sample.launchAirTime*(7.2f+std::fabs(sample.launchSpinSpeed)*.32f);
			pose.blastPoseWeight=flying ? pose.airborne : .90f*pose.landingRecovery;
			pose.blastPoseActive=true;
			pose.hit=flying ? 1.f : pose.landingRecovery;
			pose.hitProgress=flying ? .15f+.6f*t : .75f+.25f*t;
			const double now=flying ? t*duration : duration+t*.55f;
			StepBattlefieldBlastRagdollPose(ragdoll,now,BattlefieldVoxelAnimationStateKey(entity),sample,variant,pose);
		}
		const bool directionalHit=motion>=HitRight && motion<HitRight+3u;
		if (pose.dead) {
			action.current=Action::Dead;
			action.hitPresentationSide=Impact(motion-Fall0+1u);
		} else if ((motion>0 && motion<=uint(Action::EnemyRetreatSlash)) || directionalHit) {
			action.current=directionalHit ? Action::HitReact : Action(motion);
			const auto def=GetEcsCombatActionDefinition(action.current);
			action.duration=(std::max)(.001f,def.duration);
			action.startup=def.startup; action.active=def.active; action.recovery=def.recovery;
			action.time=t*action.duration;
			action.actionSerial=1;
			if (action.current==Action::HitReact) {
				action.hitPresentationSide=directionalHit ? Impact(motion-HitRight+2u) : Impact::Front;
				pose.hit=1.f; pose.hitProgress=t;
			} else if (motion==uint(Action::EnemyShoot)) {
				action.projectileReleased=action.time>=action.startup;
				pose.aim=std::clamp(t<.72f ? .48f+t*.72f : 1.f-(t-.72f)*1.12f,.38f,1.f);
				pose.recoil=std::exp(-std::fabs(t-.52f)*11.f);
			} else if (BattlefieldVisualIsAttackAction(action.current)) {
				pose.attack=(std::max)((std::min)(1.f,t*2.4f)*.36f,std::sin(t*DirectX::XM_PI));
			}
		}
		EcsBattlefieldTacticComponent decorated{};
		if (tactic) {
			decorated=*tactic;
			decorated.medicalCast={};
			if (pose.reviving)
				decorated.reviveDefeatPresentationSide=motion==Recover ? Impact::Front : Impact(motion-RecoverRight+2u);
			if (motion==Support || motion==ReviveCast) {
				const bool revive=motion==ReviveCast, elite=tactic->role==Role::EliteSupport;
				auto& cast=decorated.medicalCast;
				cast.kind=revive ? CombatSupportCastKind::Revive : CombatSupportCastKind::Heal;
				cast.durationSeconds=revive ? 1.18f : elite ? .96f : .78f;
				cast.releaseSeconds=revive ? .82f : elite ? .62f : .50f;
				cast.contactDurationSeconds=.1f;
				cast.elapsedSeconds=cast.durationSeconds*t;
				cast.released=cast.elapsedSeconds>=cast.releaseSeconds;
				cast.serial=1;
				pose.aim=.72f+std::sin(t*DirectX::XM_PI)*.28f;
			}
			tactic=&decorated;
		}
		const size_t first=gBattlefieldVoxelRigInstances.size();
		const size_t firstFur=gBattlefieldFurCandidates.size();
		const bool compact=lod==Lod::Far && species!=EcsVoxelSpecies::Slime;
		bool sampled=false;
		if (species==EcsVoxelSpecies::Slime) {
			visual.phaseOffset=pose.walkPhase-static_cast<float>(gAiBridgeRuntimeSeconds)*(walking?7.4f:2.8f);
			sampled=AppendBattlefieldVoxelSlimeInstances(entity,visual,{},pose,1.f,tracer);
		} else if (compact) {
			sampled=AppendBattlefieldVoxelRigFarLod(entity,visual,{},pose,1.f,tracer);
		} else {
			sampled=AppendBattlefieldVoxelRigAuthoredPose(entity,visual,tactic,{},lod,pose,1.f,
				tracer,std::nullopt,std::nullopt,&action);
		}
		const bool ok=sampled && StoreFrame(gBattlefieldVoxelRigInstances,first,species,visual.equipmentMask,compact,profile.peak);
		gBattlefieldVoxelRigInstances.resize(first);
		gBattlefieldFurCandidates.resize(firstFur);
		return ok;
	}

	static bool NeedsClip(uint motion, Lod lod, Role role, uint mask, Anim set) {
		if (motion>=HitRight && motion<HitRight+3u) return true;
		if (motion==ShieldContact) return (mask&CharacterShieldDefense::kEquipmentBit)!=0;
		if (motion==Flight || motion==Landing) return lod!=Lod::Far;
		if (motion>=Guard && motion<=GuardRun) return (mask&CharacterShieldDefense::kEquipmentBit)!=0;
		if (motion==Support || motion==ReviveCast) return role==Role::EliteSupport || (role==Role::Support && motion==Support);
		if (motion>=Fall0 || motion==Recover) return lod!=Lod::Far; // retained casualties promote to Mid
		if (motion==0 || motion==Walk || motion==Run || motion==uint(Action::HitReact)) return true;
		if (motion>=1 && motion<=5) return role==Role::EliteSword;
		if (motion>=15 && motion<=18) return role==Role::EliteSword || (role==Role::EliteMage && motion==16u);
		if (motion==uint(Action::EnemyShoot)) return set==Anim::Archer || set==Anim::Mage || set==Anim::FrostInvoker;
		if (motion==uint(Action::EnemyJumpAttack)) return set==Anim::SwordShield || set==Anim::GreatSword;
		if (motion==uint(Action::EnemyAttack)) return set!=Anim::FrostInvoker && set!=Anim::ReedPriest;
		if (motion==uint(Action::EnemySweep)) return set!=Anim::Husk && set!=Anim::FrostInvoker && set!=Anim::ReedPriest;
		if (motion==uint(Action::Dodge) || motion==uint(Action::EnemyPunch))
			return set==Anim::SwordShield || set==Anim::GreatSword || set==Anim::Archer || set==Anim::Mage;
		return false;
	}

	const Profile* Lookup(EcsEntity entity, const EcsBattlefieldVoxelVisualComponent& visual,
		const EcsBattlefieldTacticComponent* tactic, EcsVoxelSpecies species, bool elite) {
		const auto set=BattlefieldVoxelAnimationSetForActor(visual,tactic,nullptr);
		const auto role=tactic ? tactic->role : Role::None;
		const auto variant=BattlefieldActorClipVariant(entity,visual,tactic);
		// Human hair style uses bit 5, other hair caps 5..6 and canine anatomy
		// bit 11. Tints and phase are per wearer, never part of the atlas key.
		const uint mask=species==EcsVoxelSpecies::Human ? 1u<<5 : species==EcsVoxelSpecies::Slime ? 0u :
			(3u<<5) | (species==EcsVoxelSpecies::Beastfolk ? 1u<<11 : 0u);
		const ProfileKey key{uint(species),visual.equipmentMask,uint(role),uint(set),
			visual.paletteSeed&mask,variant,uint(visual.adventurerAnimationGraph),uint(visual.restrained),
			uint(visual.combatStance),uint(visual.profession)};
		auto entry=profiles.try_emplace(key);
		Profile& p=entry.first->second;
		if (!entry.second) return &p;
		if (species!=EcsVoxelSpecies::Slime) {
			CubeRigV2BattlefieldPoseRequest req{};
			req.animationSet=set; req.clipVariant=variant;
			CubeRigV2BattlefieldPose pose{};
			if (SampleCubeRigV2BattlefieldDisplayPose(req,pose) && pose.handDuration>.01f)
				p.idleCycle=pose.handDuration;
			if (visual.equipmentMask&CharacterShieldDefense::kEquipmentBit) {
				req.braceWeight=isekai::character::RaisedShieldPoseWeight(0.f);
				if (SampleCubeRigV2BattlefieldDisplayPose(req,pose) && pose.handDuration>.01f)
					p.guardCycle=pose.handDuration;
			}
		} else p.idleCycle=Cycle/2.8f;
		p.clips=uint(clips.size());
		clips.resize(clips.size()+Stride*3u);
		for (auto lod : {Lod::Near,Lod::Mid,Lod::Far}) {
			const auto base=p.clips+uint(lod)*Stride;
			if (lod!=Lod::Near && (elite || species==EcsVoxelSpecies::Slime)) {
				std::copy_n(clips.data()+p.clips,Stride,clips.data()+base);
				continue;
			}
			BattlefieldBlastRagdollState ragdoll{};
			for (uint motion=0;motion<Stride;++motion) {
				auto& clip=clips[base+motion];
				const bool work=DoesTownWork(visual,motion);
				if (work && lod==Lod::Far) { clip=clips[p.clips+uint(Lod::Mid)*Stride+motion]; continue; }
				// Every alias is a lower slot sampled with identical geometry.
				const uint same=CanonicalMotion(set,motion);
				if (!work && same<motion) {
					clip=clips[base+same];
					continue;
				}
				if (!work && !NeedsClip(motion,lod,role,visual.equipmentMask,set)) {
					clip=clips[base];
					continue;
				}
				const bool idle=motion==0 || motion==Guard;
				const float cycle=motion==Guard ? p.guardCycle : p.idleCycle;
				const uint intervals=work ? std::clamp(uint(std::ceil(TownClipSeconds(motion)*(lod==Lod::Near ? 12.f : 7.f))),12u,84u) :
					motion==ShieldContact ? 8u : motion==Flight ? 32u : lod==Lod::Far ? 16u :
					idle ? std::clamp(uint(std::ceil(cycle*12.f)),16u,96u) :
					lod==Lod::Near ? 32u : 16u;
				clip={uint(frames.size()),intervals+1u};
				for (uint f=0;f<=intervals;++f) {
					const float t=float(f)/float(intervals);
					if (!Sample(entity,visual,tactic,species,set,variant,lod,motion,t,
						idle ? t*cycle : 0.f,p,ragdoll)) {
						std::printf("[LegionDeviceView] bake failed actor=%u role=%u species=%u equip=%x set=%u lod=%u motion=%u frame=%u\n",
							entity.id,uint(role),uint(species),visual.equipmentMask,uint(set),uint(lod),motion,f);
						return nullptr;
					}
				}
			}
		}
		return &p;
	}

	bool Dress(EcsEntity entity) {
		const auto* source=gGameWorld.GetBattlefieldVoxelVisual(entity);
		if (!source || !source->enabled || !gGameWorld.IsAlive(entity) ||
			BattlefieldVoxelAnimationStateKey(entity)==BattlefieldVoxelAnimationStateKey(gGameplayPlayerEntity)) return false;
		const auto* tactic=gGameWorld.GetBattlefieldTactic(entity);
		if (tactic && !tactic->enabled) tactic=nullptr;
		auto visual=*source;
		visual.equipmentMask=CombatPresentedEquipmentMask(source->equipmentMask,false);
		return DressVisual(entity,visual,tactic,LegionRosterPalette(&visual,tactic));
	}

	bool DressVisual(EcsEntity entity,const EcsBattlefieldVoxelVisualComponent& visual,
		const EcsBattlefieldTacticComponent* tactic,const BattlefieldVoxelVisualPalette& palette) {
		const auto species=BattlefieldVisualSpeciesFromComponent(visual,BattlefieldVisualRoleFromComponent(visual));
		const auto role=tactic ? tactic->role : Role::None;
		const bool elite=role==Role::EliteSword || role==Role::EliteArcher || role==Role::EliteMage || role==Role::EliteSupport;
		const bool ranged=role==Role::Archer || role==Role::Mage || role==Role::EliteArcher || role==Role::EliteMage;
		const auto colors=WearerColors(palette);
		const auto* p=Lookup(entity,visual,tactic,species,elite);
		if (!p) return false;
		auto* broken=p;
		if (visual.equipmentMask&CharacterShieldDefense::kEquipmentBit) {
			auto damaged=visual;
			damaged.equipmentMask&=~CharacterShieldDefense::kEquipmentBit;
			broken=Lookup(entity,damaged,tactic,species,elite);
			if (!broken) return false;
		}
		for (size_t k=0;k<totals.size();++k) totals[k]+=(std::max)(p->peak[k],broken->peak[k]);
		BattlefieldVoxelPoseSample metrics{};
		ConfigureBattlefieldVoxelLocomotionClipMetrics(BattlefieldVoxelAnimationSetForActor(visual,tactic,nullptr),
			metrics.ambientLocomotion,BattlefieldActorClipVariant(entity,visual,tactic),metrics);
		const float walk=(metrics.walkCycleDuration>.001f ? metrics.walkCycleDistance/metrics.walkCycleDuration : 1.1f)*1.08f;
		const float run=(metrics.runCycleDuration>.001f ? metrics.runCycleDistance/metrics.runCycleDuration : 3.2f)*.88f;
		uint seed=entity.id*747796405u ^ visual.paletteSeed*2891336453u;
		seed^=seed>>16u; seed*=2246822519u; seed^=seed>>13u;
		const auto scale=BattlefieldActorRigScale(visual,tactic);
		if (!std::isfinite(scale) || scale<=0.f) return false;
		const auto set=BattlefieldVoxelAnimationSetForActor(visual,tactic,nullptr);
		uint defeatBySide=0;
		for (uint side=0;side<=4;++side)
			defeatBySide |= DefeatSlot(set,side,seed&3u) << (side*2u);
		const float arrowScale=scale*CombatBowModelScale(visual.equipmentMask,role==Role::EliteArcher);
		outfits.push_back({entity.id,entity.generation,p->clips,broken->clips,visual.phaseOffset,scale,
			walk,(std::max)(walk+.2f,run),ranged ? 2.85f : 2.3f,1.1f,seed&3u,uint(elite),
			p->idleCycle,p->guardCycle,defeatBySide,arrowScale});
		tints.insert(tints.end(),colors.begin(),colors.end());
		return true;
	}

	bool Finalize(PrimitiveRenderer& renderer,std::vector<Bin>& bins, std::vector<PrimitiveMeshKind>& kinds, uint& capacity) {
		Counts mapping{};
		capacity=0;
		for (size_t k=0;k<totals.size();++k) {
			if (!totals[k]) continue;
			const auto kind=PrimitiveMeshKind(k);
			const uint count=renderer.PrimitiveIndexCount(kind);
			if (!count || totals[k] > UINT32_MAX/sizeof(PrimitiveInstanceData)-capacity) return false;
			mapping[k]=uint(bins.size());
			bins.push_back({capacity,totals[k],count});
			kinds.push_back(kind);
			capacity+=totals[k];
		}
		for (auto& style : styles) style.bin=mapping[style.bin];
		return capacity!=0 && !parts.empty() && !clips.empty();
	}
};

struct Slot {
	ID3D12Resource *poses=nullptr, *instances=nullptr, *arguments=nullptr;
	uint64_t serial=0;
	uint view=UINT32_MAX;
	uint views=0;
	void Clear() {
		DeferredReleaseAndNull(poses,"Legion.Poses");
		DeferredReleaseAndNull(instances,"Legion.InstanceScratch");
		DeferredReleaseAndNull(arguments,"Legion.ArgumentScratch");
	}
};

// 9 SRVs (the first two owned by the simulation), 3 root UAVs and
// 32 DWORDs. No descriptor table allocation or per-frame upload buffer.
constexpr uint SrvCount=9, UavCount=3, WorkParam=SrvCount+UavCount;
static_assert(2*WorkParam+sizeof(Work)/sizeof(uint)<=64);
struct DeviceState {
	ID3D12RootSignature* root=nullptr;
	ID3D12PipelineState *select=nullptr, *expand=nullptr;
	ID3D12CommandSignature* draw=nullptr;
	std::array<ID3D12Resource*,SrvCount-2> source{};
	std::vector<Slot> slots;
	std::vector<Bin> bins;
	std::vector<PrimitiveMeshKind> kinds;
	std::unordered_set<uint64_t> owners;
	uint64_t visit=0, epoch=0, revision=0, first=0, last=0, uploadSerial=0;
	uint capacity=0;
	Work work{};
	Slot* current=nullptr;
	ID3D12GraphicsCommandList* cmd=nullptr;
	uint64_t serial=0;
	bool selected=false;
	bool loggedMain=false;
	uint shadowLogMask=0;

	bool EnsurePipelines() {
		using Microsoft::WRL::ComPtr;
		if (root && select && expand && draw) return true;
		auto* device=GetDirect3DDevice();
		if (!device) return false;
		D3D12_ROOT_PARAMETER params[WorkParam+1]{};
		for (uint i=0;i<WorkParam;++i) {
			params[i].ParameterType=i<SrvCount ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
			params[i].Descriptor.ShaderRegister=i<SrvCount ? i : i-SrvCount;
		}
		params[WorkParam].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		params[WorkParam].Constants.Num32BitValues=sizeof(Work)/sizeof(uint);
		D3D12_ROOT_SIGNATURE_DESC desc{};
		desc.NumParameters=_countof(params);
		desc.pParameters=params;
		ComPtr<ID3DBlob> signature, errors;
		ComPtr<ID3D12RootSignature> r;
		ComPtr<ID3D12PipelineState> s,e;
		ComPtr<ID3D12CommandSignature> d;
		if (FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,&errors)) ||
			FAILED(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&r)))) return false;
		const auto prepare=[&](const wchar_t* name, ComPtr<ID3D12PipelineState>& out) {
			ComPtr<ID3DBlob> cs;
			if (!LegionDevice::LoadShader(name,cs)) {
				std::printf("[LegionDeviceView] missing program=%ls\n",name);
				return false;
			}
			D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
			pso.pRootSignature=r.Get();
			pso.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
			return SUCCEEDED(device->CreateComputePipelineState(&pso,IID_PPV_ARGS(out.GetAddressOf())));
		};
		D3D12_INDIRECT_ARGUMENT_DESC indexed{};
		indexed.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
		const D3D12_COMMAND_SIGNATURE_DESC indirect{sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),1,&indexed,0};
		if (!prepare(L"legion_device_view_SelectPoses.cso",s) || !prepare(L"legion_device_view_Expand.cso",e) ||
			FAILED(device->CreateCommandSignature(&indirect,nullptr,IID_PPV_ARGS(&d)))) return false;
		root=r.Detach(); select=s.Detach(); expand=e.Detach(); draw=d.Detach();
		constexpr auto own=GpuResourceOwnerKind::FeatureOwned;
		RegisterGpuResource(root,GpuResourceCategory::GlobalObject,own,0,"Legion.PoseRoot");
		RegisterGpuResource(select,GpuResourceCategory::PipelineState,own,0,"Legion.PoseSelect");
		RegisterGpuResource(expand,GpuResourceCategory::PipelineState,own,0,"Legion.PoseExpand");
		RegisterGpuResource(draw,GpuResourceCategory::GlobalObject,own,0,"Legion.DrawIndexed");
		return true;
	}

	bool Build(ID3D12GraphicsCommandList* list,const std::vector<EcsEntity>& actors,uint shots) {
		using Clock=std::chrono::steady_clock;
		const auto start=Clock::now();
		Atlas atlas;
		atlas.outfits.reserve(actors.size());
		atlas.tints.reserve(actors.size()*PaletteSize);
		owners.reserve(actors.size()*2u);
		if (!atlas.Shots(shots)) return false;
		for (auto actor:actors) {
			if (!actor.IsValid() || !owners.insert(BattlefieldVoxelAnimationStateKey(actor)).second || !atlas.Dress(actor))
				return false;
		}
		visit=gScenePhysics.visit;
		if (!Publish(list,gPrimitiveRenderer,atlas,shots,start)) return false;
		epoch=gGameWorld.GetWorldLifetimeEpoch();
		revision=GetEcsAnimationClipBindingsRevision();
		first=BattlefieldVoxelAnimationStateKey(actors.front());
		last=BattlefieldVoxelAnimationStateKey(actors.back());
		return true;
	}

	bool Publish(ID3D12GraphicsCommandList* list,PrimitiveRenderer& renderer,Atlas& atlas,uint shots,
		std::chrono::steady_clock::time_point start) {
		if (!atlas.Finalize(renderer,bins,kinds,capacity)) return false;
		// Immutable tables are copied once to device-local memory. The engine
		// retires the temporary uploads on the same DIRECT submission fence.
		size_t total=0;
		const auto upload=[&](uint reg,const auto& values,const char* label) {
			const size_t bytes=values.size()*sizeof(values[0]);
			total+=bytes;
			source[reg-2]=UploadManager::UploadBuffer(list,values.data(),bytes,
				D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,label);
			return source[reg-2]!=nullptr;
		};
		if (!upload(2,atlas.outfits,"Legion.Outfits") || !upload(3,atlas.tints,"Legion.Tints") ||
			!upload(4,atlas.clips,"Legion.Clips") || !upload(5,atlas.frames,"Legion.Frames") ||
			!upload(6,atlas.parts,"Legion.Parts") || !upload(7,atlas.styles,"Legion.Styles") ||
			!upload(8,bins,"Legion.MeshBins")) return false;
		uploadSerial=GetD3D12CommandRecordingSerial();
		work.actors=uint(atlas.outfits.size()); work.shots=shots; work.bins=uint(bins.size());
		work.stainFlag=PrimitiveMaterialFlag_SurfaceStain;
		work.motionStride=Stride;
		slots.resize(GetD3D12CommandSlotCount());
		std::printf("[LegionDeviceView] visit=%llu actors=%u shotSlots=%u profiles=%zu clips=%zu frames=%zu "
			"meshBins=%u maxInstances=%u atlasBytes=%zu scratchBytesPerSlot=%zu bakeMs=%.3f\n",
			static_cast<unsigned long long>(visit),work.actors,work.shots,atlas.profiles.size(),atlas.clips.size(),
			atlas.frames.size(),work.bins,capacity,total,capacity*sizeof(PrimitiveInstanceData)+
			(work.actors+work.shots)*sizeof(Packet)+bins.size()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
			std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
		return true;
	}

	bool Matches(const std::vector<EcsEntity>& actors,uint shots) const {
		return visit==gScenePhysics.visit && epoch==gGameWorld.GetWorldLifetimeEpoch() &&
			revision==GetEcsAnimationClipBindingsRevision() && !bins.empty() &&
			work.shots==shots && work.actors==actors.size() && slots.size()==GetD3D12CommandSlotCount() &&
			first==BattlefieldVoxelAnimationStateKey(actors.front()) && last==BattlefieldVoxelAnimationStateKey(actors.back());
	}

	bool BeginSlot(ID3D12GraphicsCommandList* list) {
		const auto i=GetD3D12RecordingCommandSlot();
		if (i<0 || size_t(i)>=slots.size()) return false;
		auto& slot=slots[i];
		const auto recording=GetD3D12CommandRecordingSerial();
		if (slot.serial==recording) return current==&slot && serial==recording && cmd==list;
		const auto create=[](uint64_t bytes,const char* label){
			return D3D12CreateDefaultBuffer(bytes,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
				D3D12_RESOURCE_STATE_COMMON,GpuResourceOwnerKind::FeatureOwned,label,nullptr);
		};
		// GetD3D12RecordingCommandSlot has already passed the engine's reuse
		// fence. Do not allocate an auxiliary startup slot or wait on readback.
		if (!slot.poses) slot.poses=create((work.actors+work.shots)*sizeof(Packet),"Legion.Poses");
		if (!slot.instances) slot.instances=create(capacity*sizeof(PrimitiveInstanceData),"Legion.InstanceScratch");
		if (!slot.arguments) slot.arguments=create(bins.size()*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),"Legion.ArgumentScratch");
		if (!slot.poses || !slot.instances || !slot.arguments) return false;
		current=&slot;
		serial=slot.serial=recording;
		slot.views=0;
		slot.view=UINT32_MAX;
		selected=false;
		cmd=list;
		return true;
	}

	void Bind(ID3D12PipelineState* pipeline) {
		cmd->SetComputeRootSignature(root);
		cmd->SetPipelineState(pipeline);
		const auto srv=[&](uint reg) {
			cmd->SetComputeRootShaderResourceView(reg,source[reg-2u]->GetGPUVirtualAddress());
		};
		cmd->SetComputeRootUnorderedAccessView(SrvCount,current->poses->GetGPUVirtualAddress());
		if (pipeline==select) {
			srv(2); srv(4); srv(5);
		} else {
			srv(3); srv(6); srv(7); srv(8);
			cmd->SetComputeRootUnorderedAccessView(SrvCount+1,current->instances->GetGPUVirtualAddress());
			cmd->SetComputeRootUnorderedAccessView(SrvCount+2,current->arguments->GetGPUVirtualAddress());
		}
		cmd->SetComputeRoot32BitConstants(WorkParam,sizeof(Work)/sizeof(uint),&work,0);
	}

	void SelectPoses(D3D12_GPU_VIRTUAL_ADDRESS units,D3D12_GPU_VIRTUAL_ADDRESS shots) {
		const auto write=InitResourceBarrier(current->poses,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		cmd->ResourceBarrier(1,&write);
		Bind(select);
		cmd->SetComputeRootShaderResourceView(0,units);
		cmd->SetComputeRootShaderResourceView(1,shots ? shots : units);
		cmd->Dispatch((work.actors+work.shots+63u)/64u,1,1);
		const auto complete=D3D12MakeUavBarrier(current->poses);
		cmd->ResourceBarrier(1,&complete);
		selected=true;
	}

	StaticWorldGpuBatch::Frame Expand(uint view) {
		if (view>=32u || (current->views & (1u<<view))) return {};
		auto& slot=*current;
		work.view=view;
		work.clear=1;
		const D3D12_RESOURCE_BARRIER begin[]{
			InitResourceBarrier(slot.instances,slot.views ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER :
				D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
			InitResourceBarrier(slot.arguments,slot.views ? D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT :
				D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
		cmd->ResourceBarrier(_countof(begin),begin);
		Bind(expand);
		cmd->Dispatch((work.bins+31u)/32u,1,1);
		const auto argsReady=D3D12MakeUavBarrier(slot.arguments);
		cmd->ResourceBarrier(1,&argsReady);
		cmd->SetComputeRoot32BitConstant(WorkParam,0,offsetof(Work,clear)/sizeof(uint));
		cmd->Dispatch(work.actors+(view ? 0u : work.shots),1,1);
		const D3D12_RESOURCE_BARRIER finish[]{
			InitResourceBarrier(slot.instances,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER),
			InitResourceBarrier(slot.arguments,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT)};
		cmd->ResourceBarrier(_countof(finish),finish);
		slot.view=view;
		slot.views|=1u<<view;
		return {slot.instances,slot.arguments,serial,view,&slot.view};
	}
};
DeviceState deviceView{};
} // namespace

static void ResetState(DeviceState& d) {
	for (auto& slot:d.slots) slot.Clear();
	for (auto& source:d.source) DeferredReleaseAndNull(source,"Legion.Atlas");
	d.slots.clear(); d.owners.clear(); d.bins.clear(); d.kinds.clear();
	d.current=nullptr;
	d.cmd=nullptr;
	d.selected=false;
	d.loggedMain=false;
	d.shadowLogMask=0;
	d.serial=d.uploadSerial=0;
	d.work={};
}

static void ShutdownState(DeviceState& d) {
	ResetState(d);
	DeferredReleaseAndNull(d.draw,"Legion.DrawIndexed");
	DeferredReleaseAndNull(d.expand,"Legion.PoseExpand");
	DeferredReleaseAndNull(d.select,"Legion.PoseSelect");
	DeferredReleaseAndNull(d.root,"Legion.PoseRoot");
}

void Reset() { ResetState(deviceView); }
void Shutdown() { ShutdownState(deviceView); }

bool Prepare(ID3D12GraphicsCommandList* cmd,const std::vector<EcsEntity>& actors,uint32_t shotCapacity) {
	auto& d=deviceView;
	if (actors.empty() || actors.size()>65535u || shotCapacity>65535u-actors.size() ||
		!GetD3D12CommandRecordingSerial() || !IsD3D12ActiveMainRecordingList(cmd) || IsDirect3DDeviceRemoved() ||
		!DebugSetting_PrimitiveRenderer() || !gHDRFBO || !d.EnsurePipelines()) {
		Reset();
		return false;
	}
	if (d.uploadSerial && d.uploadSerial!=GetD3D12CommandRecordingSerial()) {
		if (d.uploadSerial!=GetD3D12LastSuccessfulCommandSubmissionSerial()) Reset();
		d.uploadSerial=0;
	}
	if (!d.Matches(actors,shotCapacity)) {
		Reset();
		if (!d.Build(cmd,actors,shotCapacity)) {
			std::printf("[LegionDeviceView] rejected immutable source; CPU retains roster\n");
			Reset();
			return false;
		}
	}
	const auto layout=gHDRFBO->GetForwardTargetLayout();
	if (!gPrimitiveRenderer.PrepareGpuPrimitiveInstances(cmd,layout.formats[0],layout.depthFormat,
		layout.formats[1],BattlefieldCharacterPrimitiveMaterial(),d.work.materialFlags) || !d.BeginSlot(cmd)) {
		Reset();
		return false;
	}
	return true;
}

bool Owns(EcsEntity entity) {
	const auto& d=deviceView;
	return d.current && d.serial==GetD3D12CommandRecordingSerial() &&
		d.owners.find(BattlefieldVoxelAnimationStateKey(entity))!=d.owners.end();
}

bool Record(ID3D12GraphicsCommandList* cmd,D3D12_GPU_VIRTUAL_ADDRESS units,uint32_t count,uint32_t step,
	D3D12_GPU_VIRTUAL_ADDRESS shots,uint32_t shotCapacity) {
	auto& d=deviceView;
	if (!d.current || !cmd || d.cmd!=cmd || d.serial!=GetD3D12CommandRecordingSerial() || d.selected ||
		!units || count!=d.work.actors || shotCapacity!=d.work.shots || (shotCapacity && !shots)) return false;
	DirectX::XMStoreFloat3(&d.work.camera,gMainCamera.mPosition);
	d.work.seconds=static_cast<float>(gAiBridgeRuntimeSeconds);
	d.work.atlasReady=gCharacterAtlasReady ? 1u : 0u;
	d.work.clearTo=0.f;
	if (LegionDevice::Siege(&gGameWorld) && !IsDebugCameraActive()) {
		d.work.materialFlags|=PrimitiveMaterialFlag_CameraNearCrowdCoverage;
		DirectX::XMStoreFloat3(&d.work.sight,gMainCamera.mViewDirection);
		if(const auto* pose=gGameWorld.GetTransform(gCloudbreakTravel.player)) {
			const auto delta=DirectX::XMVectorSubtract(DirectX::XMLoadFloat3(&pose->position),gMainCamera.mPosition);
			const float boom=DirectX::XMVectorGetX(DirectX::XMVector3Dot(delta,gMainCamera.mViewDirection));
			d.work.clearTo=gCastleRift.Focus()?
				(std::max)(boom+.6f,9.f):std::clamp(boom+.30f,.55f,5.2f);
		}
	}
	SetGpuMarker(cmd,L"Legion | GPUSim to authored poses");
	d.SelectPoses(units,shots);
	if (!d.loggedMain)
		std::printf("[LegionDeviceView] recording=%llu step=%u selectedFromCurrentSRV=%u shotSlots=%u\n",
			static_cast<unsigned long long>(d.serial),step,count,shotCapacity);
	return true;
}

static bool ReadyFor(const DeviceState& d) {
	return d.current && d.selected && d.serial==GetD3D12CommandRecordingSerial();
}

bool Ready() { return ReadyFor(deviceView); }

static size_t DrawShadowFor(DeviceState& d,const ShadowRenderContext& ctx,PrimitiveRenderer& renderer) {
	if (!ReadyFor(d) || d.cmd!=ctx.cmd || ctx.cascadeIndex>=31u) return 0;
	d.work.useFrustum=ctx.lightViewProjection ? 1u : 0u;
	if (ctx.lightViewProjection) d.work.worldToClip=*ctx.lightViewProjection;
	SetGpuMarker(ctx.cmd,L"Legion | actor light cull + indexed shadow");
	const auto batch=d.Expand(ctx.cascadeIndex+1u);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	const bool ok=batch && renderer.DrawStaticGpuShadows(ctx,batch,d.draw,d.bins,d.kinds);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	if (!(d.shadowLogMask & (1u<<ctx.cascadeIndex))) {
		std::printf("[LegionDeviceView] shadow cascade=%u recording=%llu indexedBins=%u submitted=%d\n",
			ctx.cascadeIndex,static_cast<unsigned long long>(d.serial),d.work.bins,int(ok));
		d.shadowLogMask|=1u<<ctx.cascadeIndex;
	}
	return ok ? d.bins.size() : 0;
}

static size_t DrawMainFor(DeviceState& d,const RenderFrameContext& ctx,PrimitiveRenderer& renderer,
	const PrimitiveRenderDesc& material,bool cull) {
	if (!ReadyFor(d) || d.cmd!=ctx.cmd || !ctx.camera || !ctx.projection) return 0;
	const auto frustum=BuildViewFrustumCullData(ctx.camera->mViewMatrix,*ctx.projection,.18f);
	d.work.useFrustum=cull && frustum.valid ? 1u : 0u;
	d.work.worldToClip=frustum.viewProjection;
	d.work.projectionScale=frustum.projectionScale;
	d.work.guardBand=frustum.guardBand;
	SetGpuMarker(ctx.cmd,L"Legion | camera cull + indexed PBR");
	const auto batch=d.Expand(0);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	const bool ok=batch && renderer.DrawStaticGpuBatches(ctx,batch,d.draw,d.bins,d.kinds,&material);
	if (ctx.commandStateCache) ctx.commandStateCache->Reset();
	if (!d.loggedMain) {
		std::printf("[LegionDeviceView] main recording=%llu indexedBins=%u submitted=%d atlas=%u\n",
			static_cast<unsigned long long>(d.serial),d.work.bins,int(ok),d.work.atlasReady);
		d.loggedMain=true;
	}
	return ok ? d.bins.size() : 0;
}

size_t DrawShadow(const ShadowRenderContext& ctx) {
	return DrawShadowFor(deviceView,ctx,gPrimitiveRenderer);
}
size_t DrawMain(const RenderFrameContext& ctx) {
	if (!Ready() || deviceView.cmd!=ctx.cmd || !ctx.camera || !ctx.projection) return 0;
	return DrawMainFor(deviceView,ctx,gPrimitiveRenderer,BattlefieldCharacterPrimitiveMaterial(),
		SceneMainViewFrustumCullingEnabled());
}
} // namespace LegionDeviceView

#include "CrownLegionView.inl"
