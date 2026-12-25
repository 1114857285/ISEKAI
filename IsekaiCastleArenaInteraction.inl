// The ordinary player's prompts and interaction consume the same live station/ladder/arrow-box query.
struct CloudbreakLocalUse {
	IsekaiCastleBattle::UseFocus focus=IsekaiCastleBattle::UseFocus::Clear;
	IsekaiCastleBattle::Frontline::PlayerClimbCue climb;
	std::optional<IsekaiCastleBattle::BattleWorks::StationView> station;
	std::optional<IsekaiCastleBattle::BattleWorks::LadderView> ladder;
	std::optional<IsekaiCastleBattle::Frontline::PlayerWallSupplyView> arrows;
};

static CloudbreakLocalUse ReadCloudbreakLocalUse(EcsEntity player,const EcsTransformComponent* pose) {
	using namespace IsekaiCastleBattle;
	CloudbreakLocalUse out{};
	if (!pose) return out;
	const auto traversal=gCloudbreakFrontline.ReadTraversalUse(gGameWorld,player);
	const bool climbing=traversal==UseFocus::Climbing, landing=traversal==UseFocus::AwaitLanding;
	if (traversal==UseFocus::Clear) out.climb=gCloudbreakFrontline.ReadPlayerClimb(gGameWorld,gPhysicsWorld,player,pose->position);
	const bool mouth=out.climb.state!=LadderMouthCue::Hidden;
	if (traversal==UseFocus::Clear && !mouth) {
		out.ladder=gCloudbreakWorks.PlayerLadder(gGameWorld,player);
		if (!out.ladder) out.station=gCloudbreakWorks.PlayerStation(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),player);
	}
	out.focus=ResolveUseFocus({climbing,mouth,out.climb.state==LadderMouthCue::Ready,
		out.ladder.has_value(),out.ladder && out.ladder->canOrder,
		out.station.has_value(),out.station && out.station->phase==BattleWorks::StationPhase::Ready,landing});
	if (out.focus==UseFocus::Clear) {
		out.arrows=gCloudbreakFrontline.ReadPlayerWallSupply(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),player,
			gCloudbreakTravel.side==Side::Defenders,gCloudbreakMasonry.RouteOpen());
		if (out.arrows) out.focus=out.arrows->cue==IsekaiCastleMap::ManualWallSupplyCue::Ready ?
			UseFocus::CollectArrows : UseFocus::WallSupplyUnavailable;
	}
	return out;
}

static IsekaiCastleMap::ManualAimCue ReadCloudbreakManualAim(EcsEntity station,EcsEntity player) {
	using namespace IsekaiCastleMap;
	DirectX::XMFLOAT3 eye{},direction{};
	DirectX::XMStoreFloat3(&eye,gMainCamera.mPosition);
	DirectX::XMStoreFloat3(&direction,gMainCamera.mViewDirection);
	const Point viewEye{eye.x,eye.y,eye.z},viewDirection{direction.x,direction.y,direction.z};
	auto& cache=gCloudbreakTravel.aimPreview;
	const auto step=gCloudbreakTravel.physicsStep;
	if (cache.station.id!=station.id || cache.station.generation!=station.generation ||
		step<cache.sampledStep || step-cache.sampledStep>=kManualAimSampleSteps) {
		cache={station,step,viewEye,viewDirection,gCloudbreakWorks.PreviewPlayerAim(gPhysicsWorld,station,player,eye,direction)};
	}
	return AimDisplayStillAligned(cache.eye,cache.direction,viewEye,viewDirection) ? cache.cue : ManualAimCue::Unavailable;
}
