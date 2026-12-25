#pragma once

#include "IsekaiCastleGateApproach.h"

namespace IsekaiMistbankRampart {
inline constexpr float kDeckHalf=1.85f,kRailThickness=.29f;
inline constexpr float kStairHalfWidth=1.54f,kStairFootZ=18.0f,kInnerEdgeZ=IsekaiCastleMap::kFrontZ+kDeckHalf;
inline constexpr float kMaxRiser=.20f,kBayHalfWidth=1.76f,kBayRearZ=3.65f;
struct Access { const char* id; const char* supplyDeck; float stairX,bayX,grade; };
inline constexpr std::array kAccess{
	Access{"Mistbank.Rampart.West","Mistbank.Rampart.West.SupplyDeck",-63.f,-70.f,2.68f},
	Access{"Mistbank.Rampart.East","Mistbank.Rampart.East.SupplyDeck",66.f,73.f,1.06f},
};
inline constexpr char kBatteryDeckName[]="Mistbank.DefenseBattery.Deck";
inline constexpr IsekaiCastleMap::Bounds kBatteryDeck{{-44.3f,IsekaiCastleMap::kWallWalkY-.18f,kInnerEdgeZ},
	{-32.8f,IsekaiCastleMap::kWallWalkY,5.96f}};
inline constexpr float kBatteryMouthX=-40.65f,kBatteryMouthHalf=1.52f;
inline constexpr IsekaiCastleMap::Point kBatteryDock{kBatteryMouthX,IsekaiCastleMap::kWallWalkY,IsekaiCastleMap::kFrontZ};
inline constexpr IsekaiCastleMap::Point kBatteryService{kBatteryMouthX,IsekaiCastleMap::kWallWalkY,4.46f};
inline constexpr IsekaiCastleMap::GateApproachWork kBatteryBody{{-36.45f,IsekaiCastleMap::kWallWalkY,2.27f},
	{0,.71f,0},{1.045f,.71f,1.315f}};
inline constexpr auto kBatteryBodyFootprint=kBatteryBody.Footprint();

inline float SeatAccess(float height,float x,float z) {
	using namespace IsekaiCastleMap;
	constexpr float core=kStairHalfWidth+kFieldSpacing; // entire flight and its support samples
	const float length=Smooth(-.65f,.35f,z)*(1.f-Smooth(kStairFootZ+2.35f,kStairFootZ+9.2f,z));
	for (const auto& site:kAccess) {
		const float weight=length*(1.f-Smooth(core,6.f,std::fabs(x-site.stairX)));
		height=Blend(height,site.grade,weight);
	}
	return height;
}
}
