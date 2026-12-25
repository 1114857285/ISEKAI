// AI_NAV_SIEGE_ARENA_TRAVEL
#include "IsekaiSiegeAdmissionAssets.h"
#include "IsekaiSiegeDrillPolicy.h"
#include "IsekaiCastleRecoveryFeedback.h"
// Scene.cpp implementation fragment for the ordinary arena travel transaction.
// Include at the scene's existing travel boundary: it owns rendering, ECS and
// campaign physics; each entry owns its visit and has one rollback/return path.

static const char* CloudbreakText(const char* zh, const char* en, const char* ja) {
	const auto language = gGameUiSystem.Language();
	return language == GameUiLanguage::English ? en : language == GameUiLanguage::Japanese ? ja : zh;
}

static const char* CloudbreakAdmissionTarget(IsekaiCastleBattle::AdmissionStage stage) {
	using IsekaiCastleBattle::AdmissionStage;
	switch (stage) {
	case AdmissionStage::Waiting: return CloudbreakText("部队落脚", "troops settling", "部隊の接地");
	case AdmissionStage::NativeQueries: return CloudbreakText("战场碰撞", "battlefield collision", "戦場の衝突判定");
	case AdmissionStage::ClosedGate: return CloudbreakText("城门", "gate", "城門");
	case AdmissionStage::WestLadder: return CloudbreakText("西侧云梯", "west ladder", "西側のはしご");
	case AdmissionStage::EastLadder: return CloudbreakText("东侧云梯", "east ladder", "東側のはしご");
	case AdmissionStage::IntactWall: return CloudbreakText("西墙", "west wall", "西の城壁");
	case AdmissionStage::FixtureIdentity: return CloudbreakText("攻城器械", "siege engines", "攻城兵器");
	case AdmissionStage::Geometry: return CloudbreakText("道路和楼板", "paths and floors", "通路と床");
	case AdmissionStage::Formation: return CloudbreakText("阵列和落脚", "formations and footing", "隊列と足場");
	case AdmissionStage::Release: return CloudbreakText("部队就位", "troop readiness", "部隊の配置");
	case AdmissionStage::Ready: return CloudbreakText("准备就绪", "ready", "準備完了");
	}
	return CloudbreakText("战场", "battlefield", "戦場");
}

static const char* CloudbreakEntryIssueText(IsekaiCastleBattle::AdmissionEntryIssue issue) {
	using IsekaiCastleBattle::AdmissionEntryIssue;
	switch (issue) {
	case AdmissionEntryIssue::HostUnavailable: return CloudbreakText("战场暂不可用", "battlefield unavailable", "戦場を利用できません");
	case AdmissionEntryIssue::StaleArenaMarker:
	case AdmissionEntryIssue::RematchOrigin:
	case AdmissionEntryIssue::RematchQueue: return CloudbreakText("竞技场入口未就绪", "arena entrance not ready", "闘技場入口が未準備です");
	case AdmissionEntryIssue::TravelRevision:
	case AdmissionEntryIssue::SourceDeploymentChanged:
	case AdmissionEntryIssue::PlayerChanged: return CloudbreakText("角色状态已变化", "character state changed", "キャラクターの状態が変わりました");
	case AdmissionEntryIssue::Terrain: return CloudbreakText("地形未载入", "terrain did not load", "地形を読み込めません");
	case AdmissionEntryIssue::GatehouseArt: return CloudbreakText("门楼未载入", "gatehouse did not load", "門楼を読み込めません");
	case AdmissionEntryIssue::RoomShellArt: return CloudbreakText("建筑未载入", "buildings did not load", "建物を読み込めません");
	case AdmissionEntryIssue::SiegeArt: return CloudbreakText("器械模型未载入", "siege models did not load", "攻城兵器モデルを読み込めません");
	case AdmissionEntryIssue::InteriorArt: return CloudbreakText("室内物件未载入", "interiors did not load", "室内を読み込めません");
	case AdmissionEntryIssue::GameplayScope: return CloudbreakText("已有活动占用战场", "another activity is active", "別のアクティビティが進行中です");
	case AdmissionEntryIssue::BattlefieldMount: return CloudbreakText("战场未能建立", "battlefield setup failed", "戦場を準備できません");
	case AdmissionEntryIssue::SiegeFixtures: return CloudbreakText("攻城器械未就位", "engines did not deploy", "攻城兵器を配置できません");
	case AdmissionEntryIssue::MasonryFixture: return CloudbreakText("西墙未就位", "west wall was not placed", "西壁を配置できません");
	default: return CloudbreakText("入场不可用", "entry unavailable", "入場できません");
	}
}

static void ShowCloudbreakAdmissionFailure(IsekaiSiegeTestMaps::Map map,const char* detail,const char* recovery) {
	auto message=IsekaiCastleBattle::AdmissionFailureMessage(map,detail,CloudbreakText);
	if (recovery && *recovery) {
		message+=CloudbreakText("。",". ","。");
		message+=recovery;
	}
	gGameUiSystem.ShowWorldFeedback(message, GameUiColor{.96f,.54f,.28f,1.f}, 4.f, true);
}

static void ReportCloudbreakEntryFailure(const char* reason,uint64_t visit,IsekaiSiegeTestMaps::Map map,
	const char* detail,bool visible=true,const char* recovery=nullptr) {
	std::fprintf(stderr,"[CloudbreakVisit] admission_failed=%s identity=%llu map=%s\n",reason,
		static_cast<unsigned long long>(visit),IsekaiSiegeTestMaps::ProfileFor(map).id);
	if (visible) ShowCloudbreakAdmissionFailure(map,detail,recovery);
}

static const char* CloudbreakPreflightDetail(IsekaiCastleBattle::AdmissionStage stage) {
	return stage==IsekaiCastleBattle::AdmissionStage::Waiting ?
		CloudbreakText("角色未站稳","footing not settled","接地が安定していません") : CloudbreakAdmissionTarget(stage);
}

static IsekaiCastleBattle::AdmissionReturnNotice CloudbreakBeforeDeploymentNotice(const CloudbreakTravel& travel,
	IsekaiCastleBattle::Side attemptedSide,IsekaiCastleBattle::AdmissionEntryIssue issue) {
	using namespace IsekaiCastleBattle;
	return {travel.identity,travel.epoch,{travel.player.id,travel.player.generation},travel.entranceNodeId,
		travel.siegeMap,attemptedSide,AdmissionReturnKind::BeforeDeployment,AdmissionStage::Waiting,issue};
}

static void ReportCloudbreakBeforeDeployment(const IsekaiCastleBattle::AdmissionReturnNotice& notice,const char* recovery=nullptr) {
	const auto* key=IsekaiCastleBattle::AdmissionEntryIssueKey(notice.issue);
	if (!key || !notice.map || !IsekaiSiegeTestMaps::IsKnown(*notice.map)) return;
	const bool matches=notice.IsVisibleAt(gGameWorld.GetWorldLifetimeEpoch(),
		{gGameplayPlayerEntity.id,gGameplayPlayerEntity.generation},notice.arenaNode);
	if (matches) gCloudbreakAdmissionNotice=notice;
	ReportCloudbreakEntryFailure(key,notice.visit,*notice.map,CloudbreakEntryIssueText(notice.issue),matches,recovery);
}

static void RememberCloudbreakAdmissionReturn(const CloudbreakTravel& travel,IsekaiCastleBattle::AdmissionReturnKind kind) {
	gCloudbreakAdmissionNotice={travel.identity,travel.epoch,{travel.player.id,travel.player.generation},
		travel.entranceNodeId,travel.siegeMap,travel.side,kind,travel.admissionStage};
}

