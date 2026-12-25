// Static battlefield geometry and authoritative carried/taken supply visuals.
#include "IsekaiCastleGatehouseArt.h"
#include "IsekaiSiegeAdmissionAssets.h"
static void SubmitCloudbreakSupplementalVisuals(RenderScene& renderScene) {
	gCloudbreakWorks.Submit(gGameWorld,renderScene);
	gCastleRift.Submit(renderScene);
	if (!gHighridgeOpenBreachArt.IsValid() && !gCastleRift.walls.BayEdited())
		gCloudbreakMasonry.Submit(renderScene);
	if (gCloudbreakGatehouseAsset.IsValid()) {
		constexpr auto at=IsekaiCastleGatehouseArt::kAnchor;
		GltfRenderInstanceDesc gatehouse{};
		gatehouse.asset=gCloudbreakGatehouseAsset;
		gatehouse.instanceKey=0x434c4442524b6000ull;
		gatehouse.overrideAnimationTime=true;
		gatehouse.surfaceCuts=gCastleRift.walls.GatehouseCuts();
		DirectX::XMStoreFloat4x4(&gatehouse.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		renderScene.SubmitGltfPreview(gatehouse,"Cloudbreak.Gatehouse.Frontage");
	}
	if (gCloudbreakBattlementAsset.IsValid()) {
		using namespace IsekaiCastleMap;
		constexpr auto at=ToWorld({0,kWallWalkY,kFrontOuterZ});
		GltfRenderInstanceDesc battlements{};
		battlements.asset=gCloudbreakBattlementAsset;
		battlements.instanceKey=0x434c4442524b6060ull;
		battlements.overrideAnimationTime=true;
		battlements.surfaceCuts=gCastleRift.walls.BattlementCuts();
		DirectX::XMStoreFloat4x4(&battlements.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		renderScene.SubmitGltfPreview(battlements,"Cloudbreak.Battlements.Frontage");
	}
	if (gCloudbreakCurtainAsset.IsValid()) {
		constexpr auto at=IsekaiCastleMap::ToWorld(IsekaiCastleMap::kCurtainArtAnchor);
		GltfRenderInstanceDesc curtain{};
		curtain.asset=gCloudbreakCurtainAsset;
		curtain.instanceKey=0x434c4442524b6080ull;
		curtain.overrideAnimationTime=true;
		curtain.surfaceCuts=gCastleRift.walls.CurtainCuts();
		DirectX::XMStoreFloat4x4(&curtain.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		const auto map=gCloudbreakTravel.siegeMap;
		renderScene.SubmitGltfPreview(curtain,map==IsekaiSiegeTestMaps::Map::City ? "Mistbank.Curtain.SouthMasonryAndDeck" :
			map==IsekaiSiegeTestMaps::Map::Castle ? "Highridge.Curtain.SouthMasonryAndDeck" : "Cloudbreak.Curtain.MasonryAndDeck");
		if (gCloudbreakIntactBreachArt.IsValid() &&
			gCloudbreakMasonry.CurrentPhase()!=IsekaiCastleBreach::Phase::Empty && !gCloudbreakMasonry.RouteOpen()) {
			curtain.asset=gCloudbreakIntactBreachArt;
			curtain.surfaceCuts=gCastleRift.walls.BayCuts();
			curtain.instanceKey=0x434c4442524b6081ull;
			renderScene.SubmitGltfPreview(curtain,"Cloudbreak.Curtain.BreachIntact");
		}
		if (gHighridgeOpenBreachArt.IsValid() && gCloudbreakMasonry.RouteOpen()) {
			curtain.asset=gHighridgeOpenBreachArt;
			curtain.surfaceCuts.reset();
			curtain.instanceKey=0x434c4442524b6082ull;
			renderScene.SubmitGltfPreview(curtain,"Highridge.Curtain.BreachRubble");
		}
	}
	if (gCloudbreakFieldScreenAsset.IsValid()) {
		const auto map=gCloudbreakTravel.siegeMap;
		for (std::size_t i=0;i<IsekaiCastleMap::FieldScreenCount(map);++i) {
			const auto& site=IsekaiCastleMap::FieldScreenSite(i,map);
			const auto at=IsekaiCastleMap::ToWorld(IsekaiCastleMap::FieldScreenBase(site));
			GltfRenderInstanceDesc screen{};
			screen.asset=gCloudbreakFieldScreenAsset;
			screen.instanceKey=0x434c4442524b6040ull+i;
			screen.overrideAnimationTime=true;
			DirectX::XMStoreFloat4x4(&screen.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
			renderScene.SubmitGltfPreview(screen,site.id);
		}
	}
	if (gCloudbreakCampAsset.IsValid()) {
		const auto at=IsekaiCastleMap::ToWorld(IsekaiCastleMap::CampBase());
		GltfRenderInstanceDesc camp{};
		camp.asset=gCloudbreakCampAsset;
		camp.instanceKey=0x434c4442524b6090ull;
		camp.overrideAnimationTime=true;
		DirectX::XMStoreFloat4x4(&camp.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		renderScene.SubmitGltfPreview(camp,gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::Castle
			? "Highridge.Camp.SupplyGalleryAndRepairShed" : "Cloudbreak.Camp.StoresAndRepairShed");
	}
	if (gCloudbreakWoodlandAsset.IsValid() && gCloudbreakTravel.siegeMap!=IsekaiSiegeTestMaps::Map::City) {
		const auto origin=IsekaiCastleMap::ToWorld({0,0,0});
		GltfRenderInstanceDesc woods{};
		woods.asset=gCloudbreakWoodlandAsset;
		woods.instanceKey=0x434c4442524b6091ull;
		woods.overrideAnimationTime=true;
		DirectX::XMStoreFloat4x4(&woods.worldTransform,DirectX::XMMatrixTranslation(origin.x,origin.y,origin.z));
		renderScene.SubmitGltfPreview(woods,gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::Castle
			? "Highridge.Vista.Woodland" : "Cloudbreak.Vista.Woodland");
	}
	const bool highridgeRooms=gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::Castle;
	for (std::size_t i=0;i<gCloudbreakRoomAssets.size();++i) {
		const auto at=IsekaiCastleMap::ToWorld(IsekaiCastleMap::kRooms[i].inside.lower);
		GltfRenderInstanceDesc room{};
		room.asset=gCloudbreakRoomAssets[i];
		room.instanceKey=0x434c4442524b6020ull+i;
		room.overrideAnimationTime=true;
		DirectX::XMStoreFloat4x4(&room.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		renderScene.SubmitGltfPreview(room,IsekaiCastleRoomArchitecture::AssetFor(i,highridgeRooms).label);
	}
	for (std::size_t slot=0;slot<gSiegeWardArt.size();++slot) {
		const auto siegeWardLabel=IsekaiSiegeAdmissionAssets::WardLabel(gCloudbreakTravel.siegeMap,slot);
		if (!gSiegeWardArt[slot].IsValid() || !siegeWardLabel) continue;
		const auto origin=IsekaiCastleMap::ToWorld({0,0,0});
		GltfRenderInstanceDesc ward{};
		ward.asset=gSiegeWardArt[slot];
		ward.instanceKey=0x434c4442524b6092ull+slot;
		ward.overrideAnimationTime=true;
		if (gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::Castle) ward.surfaceCuts=gCastleRift.walls.WardCuts();
		DirectX::XMStoreFloat4x4(&ward.worldTransform,DirectX::XMMatrixTranslation(origin.x,origin.y,origin.z));
		renderScene.SubmitGltfPreview(ward,siegeWardLabel);
	}
	const auto& castleProps=IsekaiCastleInterior::Props(highridgeRooms);
	for (std::size_t i=0;i<castleProps.size();++i) {
		const auto& p=castleProps[i];
		const auto at=IsekaiCastleMap::ToWorld(p.base);
		GltfRenderInstanceDesc instance{};
		instance.asset=gCloudbreakInteriorAssets[static_cast<std::size_t>(p.model)];
		instance.instanceKey=0x434c4442524b6100ull+i;
		instance.overrideAnimationTime=true;
		DirectX::XMStoreFloat4x4(&instance.worldTransform,DirectX::XMMatrixRotationY(p.turn*DirectX::XM_PIDIV2)*
			DirectX::XMMatrixTranslation(at.x,at.y,at.z));
		renderScene.SubmitGltfPreview(instance,p.id);
	}
	const auto supplyCuts=gCastleRift.walls.SupplyCuts();
	for (std::size_t wing=0;wing<IsekaiCastleMap::kWallSupplySites.size();++wing) {
		const auto& prop=IsekaiCastleMap::kWallSupplySites[wing].bin;
		const auto center=IsekaiCastleMap::ToWorld(prop.base);
		GltfRenderInstanceDesc bin{};
		bin.asset=gCloudbreakWallSupplyAssets[0];
		bin.surfaceCuts=supplyCuts; // also inherited by the separate stock instances below
		bin.instanceKey=0x434c4442524b6180ull+wing;
		bin.overrideAnimationTime=true;
		DirectX::XMStoreFloat4x4(&bin.worldTransform,DirectX::XMMatrixTranslation(center.x,center.y,center.z));
		renderScene.SubmitGltfPreview(bin,prop.id);
		const auto rows=gCloudbreakFrontline.VisibleWallSupplySlots(wing);
		for (unsigned row=0;row<IsekaiCastleMap::kSupplyArtSlots;++row) {
			if (!(rows & (1u<<row))) continue;
			const auto slot=IsekaiCastleMap::kSupplyVisualSlots[row];
			auto bundle=bin;
			bundle.asset=gCloudbreakWallSupplyAssets[1];
			bundle.instanceKey=0x434c4442524b6190ull+wing*IsekaiCastleMap::kSupplyArtSlots+row;
			DirectX::XMStoreFloat4x4(&bundle.worldTransform,
				DirectX::XMMatrixTranslation(center.x+slot.x,center.y+slot.y,center.z+slot.z));
			renderScene.SubmitGltfPreview(bundle,"Cloudbreak.ArrowReserve.Bundle");
		}
	}
	if (gCloudbreakTravel.siegeMap==IsekaiSiegeTestMaps::Map::City && gCloudbreakWallSupplyAssets[1].IsValid()) {
		using namespace IsekaiCastleMap;
		using namespace IsekaiMistbankRampart;
		const auto submitBundles=[&](const SupplyLidArt& art,std::uint64_t baseKey,const char* label,
			RigidSurfaceCut::Snapshot cuts={},std::uint8_t rows=0xff) {
			for (unsigned row=0;row<art.count;++row) {
				if (!(rows & (1u<<row))) continue;
				const auto at=ToWorld(art.origins[row]);
				GltfRenderInstanceDesc bundle{};
				bundle.asset=gCloudbreakWallSupplyAssets[1];
				bundle.instanceKey=baseKey+row;
				bundle.surfaceCuts=cuts;
				bundle.overrideAnimationTime=true;
				DirectX::XMStoreFloat4x4(&bundle.worldTransform,DirectX::XMMatrixTranslation(at.x,at.y,at.z));
				renderScene.SubmitGltfPreview(bundle,label);
			}
		};
		for (std::size_t wing=0;wing<kAccess.size();++wing) {
			// Plan all four original positions: a missing low row must not
			// slide surviving stock into the hole left by another slot.
			submitBundles(PlanSupplyLidArt(CrateBounds(kAccess[wing]),kSupplyArtSlots,kSupplyArtSlots),
				0x434c4442524b61e0ull+wing*kSupplyArtSlots,"Mistbank.ArrowCrate.Bundle",supplyCuts,
				gCloudbreakFrontline.VisibleWallSupplySlots(wing,true));
		}
		submitBundles(PlanSupplyLidArt(IsekaiMistbankRearSupply::kChest,
			gCloudbreakFrontline.WallArrowStock(IsekaiHighridgeArmourySupply::kRack),
			IsekaiMistbankRearSupply::kRearShare),0x434c4442524b61f0ull,"Mistbank.NorthWatch.ArrowBundle");
	}
	if (IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::Castle) {
		using namespace IsekaiHighridgeArmourySupply;
		const auto center=IsekaiCastleMap::ToWorld({(kChest.lower.x+kChest.upper.x)*.5f,kChest.upper.y,
			(kChest.lower.z+kChest.upper.z)*.5f});
		const auto rows=Bundles(gCloudbreakFrontline.WallArrowStock(kRack));
		for (unsigned row=0;row<rows;++row) {
			GltfRenderInstanceDesc bundle{};
			bundle.asset=gCloudbreakWallSupplyAssets[1];
			bundle.instanceKey=0x434c4442524b61c0ull+row;
			bundle.overrideAnimationTime=true;
			const auto z=IsekaiCastleMap::kSupplyVisualSlots[row].z;
			DirectX::XMStoreFloat4x4(&bundle.worldTransform,DirectX::XMMatrixTranslation(center.x,center.y,center.z+z));
			renderScene.SubmitGltfPreview(bundle,"Highridge.Armoury.ArrowReserve.Bundle");
		}
	}
}