static const char* CloudbreakArenaCommandHoldText(IsekaiCastleBattle::ArenaCommandHold hold) {
	using IsekaiCastleBattle::ArenaCommandHold;
	switch (hold) {
	case ArenaCommandHold::PreparingSiege:
		return CloudbreakText("正在准备攻守城战，请等待或取消。","Siege is preparing. Wait or cancel.",
			"攻城戦を準備中です。待機するか取り消してください。");
	case ArenaCommandHold::InSiege:
		return CloudbreakText("本局仍在进行，请从战场撤回。","A siege is active. Withdraw from the battlefield.",
			"攻城戦中です。戦場から撤退してください。");
	case ArenaCommandHold::Returning:
		return CloudbreakText("正在返回大地图，尚不能开战。","Returning to the world map; arena not ready.",
			"大マップへ帰還中です。まだ闘技場戦を開始できません。");
	case ArenaCommandHold::CleanupUnverified:
		return IsekaiCastleBattle::CleanupRecoveryText(IsIsekaiSandboxSessionProgressPersistenceEnabled(),CloudbreakText);
	default: return "";
	}
}

static std::string CloudbreakArenaNotice(EcsEntity player,std::uint32_t nodeId) {
	using namespace IsekaiCastleBattle;
	if (nodeId && nodeId==gIsekaiRoamingEncounterRuntime.arenaNodeId &&
		player.id==gGameplayPlayerEntity.id && player.generation==gGameplayPlayerEntity.generation) {
		const auto hold=CloudbreakArenaCommandHold();
		if (hold!=ArenaCommandHold::None) return CloudbreakArenaCommandHoldText(hold);
	}
	const auto& notice=gCloudbreakAdmissionNotice;
	if (!notice.IsVisibleAt(gGameWorld.GetWorldLifetimeEpoch(),{player.id,player.generation},nodeId)) return {};
	std::string text=AdmissionHistoryPrefix(*notice.map,notice.side,CloudbreakText);
	if (notice.kind==AdmissionReturnKind::Cancelled)
		return text+CloudbreakText("已取消集结","deployment cancelled","集結を取り消し");
	if (notice.kind==AdmissionReturnKind::RematchCancelled)
		return text+CloudbreakText("已取消重赛","rematch cancelled","再戦を取り消し");
	if (notice.kind==AdmissionReturnKind::BeforeDeployment) return text+CloudbreakEntryIssueText(notice.issue);
	if (notice.stage==AdmissionStage::Waiting)
		return text+CloudbreakText("角色未站稳，未开战","did not deploy; footing not settled","接地が安定せず未開戦");
	text+=CloudbreakText("未开战，未通过：","did not deploy; check failed: ","未開戦・未通過：");
	return text+CloudbreakAdmissionTarget(notice.stage);
}

static const char* CloudbreakReturnRecoveryMessage(IsekaiCastleBattle::VisitReturnStatus status,bool admissionFailed=false) {
	return IsekaiCastleBattle::ReturnRecoveryText(status,IsIsekaiSandboxSessionProgressPersistenceEnabled(),
		admissionFailed,CloudbreakText);
}

static void ShowCloudbreakReturnProgress(IsekaiCastleBattle::VisitReturnStatus status,const char* prior="",bool failed=false) {
	using IsekaiCastleBattle::VisitReturnStatus;
	gGameUiSystem.ShowWorldFeedback(std::string(prior)+CloudbreakReturnRecoveryMessage(status),failed || status==VisitReturnStatus::Unverified ?
		GameUiColor{.96f,.54f,.28f,1.f} : GameUiColor{.81f,.88f,.68f,1.f},3.f,true);
}

static bool QueueCloudbreakEntryAtNode(EcsEntity player,uint32_t nodeId,EcsEntity submitted,
	IsekaiCastleBattle::Side side,IsekaiCastleBattle::EntryRoute route,IsekaiSiegeTestMaps::Map map);

static void QueueConfirmedCloudbreakRematch(const IsekaiCastleBattle::ConfirmedRematch& request) {
	using namespace IsekaiCastleBattle;
	if (!QueueCloudbreakEntryAtNode({request.player.id,request.player.generation},request.arenaNode,{},request.side,
		EntryRoute::RecapRematch,request.map))
		ReportCloudbreakBeforeDeployment({request.visit,request.world,request.player,request.arenaNode,
			request.map,request.side,AdmissionReturnKind::BeforeDeployment,AdmissionStage::Waiting,AdmissionEntryIssue::RematchQueue});
}

// Consume the confirmed intent only when the normal destination publishes.
// Neither physics nor teardown is rerun here; the existing queue still
// requires the current entrance and applies its normal admission checks.
static void CompleteDeferredCloudbreakReturn() {
	using namespace IsekaiCastleBattle;
	const auto epoch=gGameWorld.GetWorldLifetimeEpoch();
	const auto visit=gCloudbreakReentry.AwaitedVisit(epoch);
	if (!visit || gCloudbreakTravel.departed || gCloudbreakTravel.pendingEntry!=EntryRoute::None ||
		IsekaiSiegeTestMaps::ActiveVisit() || !CloudbreakCampaignPhysicsReady()) return;
	const auto& eventScope=gGameWorld.GameplayEventScope();
	if (eventScope.Domain()!=EcsGameplayEventDomain::Campaign || eventScope.Visit()) return;
	const auto player=gGameplayPlayerEntity;
	const auto* controller=gGameWorld.GetPlayerController(player);
	const auto* combat=gGameWorld.GetCombatStats(player);
	if (!gGameWorld.IsAlive(player) || !controller || !controller->enabled || !combat || !combat->alive) return;
	ConfirmedRematch rematch{};
	if (gCloudbreakReentry.CompleteDestination(epoch,visit,{player.id,player.generation},true,gScenePhysics.visit,&rematch)) {
		std::printf("[CloudbreakVisit] return_destination_recovered=%llu destination_physics=%llu\n",
			static_cast<unsigned long long>(visit),static_cast<unsigned long long>(gScenePhysics.visit));
		std::fflush(stdout);
		if (rematch.Valid()) QueueConfirmedCloudbreakRematch(rematch);
		else if (const auto& notice=gCloudbreakAdmissionNotice;
			notice.visit==visit && notice.kind==AdmissionReturnKind::Blocked &&
			notice.IsVisibleAt(epoch,{player.id,player.generation},gIsekaiRoamingEncounterRuntime.arenaNodeId)) {
			ShowCloudbreakAdmissionFailure(*notice.map,CloudbreakPreflightDetail(notice.stage),
				CloudbreakReturnRecoveryMessage(VisitReturnStatus::Returned,true));
		} else ShowCloudbreakReturnProgress(VisitReturnStatus::Returned);
	}
}

static IsekaiCastleBattle::VisitReturnStatus ReturnFromCloudbreakCastle() {
	using IsekaiCastleBattle::VisitReturnStatus;
	const CloudbreakTravel old = gCloudbreakTravel;
	const bool sameVisitWorld=old.departed && old.epoch==gGameWorld.GetWorldLifetimeEpoch();
	const auto previousPhysicsVisit=gScenePhysics.visit;
	const bool arenaPhysicsWasActive=gScenePhysics.scene==IsekaiCastleMap::kLayer;
	IsekaiCastleBattle::VisitReleaseReceipt cleanup{};
	cleanup.sameWorld=sameVisitWorld;
	cleanup.preset=gCloudbreakCastle.Actors().Preset();
	const auto oldRoster=gCloudbreakCastle.Actors().Actors();
	const auto oldGeometry=gCloudbreakCastle.Structure().OwnedCollisionRoots();
	const auto oldFixtures=gCloudbreakWorks.OwnedFixtureRoots();
	const auto oldProjectiles=gCloudbreakWorks.OwnedProjectileRoots();
	std::vector<EcsEntity> combatShots;
	if (sameVisitWorld) {
		const auto baseline=gCloudbreakCastle.Actors().TransientBaseline();
		const auto through=gGameWorld.GetCombatTransientSerial();
		for (auto shot:gGameWorld.QueryProjectileEntities()) {
			const auto* item=gGameWorld.GetProjectile(shot);
			if (!item || item->creationSerial<=baseline) continue;
			const IsekaiCastleBattle::EntityRef owner{item->owner.id,item->owner.generation};
			if (std::any_of(oldRoster.begin(),oldRoster.end(),[&](auto body) {
				return IsekaiCastleBattle::IsVisitOwnedTransient(owner,{body.id,body.generation},
					item->creationSerial,baseline,through);
			})) combatShots.push_back(shot);
		}
	}
	const std::array oldMasonry{gCloudbreakMasonry.Wall(),gCloudbreakMasonry.DeckCap()};
	const auto retiredGroundMarks = gCloudbreakSurfaceMarks.GetActiveGroundMarkCount();
	const bool retiredPlayerStain = old.player.IsValid() && gCloudbreakSurfaceMarks.FindEntityStain(old.player.id)!=nullptr;
	gCloudbreakSurfaceMarks.Reset();
	if (LegionDevice::Siege(&gGameWorld)) {
		LegionDeviceView::Reset();
		LegionDevice::End();
	}
	gCastleRift.Clear(gGameWorld);
	gCloudbreakFrontline.Detach(gGameWorld);
	if (sameVisitWorld) gGameWorld.SetScopedWorldProjectileResolver(nullptr, nullptr);
	gCloudbreakWorks.Close(gGameWorld);
	gCloudbreakMasonry.Release(gGameWorld);
	gCloudbreakInteriorAssets={};
	gCloudbreakGatehouseAsset={};
	gCloudbreakFieldScreenAsset={};
	gCloudbreakCampAsset={};
	gCloudbreakWoodlandAsset={};
	gCloudbreakWallSupplyAssets={};
	gCloudbreakBattlementAsset={};
	gCloudbreakCurtainAsset={};
	gCloudbreakIntactBreachArt={};
	gHighridgeOpenBreachArt={};
	gCloudbreakRoomAssets={};
	gSiegeWardArt={};
	gCloudbreakCastle.Close(gGameWorld);
	gCloudbreakTravel = {};
	if (!sameVisitWorld) return VisitReturnStatus::Unverified;
	ResetCloudbreakTransientVfx(old.identity,"return");
	ClearAiBridgePlayerInputIntent();
	ClearAiBridgePlayerSemanticIntent();
	ClearAiBridgePlayerActionIntent();
	gPhysicsFixedAccumulator = 0.f;
	ResetPhysicsFixedPressedInputLatch();
	gGameUiSystem.CloseArenaPanel();
	SetIsekaiStrategicOverworldMode(true, "Cloudbreak Arena round closed");
	if (gGameWorld.IsAlive(old.player)) {
		const auto* beforeReturn = gGameWorld.GetCombatStats(old.player);
		const bool recoverLethalState = old.returnVitals.alive && beforeReturn && !beforeReturn->alive;
		const auto returnRevision=IsekaiCastleBattle::ReturnTravelRevision(old.returnVitals.deploymentRevision,
			beforeReturn ? beforeReturn->deploymentRevision : 0);
		WarpIsekaiGameplayPlayer(old.player, old.returnFeet, old.returnYaw, 0.f, true);
		// Lethal combat disables the input, motor and hurtbox and can leave a
		// ragdoll. Restore those before restoring the exact campaign snapshot.
		if (recoverLethalState) gGameWorld.RestoreCombatStats(old.player, 0.f);
		if (auto* stats = gGameWorld.GetCombatStats(old.player)) {
			*stats = old.returnVitals;
			stats->deploymentRevision=returnRevision;
		}
		if (old.hadActions)
			if (auto* action = gGameWorld.GetCombatActionState(old.player))
				*action = IsekaiCastleBattle::ReturnCampaignActions(old.returnActions);
		AlignIsekaiEncounterCameraToYaw(old.player, old.returnYaw);
		if (auto* rig=gGameWorld.GetThirdPersonCameraRig(old.player)) old.wardCamera.Restore(*rig);
		const auto* controller = gGameWorld.GetPlayerController(old.player);
		const auto* character = gGameWorld.GetPhysicsCharacter(old.player);
		const auto* hurtbox = gGameWorld.GetHurtbox(old.player);
		const auto* restored = gGameWorld.GetCombatStats(old.player);
		const auto* restoredPose = gGameWorld.GetTransform(old.player);
		cleanup.playerReturned=controller && controller->enabled && restored && restored->alive && restoredPose &&
			gIsekaiStrategicOverworldMode && old.player.id==gGameplayPlayerEntity.id && old.player.generation==gGameplayPlayerEntity.generation &&
			IsekaiCastleBattle::MatchesReturnAnchor(restoredPose->position.x-old.returnFeet.x,
				restoredPose->position.y-old.returnFeet.y,restoredPose->position.z-old.returnFeet.z);
		std::printf("[CloudbreakVisit] returned=%llu lethal_recovery=%d controller=%d character=%d hurtbox=%d movement_visit=%llu\n",
			static_cast<unsigned long long>(old.identity), recoverLethalState, controller && controller->enabled,
			character && character->enabled, hurtbox && hurtbox->enabled,static_cast<unsigned long long>(returnRevision));
		std::fflush(stdout);
	}
	auto& eventScope=gGameWorld.GameplayEventScope();
	cleanup.scopeReleased=eventScope.End(EcsGameplayEventDomain::CloudbreakPractice,old.identity) &&
		eventScope.Domain()==EcsGameplayEventDomain::Campaign && !eventScope.Visit();
	// Close has retired ECS roots, but the query world still owns the old
	// terrain/controllers until the portal's normal destination handoff.
	// Do it before returning a receipt or accepting another arena request.
	RefreshScenePhysicsAfterTravel();
	gGameWorld.UpdateWorldTransforms();
	cleanup.campaignPhysicsReady=IsekaiCastleBattle::HasReturnedScenePhysics(
		CloudbreakCampaignPhysicsReady(),
		arenaPhysicsWasActive,previousPhysicsVisit,gScenePhysics.visit);
	const auto isAlive=[](EcsEntity entity) { return gGameWorld.IsAlive(entity); };
	cleanup.roster=IsekaiCastleBattle::ObserveRetiredVisitRoots(oldRoster,old.player,isAlive);
	cleanup.geometry=IsekaiCastleBattle::ObserveRetiredVisitRoots(oldGeometry,old.player,isAlive);
	cleanup.fixtures=IsekaiCastleBattle::ObserveRetiredVisitRoots(oldFixtures,old.player,isAlive);
	cleanup.masonry=IsekaiCastleBattle::ObserveRetiredVisitRoots(oldMasonry,old.player,isAlive);
	cleanup.projectiles=IsekaiCastleBattle::ObserveRetiredVisitRoots(oldProjectiles,old.player,isAlive);
	cleanup.combatProjectiles=IsekaiCastleBattle::ObserveRetiredVisitRoots(combatShots,old.player,isAlive);
	const bool mapBindingReleased=!IsekaiSiegeTestMaps::ActiveVisit();
	const auto result=gCloudbreakReentry.ObserveReturn(old.epoch,old.identity,cleanup,mapBindingReleased,{old.player.id,old.player.generation},
		arenaPhysicsWasActive,previousPhysicsVisit);
	const bool rootsClean=cleanup.ReleasedArena() && mapBindingReleased;
	if (gCloudbreakReentry.AwaitedVisit(old.epoch)==old.identity) {
		std::printf("[CloudbreakVisit] return_destination_pending=%llu previous_physics=%llu\n",
			static_cast<unsigned long long>(old.identity),static_cast<unsigned long long>(previousPhysicsVisit));
	}
	std::printf("[SiegeTestMap] retired=%s visit=%llu binding_released=%d\n",
		IsekaiSiegeTestMaps::ProfileFor(old.siegeMap).id,static_cast<unsigned long long>(old.identity),mapBindingReleased);
	std::printf("[CloudbreakVisit] return_physics=%llu campaign_ready=%d arena_owned=%d previous_physics=%llu destination_physics=%llu\n",
		static_cast<unsigned long long>(old.identity),cleanup.campaignPhysicsReady,arenaPhysicsWasActive,
		static_cast<unsigned long long>(previousPhysicsVisit),static_cast<unsigned long long>(gScenePhysics.visit));
	std::printf("[CloudbreakVisit] return_cleanup=%llu clean=%d player=%d scope=%d roster=%zu/%zu geometry=%zu/%zu fixtures=%zu/%zu masonry=%zu/%zu siege_projectiles=%zu/%zu combat_projectiles=%zu/%zu roots_clean=%d\n",
		static_cast<unsigned long long>(old.identity),result==VisitReturnStatus::Returned,cleanup.playerReturned,cleanup.scopeReleased,
		cleanup.roster.live,cleanup.roster.checked,cleanup.geometry.live,cleanup.geometry.checked,
		cleanup.fixtures.live,cleanup.fixtures.checked,cleanup.masonry.live,cleanup.masonry.checked,
		cleanup.projectiles.live,cleanup.projectiles.checked,cleanup.combatProjectiles.live,cleanup.combatProjectiles.checked,rootsClean);
	if (!rootsClean) {
		const auto logResidue=[&](const char* group,const IsekaiCastleBattle::RetiredVisitRoots& observed) {
			if (!observed.firstLive.Valid()) return;
			std::fprintf(stderr,"[CloudbreakVisit] return_cleanup_residue=%llu group=%s entity=%u:%u\n",
				static_cast<unsigned long long>(old.identity),group,observed.firstLive.id,observed.firstLive.generation);
		};
		logResidue("roster",cleanup.roster);
		logResidue("geometry",cleanup.geometry);
		logResidue("fixtures",cleanup.fixtures);
		logResidue("masonry",cleanup.masonry);
		logResidue("siege_projectiles",cleanup.projectiles);
		logResidue("combat_projectiles",cleanup.combatProjectiles);
		std::fflush(stderr);
	}
	std::printf("[CloudbreakVisit] surface_marks_reset=%llu retired=%zu remaining=%zu player_stain_retired=%d player_stain_remaining=%d\n",
		static_cast<unsigned long long>(old.identity),retiredGroundMarks,gCloudbreakSurfaceMarks.GetActiveGroundMarkCount(),
		retiredPlayerStain,old.player.IsValid() && gCloudbreakSurfaceMarks.FindEntityStain(old.player.id)!=nullptr);
	std::fflush(stdout);
	return result;
}

static bool CloudbreakSourceAvailable() {
	return IsekaiSandboxSceneEnabled() && !IsAiNativeConstructionHostEnabled() &&
		!IsAiNativeTestWorldEnabled() && !DebugUiIsEditorModeEnabled() &&
		gCloudbreakReentry.AllowsEntry(gGameWorld.GetWorldLifetimeEpoch()) &&
		!gAiNativeOutdoorWorldTerrain.Configured() && !IsekaiSiegePractice::HasCourt(SelectedSiegePractice());
}

static const IsekaiOverworldNodeRuntime* FindCloudbreakArenaOrigin(uint32_t nodeId, const DirectX::XMFLOAT3& feet) {
	const auto* node = FindIsekaiOverworldNodeConst(nodeId);
	if (!node) return nullptr;
	const float reach = node->radius + 1.8f;
	return IsekaiCastleBattle::IsArenaReturnNode(nodeId,gIsekaiRoamingEncounterRuntime.arenaNodeId,
		node->type==IsekaiOverworldNodeType::Arena, SceneDistanceSqXZ(feet,node->position)<=reach*reach) ? node : nullptr;
}

static bool HasCloudbreakArenaProjection(const IsekaiOverworldNodeRuntime& node,
	IsekaiCastleBattle::EntryRoute route,EcsEntity submitted) {
	const auto live=node.visualEntity;
	return IsekaiCastleBattle::IsCurrentArenaProjection(route,{submitted.id,submitted.generation},
		{live.id,live.generation},gGameWorld.IsAlive(live));
}

static bool QueueCloudbreakEntryAtNode(EcsEntity player,uint32_t nodeId,EcsEntity submitted,
	IsekaiCastleBattle::Side side,IsekaiCastleBattle::EntryRoute route,IsekaiSiegeTestMaps::Map map) {
	using namespace IsekaiCastleBattle;
	if (!IsSide(side) || !IsekaiSiegeTestMaps::IsKnown(map) || !HasEntrySource(route,{submitted.id,submitted.generation}) ||
		!CloudbreakSourceAvailable() || !gIsekaiStrategicOverworldMode || gCloudbreakTravel.pendingEntry!=EntryRoute::None ||
		gCloudbreakTravel.departed || gCloudbreakNextIdentity == 0 || !gGameWorld.IsAlive(player) ||
		player.id != gGameplayPlayerEntity.id || player.generation != gGameplayPlayerEntity.generation ||
		gIsekaiRoamingEncounterRuntime.active || gIsekaiArenaSession.active || IsGameplayArenaActive(gGameWorld)) return false;
	const auto* pose = gGameWorld.GetTransform(player);
	const auto* vitals = gGameWorld.GetCombatStats(player);
	const auto* node = pose ? FindCloudbreakArenaOrigin(nodeId,pose->position) : nullptr;
	if (!node || !vitals || !vitals->alive || !gGameWorld.IsCharacterDeployed(player) ||
		(route==EntryRoute::ArenaMenu && !HasCloudbreakArenaProjection(*node,route,submitted))) return false;
	gCloudbreakAdmissionNotice={};
	gCloudbreakTravel.player = player;
	gCloudbreakTravel.entranceNodeId = nodeId;
	gCloudbreakTravel.submittedEntrance = submitted;
	gCloudbreakTravel.epoch = gGameWorld.GetWorldLifetimeEpoch();
	gCloudbreakTravel.identity = gCloudbreakNextIdentity++;
	gCloudbreakTravel.side = side;
	gCloudbreakTravel.siegeMap=map;
	gCloudbreakTravel.entryResources.sourceDeployment=vitals->deploymentRevision;
	const auto queuedAt=std::chrono::steady_clock::now();
	if (route==EntryRoute::RecapRematch) gCloudbreakTravel.rematchQueuedAt=queuedAt;
	if (CloudbreakFrameTimingRequested()) gCloudbreakTravel.entryTimingStart=queuedAt;
	gCloudbreakTravel.pendingEntry = route;
	return true;
}

static bool TryQueueCloudbreakEntry(EcsEntity player,EcsEntity entrance,IsekaiCastleBattle::Side side,IsekaiSiegeTestMaps::Map map) {
	return QueueCloudbreakEntryAtNode(player,gIsekaiRoamingEncounterRuntime.arenaNodeId,entrance,side,
		IsekaiCastleBattle::EntryRoute::ArenaMenu,map);
}

static bool CloudbreakRecapActive() {
	return gCloudbreakTravel.departed && gCloudbreakCastle.Phase() == IsekaiCastleBattle::VisitPhase::Settlement;
}

static bool CloudbreakDeploymentActive() {
	return gCloudbreakTravel.departed && gCloudbreakCastle.Phase() == IsekaiCastleBattle::VisitPhase::Staged;
}

static bool CloudbreakOwnsHumanInput(const EcsInputSnapshot& humanInput) {
	return !IsekaiArenaAutomationInputOnly() && gMainWindowHwnd && GetForegroundWindow() == gMainWindowHwnd && !humanInput.debugCameraActive &&
		!gLastCapturedInputBlockedByDebugUi && !gLastCapturedInputBlockedByEditor && !gGameUiSystem.IsPanelOpen();
}

static void CancelCloudbreakEntryOrDeployment(const EcsInputSnapshot& humanInput) {
	using namespace IsekaiCastleBattle;
	if (!humanInput.pausePressed || !CloudbreakOwnsHumanInput(humanInput)) return;
	if (const auto request=gCloudbreakReentry.CancelRematch(gGameWorld.GetWorldLifetimeEpoch(),
		{gGameplayPlayerEntity.id,gGameplayPlayerEntity.generation})) {
		gCloudbreakAdmissionNotice={request->visit,request->world,request->player,request->arenaNode,request->map,
			request->side,AdmissionReturnKind::RematchCancelled,AdmissionStage::Waiting};
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("已取消重赛，继续返回竞技场。","Rematch cancelled. Returning to the arena.",
			"再戦を取り消しました。闘技場に戻ります。"),GameUiColor{.81f,.88f,.68f,1.f},3.f,true);
		return;
	}
	auto& travel=gCloudbreakTravel;
	if (travel.pendingEntry!=EntryRoute::None && !travel.departed &&
		MatchesEntryPlayer({travel.player.id,travel.player.generation},{gGameplayPlayerEntity.id,gGameplayPlayerEntity.generation},
			travel.epoch,gGameWorld.GetWorldLifetimeEpoch()) && gGameWorld.IsAlive(travel.player)) {
		const bool rematch=travel.pendingEntry==EntryRoute::RecapRematch;
		RememberCloudbreakAdmissionReturn(travel,rematch ? AdmissionReturnKind::RematchCancelled : AdmissionReturnKind::Cancelled);
		std::printf("[CloudbreakVisit] %s=%llu\n",rematch ? "rematch_projection_cancelled" : "entry_load_cancelled",
			static_cast<unsigned long long>(travel.identity));
		std::fflush(stdout);
		IsekaiCastleTerrain::CancelPreparationFor(travel.identity);
		travel={}; // No battle has been mounted. Keep the restored campaign and player exactly where they are.
		gGameUiSystem.ShowWorldFeedback(rematch
			? CloudbreakText("已取消重赛，仍在原入口。", "Rematch cancelled. You are at the arena entrance.", "再戦を取り消しました。闘技場の入口にいます。")
			: CloudbreakText("已取消准备，仍在竞技场入口。", "Preparation cancelled. You are at the arena entrance.", "準備を取り消しました。闘技場の入口にいます。"),
			GameUiColor{.81f,.88f,.68f,1.f}, 3.f, true);
		return;
	}
	if (!CloudbreakDeploymentActive()) return;
	std::printf("[CloudbreakVisit] deployment_cancelled=%llu step=%llu\n",
		static_cast<unsigned long long>(gCloudbreakTravel.identity),
		static_cast<unsigned long long>(gCloudbreakTravel.physicsStep));
	std::fflush(stdout);
	RememberCloudbreakAdmissionReturn(gCloudbreakTravel,IsekaiCastleBattle::AdmissionReturnKind::Cancelled);
	ShowCloudbreakReturnProgress(ReturnFromCloudbreakCastle(),
		CloudbreakText("已取消集结。","Deployment cancelled. ","集結を取り消しました。"));
}

static bool CloudbreakCanRematch() {
	const auto& travel = gCloudbreakTravel;
	const auto* settlement=travel.settlement.ForVisit(travel.identity);
	return CloudbreakRecapActive() && settlement && IsekaiCastleBattle::CanRematch(settlement->outcome) &&
		CloudbreakSourceAvailable() && gCloudbreakNextIdentity != 0 && travel.returnVitals.alive &&
		travel.epoch == gGameWorld.GetWorldLifetimeEpoch() && gGameWorld.IsAlive(travel.player) &&
		travel.player.id == gGameplayPlayerEntity.id && travel.player.generation == gGameplayPlayerEntity.generation &&
		FindCloudbreakArenaOrigin(travel.entranceNodeId,travel.returnFeet)!=nullptr;
}

static const char* CloudbreakSettlementTitle(IsekaiCastleBattle::Outcome result) {
	using IsekaiCastleBattle::Outcome;
	switch (result) {
	case Outcome::AttackersWin: return CloudbreakText("攻方获胜", "Attackers win", "攻撃側の勝利");
	case Outcome::DefendersWin: return CloudbreakText("守方获胜", "Defenders win", "防衛側の勝利");
	case Outcome::Draw: return CloudbreakText("双方战尽", "Both forces lost", "両軍全滅");
	case Outcome::AttackersWithdrew: return CloudbreakText("攻方撤退", "Attackers withdrew", "攻撃側が撤退");
	case Outcome::DefendersWithdrew: return CloudbreakText("守方撤退", "Defenders withdrew", "防衛側が撤退");
	default: return CloudbreakText("战局中止", "Battle stopped", "戦闘中止");
	}
}

static void FinishCloudbreakBattle(CloudbreakTravel& travel) {
	using namespace IsekaiCastleBattle;
	const auto& round = gCloudbreakCastle.CurrentRound();
	if (round.Finished() && travel.identity && round.RoundId()==travel.identity &&
		travel.epoch==gGameWorld.GetWorldLifetimeEpoch() && !travel.settlement.ForVisit(travel.identity)) {
		if (auto* playerStats=gGameWorld.GetCombatStats(travel.player);
			playerStats && playerStats->siegeGuardVisit==travel.identity) playerStats->siegeGuardVisit=0;
		RecapAssets conditions{};
		const auto handles=gCloudbreakWorks.RecapAssets();
		static_assert(std::tuple_size_v<RecapAssets> == std::tuple_size_v<decltype(handles)>);
		for (std::size_t i=0; i<handles.size(); ++i) {
			if (!gGameWorld.IsAlive(handles[i])) continue;
			const auto* asset=gGameWorld.GetDamageableWorld(handles[i]);
			if (!asset) continue;
			const auto assetSide=i<4 ? Side::Attackers : Side::Defenders;
			const auto faction=assetSide==round.PlayerSide() ? EcsCombatFaction::Player : EcsCombatFaction::Enemy;
			conditions[i]=RecordAssetCondition(asset->siegeRound==round.RoundId() && asset->faction==faction,
				asset->durability,asset->maxDurability,asset->enabled,asset->destroyed);
		}
		if (travel.settlement.Capture(travel.identity,round,conditions)) {
			const auto& record=*travel.settlement.ForVisit(travel.identity);
			const auto& roster=gCloudbreakCastle.Actors();
			// Climb and work ownership still exist here, before SetFighting
			// clears them. Capture no candidate from an invalid/forced result.
			travel.victoryGesture.Arm(record,travel.epoch,travel.siegeMap,roster.Preset(),
				gCloudbreakCastle.HasSyntheticRecap(),roster.Slots(),[&](std::size_t i) -> EntityRef {
					const auto actor=roster.Actors()[i];
					if (!gGameWorld.IsAlive(actor) || !gGameWorld.IsCharacterDeployed(actor)) return {};
					const auto* stats=gGameWorld.GetCombatStats(actor);
					const auto* ground=gGameWorld.GetGrounding(actor);
					if (!stats || !stats->alive || !(stats->health>0.f) || !ground || !ground->grounded ||
						gGameWorld.TraversalLandingPending(actor) || gCloudbreakFrontline.ReadClimbArt(gGameWorld,actor) ||
						gCloudbreakFrontline.ReadSidearmArt(gGameWorld,actor) ||
						gCloudbreakWorks.HadWorkPoseAtSettlement(gGameWorld,actor)) return {};
					return {actor.id,actor.generation};
				});
			const auto id=static_cast<unsigned long long>(record.roundId);
			const auto& a=record.assets;
			std::printf("[CloudbreakVisit] settlement=%llu outcome=%u attack_alive=%u defense_alive=%u decision_step=%llu verified_roster_step=%llu\n",
				id,static_cast<unsigned>(record.outcome),static_cast<unsigned>(record.attackers.remaining),
				static_cast<unsigned>(record.defenders.remaining),static_cast<unsigned long long>(record.decisionStep),
				static_cast<unsigned long long>(record.lastVerifiedStep));
			const auto dropped=round.BelowBattlefieldMember();
			if (dropped.Valid()) std::printf("[CloudbreakVisit] roster_below_battlefield=%llu step=%llu member=%u:%u\n",
				id,static_cast<unsigned long long>(record.decisionStep),dropped.id,dropped.generation);
			std::printf("[CloudbreakVisit] settlement_assets=%llu ram=%u arc=%u west_ladder=%u east_ladder=%u bolt=%u gate=%u west_wall=%u\n",
				id,static_cast<unsigned>(a[0]),static_cast<unsigned>(a[1]),static_cast<unsigned>(a[2]),
				static_cast<unsigned>(a[3]),static_cast<unsigned>(a[4]),static_cast<unsigned>(a[5]),static_cast<unsigned>(a[6]));
			std::fflush(stdout);
		}
	}
	gCloudbreakWorks.SetFighting(gGameWorld,false);
}

static void LogCloudbreakEntryTime(const CloudbreakTravel& travel,const char* milestone) {
	if (!travel.entryTimingStart) return;
	const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-*travel.entryTimingStart).count();
	std::printf("[CloudbreakEntryTiming] round=%llu pid=%lu milestone=%s elapsedMs=%.6f\n",
		static_cast<unsigned long long>(travel.identity),static_cast<unsigned long>(GetCurrentProcessId()),milestone,ms);
}

static void LogCloudbreakLoadItem(const CloudbreakTravel& travel,const char* item,const char* state) {
	std::printf("[CloudbreakEntryLoad] round=%llu frame=%llu item=%s state=%s\n",
		static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(gAiBridgeFrameCounter),item,state);
	std::fflush(stdout);
}

static void AdvanceCloudbreakEntry(ID3D12GraphicsCommandList* cmd) {
	using namespace IsekaiCastleBattle;
	auto& travel = gCloudbreakTravel;
	const auto route=travel.pendingEntry;
	if (route==EntryRoute::None) return;
	const auto reportEarly=[&](AdmissionEntryIssue issue) {
		ReportCloudbreakBeforeDeployment(CloudbreakBeforeDeploymentNotice(travel,travel.side,issue));
	};
	const auto failEarly=[&](AdmissionEntryIssue issue) {
		IsekaiCastleTerrain::CancelPreparationFor(travel.identity);
		reportEarly(issue);
		travel={};
	};
	if (!CloudbreakSourceAvailable() || !cmd || !gHDRFBO || !gIsekaiStrategicOverworldMode ||
		!MatchesEntryPlayer({travel.player.id,travel.player.generation},{gGameplayPlayerEntity.id,gGameplayPlayerEntity.generation},
			travel.epoch,gGameWorld.GetWorldLifetimeEpoch()) || !gGameWorld.IsAlive(travel.player) ||
		(route==EntryRoute::RecapRematch && gGameUiSystem.IsPanelOpen()) ||
		gIsekaiRoamingEncounterRuntime.active || gIsekaiArenaSession.active || IsGameplayArenaActive(gGameWorld)) {
		failEarly(AdmissionEntryIssue::HostUnavailable);
		return;
	}
	const auto* pose = gGameWorld.GetTransform(travel.player);
	const auto* stats = gGameWorld.GetCombatStats(travel.player);
	const auto* origin = pose ? FindCloudbreakArenaOrigin(travel.entranceNodeId,pose->position) : nullptr;
	if (!pose || !stats || !stats->alive || !origin) {
		failEarly(route==EntryRoute::RecapRematch ? AdmissionEntryIssue::RematchOrigin : AdmissionEntryIssue::StaleArenaMarker);
		return;
	}
	const auto sourceDeployment=InspectSourceDeployment(travel.entryResources.sourceDeployment,
		stats->deploymentRevision,gGameWorld.IsCharacterDeployed(travel.player));
	if (sourceDeployment!=AdmissionEntryIssue::None) {
		failEarly(sourceDeployment);
		return;
	}
	const auto admittedProjection=origin->visualEntity;
	auto& resources=travel.entryResources;
	const double queuedSeconds=travel.rematchQueuedAt
		? std::chrono::duration<double>(std::chrono::steady_clock::now()-*travel.rematchQueuedAt).count() : -1.;
	// The rematch deadline bounds acquiring the restored projection, not the
	// subsequent load. Once acquired, its exact generation must stay live.
	const auto binding=resources.announced
		? (HasCloudbreakArenaProjection(*origin,EntryRoute::ArenaMenu,resources.boundProjection)
			? ArenaProjectionBinding::Proceed : ArenaProjectionBinding::Reject)
		: DecideArenaProjectionBinding(route,{travel.submittedEntrance.id,travel.submittedEntrance.generation},
			{admittedProjection.id,admittedProjection.generation},gGameWorld.IsAlive(admittedProjection),queuedSeconds);
	if (binding==ArenaProjectionBinding::WaitForReturn) {
		if (!travel.rematchWaitAnnounced) {
			travel.rematchWaitAnnounced=true;
			std::printf("[CloudbreakVisit] rematch_projection_wait=%llu arena_node=%u\n",
				static_cast<unsigned long long>(travel.identity),travel.entranceNodeId);
			std::fflush(stdout);
			gGameUiSystem.ShowWorldFeedback(CloudbreakText("重赛：等待入口恢复。Esc／菜单键取消。",
				"Rematch: waiting for the arena. Esc / Menu cancels.","再戦：闘技場を復元中。Esc／メニューで取り消し。"),
				GameUiColor{.81f,.88f,.68f,1.f}, static_cast<float>(kRematchProjectionWaitSeconds), true);
		}
		return; // Let the normal scene restore publish its own marker. Nothing is mounted here.
	}
	if (binding==ArenaProjectionBinding::Reject) {
		failEarly(route==EntryRoute::RecapRematch ? AdmissionEntryIssue::RematchOrigin : AdmissionEntryIssue::StaleArenaMarker);
		return;
	}
	// Keep the real entrance and its render loop live until preparation is
	// complete. Each ordinary frame records at most one upload unit using the
	// existing command list; no battle entities or permissions are staged here.
	const auto& modelPlan=IsekaiSiegeAdmissionAssets::For(travel.siegeMap);
	const auto modelCount=modelPlan.count;
	const bool prepareEffects=DebugSetting_EffectsEnabled();
	const auto showPreparation=[&](std::size_t prepared) {
		resources.lastNotice=std::chrono::steady_clock::now();
		const auto progress=std::to_string(prepared)+"/"+std::to_string(modelCount+2+(prepareEffects ? 1 : 0));
		const auto name=std::string(IsekaiSiegeTestMaps::Name(travel.siegeMap,CloudbreakText));
		const auto message=std::string(CloudbreakText("正在准备 ","Preparing ","準備中 "))+name+" "+progress+
			CloudbreakText(" · Esc／菜单键取消", " · Esc / Menu to cancel", " · Esc／メニューで取り消し");
		gGameUiSystem.ShowWorldFeedback(message,GameUiColor{.81f,.88f,.68f,1.f},1.5f,true);
	};
	if (!resources.announced) {
		resources.boundProjection=admittedProjection;
		resources.announced=true;
		showPreparation(0);
		LogCloudbreakLoadItem(travel,"preparation","queued");
		return; // Present the real entrance and the notice before the first cook.
	}
#if !defined(ISEKAI_GY31_ARENA) && !defined(ISEKAI_DAWN_AUTHORING)
	// Cold driver creation can take hundreds of ms per compute pipeline.
	// Share the castle's visible, cancellable loading path with asset uploads.
	if(GetEnvironmentFlag(L"DX12_ISEKAI_SIEGE_DEVICE",true) &&
		GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_DEVICE",GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_GPU_FIELD",true)) &&
		!LegionDevice::WarmCastlePrograms()) {
		showPreparation(0);
		return;
	}
#endif
	const auto layout=gHDRFBO->GetForwardTargetLayout();
	if (!resources.terrainTargets || !(*resources.terrainTargets==layout)) {
		TerrainRendererLightingResources lighting{};
		lighting.diffuseIrradianceCubeMap=sDiffuseIrradianceCubeMap;
		lighting.prefilteredColorCubeMap=sPrefilteredColorCubeMap;
		lighting.brdfLut=sBRDFLUT;
		if (!resources.terrainPreparing) {
			resources.terrainPreparing=true;
			LogCloudbreakLoadItem(travel,"terrain","begin");
		}
		const auto preparation=IsekaiCastleTerrain::PrepareStep(cmd,lighting,layout);
		if (preparation==TerrainRenderer::PreparationStep::Failed) {
			failEarly(AdmissionEntryIssue::Terrain);
			return;
		}
		if (preparation==TerrainRenderer::PreparationStep::Pending) {
			if (std::chrono::steady_clock::now()-resources.lastNotice>=std::chrono::seconds(1))
				showPreparation(resources.nextModel);
			return;
		}
		resources.terrainPreparing=false;
		resources.terrainTargets=layout;
		showPreparation(resources.nextModel+1);
		LogCloudbreakLoadItem(travel,"terrain","ready");
		return;
	}
	if (resources.nextModel<modelCount) {
		using IsekaiSiegeAdmissionAssets::Kind;
		const auto& model=modelPlan.models[resources.nextModel];
		const auto path=model.path;
		RenderAssetHandle* asset=nullptr;
		auto issue=AdmissionEntryIssue::GatehouseArt;
		switch (model.kind) {
		case Kind::Gatehouse: asset=&resources.gatehouse; break;
		case Kind::Room: asset=&resources.rooms[model.slot]; issue=AdmissionEntryIssue::RoomShellArt; break;
		case Kind::Work: asset=&resources.works[model.slot]; issue=AdmissionEntryIssue::SiegeArt; break;
		case Kind::Interior: asset=&resources.interiors[model.slot]; issue=AdmissionEntryIssue::InteriorArt; break;
		case Kind::FieldScreen: asset=&resources.fieldScreen; issue=AdmissionEntryIssue::SiegeArt; break;
		case Kind::Battlements: asset=&resources.battlements; break;
		case Kind::Curtain: asset=&resources.curtain; break;
		case Kind::IntactBreach: asset=&resources.intactBreach; break;
		case Kind::Camp: asset=&resources.camp; issue=AdmissionEntryIssue::SiegeArt; break;
		case Kind::WallSupply: asset=&resources.wallSupply[model.slot]; issue=AdmissionEntryIssue::InteriorArt; break;
		case Kind::Woodland: asset=&resources.woodland; issue=AdmissionEntryIssue::Terrain; break;
		case Kind::WardShells:
			if (model.slot<resources.wardArt.size()) asset=&resources.wardArt[model.slot];
			issue=AdmissionEntryIssue::RoomShellArt;
			break;
		case Kind::OpenBreach: asset=&resources.highridgeOpenBreach; break;
		}
		if (!asset || !path) {
			failEarly(issue);
			return;
		}
		LogCloudbreakLoadItem(travel,path,"begin");
		const bool trackAssetStage=travel.siegeMap==IsekaiSiegeTestMaps::Map::City &&
			!GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true) &&
			GetEnvironmentFlag(L"DX12_ISEKAI_MISTBANK_LOAD_TRACE",false);
		IsekaiSiegeAssetLoadTrace::Scope assetStage(trackAssetStage,travel.identity,gAiBridgeFrameCounter,path);
		if (EnsureEditorModelAssetLoaded(cmd,path)) {
			IsekaiSiegeAssetLoadTrace::Mark("find_published_handle");
			if (const auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(path))) *asset=slot->asset;
		}
		if (!asset->IsValid()) {
			std::fprintf(stderr,"[CloudbreakEntryLoad] missing=%s\n",path);
			failEarly(issue);
			return;
		}
		showPreparation(++resources.nextModel+1);
		LogCloudbreakLoadItem(travel,path,"ready");
		return;
	}
	if (prepareEffects && (!resources.effectsTargets || *resources.effectsTargets!=layout)) {
		if (!resources.effectsPreparing) {
			resources.effectsPreparing=true;
			LogCloudbreakLoadItem(travel,"battle_effects","begin");
		}
		const auto ready=gEffectsRenderer.PrepareBattlefieldStep(cmd,layout.formats[0],layout.depthFormat,
			resources.nextEffectTexture);
		if (ready==EffectsRenderer::BattlefieldPrepareStep::Pending) {
			if (std::chrono::steady_clock::now()-resources.lastNotice>=std::chrono::seconds(1))
				showPreparation(modelCount+1);
			return;
		}
		resources.effectsTargets=layout;
		resources.effectsPreparing=false;
		showPreparation(modelCount+2);
		// Missing optional visuals keep their normal draw fallback. Do not
		// claim a warm cache or block a valid battle on an unsupported asset.
		LogCloudbreakLoadItem(travel,"battle_effects",
			ready==EffectsRenderer::BattlefieldPrepareStep::Ready ? "ready" : "fallback");
		return;
	}
	if (resources.surfaceMarkTarget != layout.formats[0]) {
		// The first real blood/scorch mark used to allocate resources and
		// compile this exact PSO in the fighting frame. Prepare before
		// admission, but do not create any marks or stage a battle entity.
		LogCloudbreakLoadItem(travel,"surface_marks","begin");
		const auto start=std::chrono::steady_clock::now();
		const bool ready=gSurfaceMarkRenderer.Prepare(layout.formats[0]);
		const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
		std::printf("[CloudbreakSurfaceMarkPrepare] colorFormat=%u ready=%u cpuMs=%.3f\n",
			static_cast<unsigned>(layout.formats[0]),ready?1u:0u,elapsed);
		resources.surfaceMarkTarget=layout.formats[0];
		showPreparation(modelCount+2+(prepareEffects ? 1 : 0));
		LogCloudbreakLoadItem(travel,"surface_marks",ready ? "ready" : "fallback");
		return; // ordinary draw can still retry unsupported/transient preparation
	}
	travel.pendingEntry=EntryRoute::None;
	travel.rematchQueuedAt.reset();
	LogCloudbreakLoadItem(travel,"mount","begin");
	travel.returnVitals = *stats;
	travel.returnFeet = pose->position;
	travel.returnYaw = pose->rotationEulerRadians.y;
	if (const auto* action = gGameWorld.GetCombatActionState(travel.player)) {
		travel.hadActions = true;
		travel.returnActions = *action;
	}
	// Consume campaign traces at the old pose before the shared player moves.
	if (gCloudbreakCastle.Phase()!=VisitPhase::Unmounted || gCloudbreakCastle.Structure().Mounted() ||
		gCloudbreakCastle.Actors().IsPrepared() || gCloudbreakWorks.HasMount() ||
		gCloudbreakMasonry.CurrentPhase()!=IsekaiCastleBreach::Phase::Empty) {
		gCloudbreakReentry.ObserveRelease(travel.epoch,travel.identity,false);
		failEarly(AdmissionEntryIssue::BattlefieldMount);
		return; // A failed new reservation cannot tear down a previous owner.
	}
	RebindSurfaceMarksForWorld();
	ConsumeCombatPresentationSurfaceMarks();
	ConsumeGameplaySurfaceBlood();
	if (!gGameWorld.GameplayEventScope().TryBegin(EcsGameplayEventDomain::CloudbreakPractice,travel.identity)) {
		failEarly(AdmissionEntryIssue::GameplayScope);
		return;
	}
	gCloudbreakSurfaceMarks.Reset();
	std::vector<EcsEntity> rejectedMountRoots;
	const auto abortMount = [&](AdmissionEntryIssue issue) {
		const auto notice=CloudbreakBeforeDeploymentNotice(travel,travel.side,issue);
		const auto visit=travel.identity,epoch=travel.epoch;
		const auto player=travel.player;
		VisitMountRollbackReceipt rollback{};
		rollback.sameWorld=epoch==gGameWorld.GetWorldLifetimeEpoch();
		if (rollback.sameWorld) {
			// Retain exact roots from already rejected child stages as
			// well as successful stages still held by this attempt.
			const auto record=[&](const auto& roots) {
				rejectedMountRoots.insert(rejectedMountRoots.end(),roots.begin(),roots.end());
			};
			record(gCloudbreakCastle.Actors().Actors());
			record(gCloudbreakCastle.Structure().OwnedCollisionRoots());
			record(gCloudbreakWorks.OwnedFixtureRoots());
			record(gCloudbreakWorks.OwnedProjectileRoots());
			record(std::array{gCloudbreakMasonry.Wall(),gCloudbreakMasonry.DeckCap()});
			gCastleRift.Clear(gGameWorld);
			gCloudbreakMasonry.Release(gGameWorld);
			gCloudbreakWorks.Close(gGameWorld);
			gCloudbreakCastle.Close(gGameWorld);
			auto& scope=gGameWorld.GameplayEventScope();
			rollback.scopeReleased=scope.End(EcsGameplayEventDomain::CloudbreakPractice,visit) &&
				scope.Domain()==EcsGameplayEventDomain::Campaign && !scope.Visit();
			const auto* foot=gGameWorld.GetTransform(player);
			const auto* vitals=gGameWorld.GetCombatStats(player);
			rollback.campaignRetained=gIsekaiStrategicOverworldMode &&
				MatchesEntryPlayer({player.id,player.generation},{gGameplayPlayerEntity.id,gGameplayPlayerEntity.generation},
					epoch,gGameWorld.GetWorldLifetimeEpoch()) && foot && vitals && vitals->alive &&
				vitals->deploymentRevision==travel.returnVitals.deploymentRevision &&
				MatchesReturnAnchor(foot->position.x-travel.returnFeet.x,foot->position.y-travel.returnFeet.y,
					foot->position.z-travel.returnFeet.z);
			rollback.roots=ObserveRetiredVisitRoots(rejectedMountRoots,player,
				[&](EcsEntity root) { return gGameWorld.IsAlive(root); });
		}
		IsekaiCastleTerrain::CancelPreparationFor(visit);
		rollback.preparationReleased=!IsekaiCastleTerrain::PreparingFor(visit);
		travel = {};
		rollback.mapReleased=!IsekaiSiegeTestMaps::ActiveVisit();
		if (rollback.sameWorld) gCloudbreakReentry.ObserveRelease(epoch,visit,rollback.AllowsRetry());
		ReportCloudbreakBeforeDeployment(notice,MountRollbackRecoveryText(rollback,
			IsIsekaiSandboxSessionProgressPersistenceEnabled(),CloudbreakText));
		std::printf("[CloudbreakVisit] mount_rollback=%llu clean=%d roots=%zu/%zu scope=%d preparation=%d map=%d campaign=%d\n",
			static_cast<unsigned long long>(visit),rollback.AllowsRetry(),rollback.roots.live,rollback.roots.checked,
			rollback.scopeReleased,rollback.preparationReleased,rollback.mapReleased,rollback.campaignRetained);
		std::fflush(stdout);
	};
	const auto preset=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_DEFENDER_TRIAL",false) &&
		IsekaiSiegeTestMaps::AllowsCloudbreakDrill(travel.siegeMap,
			GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true),GetEnvironmentFlag(L"DX12_AI_BRIDGE",true))
		? RosterPreset::DefenderTrial : RosterPreset::Standard;
	IsekaiMistbankServiceArt::WardArtReadiness wardArtReady{};
	for (std::size_t slot=0;slot<wardArtReady.size();++slot) wardArtReady[slot]=resources.wardArt[slot].IsValid();
	const IsekaiCastleMap::MistbankFrontageArtReadiness frontageArtReady{
		resources.curtain.IsValid(),resources.fieldScreen.IsValid()};
	if (!gCloudbreakCastle.Stage(gGameWorld,travel.identity,travel.identity,travel.side,travel.player,preset,
		&rejectedMountRoots,wardArtReady,frontageArtReady)) {
		abortMount(AdmissionEntryIssue::BattlefieldMount);
		return;
	}
	if (!gCloudbreakWorks.Stage(gGameWorld,travel.identity,travel.identity,travel.side,gCloudbreakCastle.Actors(),
		resources.works,&rejectedMountRoots)) {
		abortMount(AdmissionEntryIssue::SiegeFixtures);
		return;
	}
	if (!gCloudbreakMasonry.Mount(gGameWorld,travel.identity,travel.side,&rejectedMountRoots) ||
		!gCloudbreakWorks.SetMasonryTarget(gGameWorld,gCloudbreakMasonry.Wall())) {
		abortMount(AdmissionEntryIssue::MasonryFixture);
		return;
	}
	auto* activePlayerStats=gGameWorld.GetCombatStats(travel.player); // Roster creation can reallocate the pool.
	if (!activePlayerStats || activePlayerStats->deploymentRevision!=travel.returnVitals.deploymentRevision) {
		abortMount(AdmissionEntryIssue::PlayerChanged);
		return;
	}
	const auto entryRevision=IsekaiCastleBattle::NextTravelRevision(activePlayerStats->deploymentRevision);
	activePlayerStats->deploymentRevision=entryRevision;
	gGameWorld.SetScopedWorldProjectileResolver(&gCloudbreakWorks,ObserveCloudbreakWorldProjectile,
		IsekaiCastleBattle::BattleWorks::SampleWorldProjectileGeometry);
	gCloudbreakInteriorAssets=resources.interiors;
	gCloudbreakGatehouseAsset=resources.gatehouse;
	gCloudbreakFieldScreenAsset=resources.fieldScreen;
	gCloudbreakCampAsset=resources.camp;
	gCloudbreakWoodlandAsset=resources.woodland;
	gCloudbreakWallSupplyAssets=resources.wallSupply;
	gCloudbreakBattlementAsset=resources.battlements;
	gCloudbreakCurtainAsset=resources.curtain;
	gCloudbreakIntactBreachArt=resources.intactBreach;
	gHighridgeOpenBreachArt=resources.highridgeOpenBreach;
	gCloudbreakRoomAssets=resources.rooms;
	gSiegeWardArt=resources.wardArt;
	resources={};
	const auto latest = gGameWorld.GetRecentGameplayEvents(1);
	travel.equipmentFeedback.Begin(travel.identity,latest.empty() ? 0 : latest.back().sequence);
	if (travel.siegeMap==IsekaiSiegeTestMaps::Map::Castle)
		travel.wardContactReport.Begin(travel.identity,latest.empty() ? 0 : latest.back().sequence);
	travel.departed = true;
	ResetCloudbreakTransientVfx(travel.identity,"entry");
	gPhysicsFixedAccumulator = 0.f;
	ResetPhysicsFixedPressedInputLatch();
	gGameUiSystem.CloseArenaPanel();
	SetIsekaiStrategicOverworldMode(false, "Cloudbreak Arena round staged");
	WarpIsekaiGameplayPlayer(travel.player, gCloudbreakCastle.PlayerArrivalFeet(), gCloudbreakCastle.PlayerArrivalYaw(), .8f, false);
	// Training vitals may refresh, but the already equipped weapon is not
	// replaced by entering the arena.
	if (auto* action = gGameWorld.GetCombatActionState(travel.player); action && travel.hadActions)
		action->equippedWeaponSlot = travel.returnActions.equippedWeaponSlot;
	AlignIsekaiEncounterCameraToYaw(travel.player, gCloudbreakCastle.PlayerArrivalYaw());
	if (auto* rig=gGameWorld.GetThirdPersonCameraRig(travel.player)) travel.wardCamera.Begin(travel.siegeMap,*rig);
	gGameWorld.UpdateWorldTransforms();
	LogCloudbreakEntryTime(travel,"staged");
	if (IsekaiSiegeTestMaps::Expanded()) {
		const auto profile=IsekaiSiegeTestMaps::ProfileFor(IsekaiSiegeTestMaps::Selected());
		std::printf("[SiegeTestMap] mounted=%s visit=%llu field=%.1fm height_reference=1.80m\n",
			profile.id,static_cast<unsigned long long>(travel.identity),IsekaiSiegeTestMaps::HalfSpan(profile.core)*2.f);
	}
	std::printf("[CloudbreakVisit] staged=%llu side=%s deployed_pending=240 movement_visit=%llu arena_node=%u projection=%u:%u source=%s\n",
		static_cast<unsigned long long>(travel.identity),
		travel.side == IsekaiCastleBattle::Side::Attackers ? "attack" : "defense",
		static_cast<unsigned long long>(entryRevision),travel.entranceNodeId,admittedProjection.id,admittedProjection.generation,
		route==EntryRoute::RecapRematch ? "recap_rematch" : "arena_menu");
	std::fflush(stdout);
}
