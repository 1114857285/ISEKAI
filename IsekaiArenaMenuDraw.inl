// AI_NAV_ARENA_MENU_DRAW
// Player-facing arena panel and authored siege briefings.
// Private GameUiSystem.cpp fragment; included at the original scope.

	if (mPanel == Panel::Arena) {
		const auto arenaText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? en
				: (mLanguage == GameUiLanguage::Japanese ? ja : zh);
		};
		const ArenaMenuState menu = ReadArenaMenuState(mPanelFocus, focus);
		const bool castleSelected = mArenaModeIndex == kArenaCastleMode;
		const bool countPlayer = mArenaModeIndex == kArenaEncounterMode;
		const auto selectedSiegeMap=static_cast<IsekaiSiegeTestMaps::Map>(mArenaCastleMap);
		const auto selectedSiegeName=IsekaiSiegeTestMaps::Name(selectedSiegeMap,arenaText);
		const float panelW = (std::min)(vw * 0.88f, 1240.0f);
		const float panelH = (std::min)(vh * 0.88f, 760.0f);
		const float panelX = (vw - panelW) * 0.5f;
		const float panelY = (vh - panelH) * 0.5f;
		recordPersistentPanel(panelW, panelH);
		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.015f, 0.020f, 0.025f, 0.48f });
		PushRect(rects, panelX + 8.0f, panelY + 10.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRectOutline(rects, panelX, panelY, panelW, panelH, 3.0f, GameUiColor{ 0.96f, 0.52f, 0.22f, 1.0f });
		PushRect(rects, panelX + 3.0f, panelY + 3.0f, panelW - 6.0f, 76.0f, kHeader);
		PushRpgIcon(rects, "sword", panelX + 22.0f, panelY + 18.0f, 42.0f,
			GameUiColor{ 0.98f, 0.56f, 0.22f, 1.0f });
		PushText(rects, panelX + 78.0f, panelY + 18.0f,
			arenaText("战斗竞技场", "COMBAT ARENA", "戦闘競技場"), scale * 1.08f,
			GameUiColor{ 1.0f, 0.82f, 0.50f, 1.0f });
		const float subtitleWidth = castleSelected ? panelW - 330.f
			: ArenaPracticeCardX(panelX, panelW, kArenaPracticeRows.front()) - panelX - 94.f;
		const auto subtitle = castleSelected ? arenaText("先选地图，再选攻方或守方。",
			"Choose a map, then attack or defend.", "マップを選び、続けて攻守を選択してください。") :
			arenaText("自选编队或直接练习", "Set rosters or pick a drill", "自由編成または訓練を選択");
		if (subtitleWidth > 0.f && TextWidth(subtitle, scale * 0.60f) <= subtitleWidth)
			PushText(rects, panelX + 78.0f, panelY + 50.0f, subtitle, scale * 0.60f, kMutedText);
		const std::string activeLine = menu.busy
			? arenaText("战局暂不可操作", "BATTLE CONTROLS LOCKED", "戦闘操作不可")
			: castleSelected && !menu.castleAvailable && !menu.castleActive
			? arenaText("尚不可开战", "NOT AVAILABLE", "開始不可")
			: menu.castleActive && !combat.siegeMapName.empty()
			? arenaText("当前战场：", "Active: ", "現在の戦場：") + combat.siegeMapName
			: menu.battleActive
			? arenaText("当前战斗", "ACTIVE", "交戦中") + "  " +
				std::to_string(focus.arenaActiveAllyCount) + " vs " +
				std::to_string(focus.arenaActiveEnemyCount)
			: castleSelected ? arenaText("已选地图：", "Map: ", "選択した地図：") + selectedSiegeName
			: arenaText("尚未开始战斗", "READY TO LAUNCH", "開始待ち");
		PushTextCenteredInBox(rects, panelX + panelW - 300.0f, panelY + 18.0f, 264.0f, 38.0f,
			FitTextToWidth(activeLine, 254.0f, scale * 0.72f), scale * 0.72f,
			menu.busy || menu.battleActive || (castleSelected && !menu.castleAvailable) ? kWarnText : kRangeGood);
		if (!castleSelected) {
			for (const int row : kArenaPracticeRows) {
				const bool boss = row == kArenaAdventurerBossRow, focused = mSelectedIndex == row;
				const bool trio = row == kArenaTntPracticeRow;
				const float x = ArenaPracticeCardX(panelX, panelW, row), y = panelY + kArenaPracticeTop;
				const float width = ArenaPracticeCardWidth(row);
				const GameUiColor accent = trio ? GameUiColor{1.f, .43f, .49f, 1.f}
					: boss ? GameUiColor{0.96f, 0.56f, 0.31f, 1.f} : GameUiColor{0.98f, 0.76f, 0.40f, 1.f};
				const auto title = trio ? arenaText("Y · 妮娅+TNT娘 3v3", "Y · NIA+TNT 3v3", "Y · ニア+TNT娘 3v3")
					: boss ? arenaText("铜脊剑客", "COPPERBACK", "銅背の剣士") : arenaText("T · 妮娅练习", "T · WITH NIA", "T · ニアと訓練");
				PushRect(rects, x, y, width, kArenaPracticeHeight, menu.busy ? kDisabled : focused ? kOptionSelected : kPrompt);
				PushRectOutline(rects, x, y, width, kArenaPracticeHeight, focused ? 3.0f : 1.0f, accent);
				PushRpgIcon(rects, trio ? "spell" : boss ? "shield" : "sword", x + 6.f, y + 11.f, 20.f, accent);
				const float labelWidth = width - 33.f;
				PushTextCenteredInBox(rects, x + 28.f, y, labelWidth, kArenaPracticeHeight, title,
					ScaleTextToWidth(title, labelWidth - 4.f, scale * .62f, scale * .40f), menu.busy ? kMutedText : kText);
			}
		}

		const float modeY = panelY + 108.0f;
		const float modeW = (panelW - 90.0f) / kArenaModeCount;
		const char* modeNamesZh[] = { "遭遇战", "军团战", "攻守城战" };
		const char* modeNamesEn[] = { "ENCOUNTER", "LEGION", "SIEGE" };
		const char* modeNamesJa[] = { "遭遇戦", "軍団戦", "攻城戦" };
		const char* modeDetailsZh[] = { "可独自出战，也可带盟友", "阵线、远程与队形", "三张地图 · 选择地图与攻守" };
		const char* modeDetailsEn[] = { "Fight solo or with allies", "Lines, ranged fire, formations", "3 maps · Attack or defend" };
		const char* modeDetailsJa[] = { "一人でも、味方とでも出戦", "戦列・遠隔・陣形", "3 マップ・戦場と攻守を選択" };
		for (int mode = 0; mode < kArenaModeCount; ++mode) {
			const bool selected = mode == mArenaModeIndex;
			const bool enabled = selected || (!menu.busy && !menu.castleActive);
			const GameUiColor accent = mode == 0
				? GameUiColor{ 0.30f, 0.78f, 0.96f, 1.0f }
				: GameUiColor{ 0.98f, 0.52f, 0.24f, 1.0f };
			const float x = panelX + 30.0f + static_cast<float>(mode) * (modeW + 15.0f);
			PushRect(rects, x, modeY, modeW, 58.0f, selected ? GameUiColor{ accent.r, accent.g, accent.b, 0.28f } : kOption);
			PushRectOutline(rects, x, modeY, modeW, 58.0f, selected ? (mSelectedIndex == 0 ? 4.0f : 2.0f) : 1.0f,
				selected ? accent : GameUiColor{ 0.30f, 0.34f, 0.38f, 1.0f });
			PushText(rects, x + 16.0f, modeY + 10.0f,
				mLanguage == GameUiLanguage::English ? modeNamesEn[mode] :
				(mLanguage == GameUiLanguage::Japanese ? modeNamesJa[mode] : modeNamesZh[mode]),
				scale * 0.78f, enabled ? (selected ? accent : kText) : kMutedText);
			const auto modeDetail=arenaText(modeDetailsZh[mode],modeDetailsEn[mode],modeDetailsJa[mode]);
			PushText(rects, x + 16.0f, modeY + 34.0f,
				FitTextToWidth(modeDetail,modeW - 28.0f, scale * 0.52f), scale * 0.52f, kMutedText);
		}

		if (castleSelected) {
			const bool mapEnabled=!menu.busy && !menu.battleActive;
			const float mapW=ArenaCastleMapWidth(panelW),mapY=panelY+kArenaCastleMapTop;
			for (std::size_t i=0;i<kArenaSiegeMaps.size();++i) {
				const auto map=kArenaSiegeMaps[i];
				const bool chosen=map==selectedSiegeMap;
				const GameUiColor accent{.94f,.75f,.41f,1.f};
				const float x=panelX+30.f+i*(mapW+15.f);
				PushRect(rects,x,mapY,mapW,kArenaCastleMapHeight,chosen ? kOptionSelected : kOption);
				PushRectOutline(rects,x,mapY,mapW,kArenaCastleMapHeight,
					chosen && mSelectedIndex==kArenaCastleMapRow ? 3.f : 1.5f,chosen ? accent : kMutedText);
				const auto name=IsekaiSiegeTestMaps::Name(map,arenaText);
				PushTextCenteredInBox(rects,x+8.f,mapY+2.f,mapW-16.f,24.f,name,
					ScaleTextToWidth(name,mapW-18.f,scale*.66f,scale*.42f),mapEnabled ? (chosen ? accent : kText) : kMutedText);
				using IsekaiSiegeTestMaps::Map;
				const auto description=map==Map::Castle ? arenaText("实尺城堡 · 内院与大厅", "Castle · Courts and halls", "実寸の砦・中庭と広間")
					: map==Map::City ? arenaText("实尺城镇 · 街区与市集", "City · Streets and market", "実寸の街・街区と市場")
					: arenaText("经典战场 · 原版", "Classic battlefield", "従来の戦場");
				PushTextCenteredInBox(rects,x+8.f,mapY+26.f,mapW-16.f,19.f,description,
					ScaleTextToWidth(description,mapW-18.f,scale*.51f,scale*.38f),kMutedText);
			}
			const float sideW = (panelW - 78.0f) * 0.5f;
			const float sideY = panelY + kArenaCastleSideTop;
			const float sideH = ArenaCastleSideHeight(panelH);
			for (int side = 0; side < 2; ++side) {
				const bool defending = side == 1;
				const bool selected = mArenaCastleDefending == defending;
				const float x = panelX + 30.0f + side * (sideW + 18.0f);
				const GameUiColor accent = defending ? GameUiColor{ 0.38f, 0.88f, 0.72f, 1.0f }
					: GameUiColor{ 1.0f, 0.60f, 0.38f, 1.0f };
				const auto sideName = defending ? arenaText("加入守方", "JOIN DEFENDERS", "守備側に参加")
					: arenaText("加入攻方", "JOIN ATTACKERS", "攻撃側に参加");
				const auto sideCount = std::to_string(defending ? IsekaiCastleBattle::kDefenderCount : IsekaiCastleBattle::kAttackerCount)
				+ (selected ? arenaText(" 人 · 含你的席位", " fighters · including you", "人・あなたを含む")
					: arenaText(" 人", " fighters", "人"));
				const auto sideTask = defending ? arenaText("内院出发 · 城墙有箭箱", "Start in the court · wall arrow stores", "中庭から出発・城壁に矢箱")
					: arenaText("南坡出发 · 城门、破墙或云梯", "South approach · gate, breach, or ladders", "南の坂から出発・城門、突破口、攻城梯子");
				PushRect(rects, x, sideY, sideW, sideH, selected ? kOptionSelected : kOption);
				PushRectOutline(rects, x, sideY, sideW, sideH, selected ? (mSelectedIndex == 1 ? 3.0f : 2.0f) : 1.0f,
					selected ? accent : kMutedText);
				PushRpgIcon(rects, defending ? "shield" : "sword", x + 12.0f, sideY + 12.0f, 32.0f, accent);
				PushTextCenteredInBox(rects, x + 47.0f, sideY + 8.0f, sideW - 59.0f, 30.0f, sideName,
					scale * 0.76f, accent);
				PushTextCenteredInBox(rects, x + 47.0f, sideY + 35.0f, sideW - 59.0f, 24.0f, sideCount,
					scale * 0.59f, kText);
				if (sideH >= 92.0f) {
					PushTextCenteredInBox(rects, x + 12.0f, sideY + sideH - 34.0f, sideW - 24.0f, 26.0f,
						sideTask, scale * 0.58f, kMutedText);
				}
			}
			const float statusY = panelY + panelH - 108.0f;
			const bool highridgePlan=selectedSiegeMap==IsekaiSiegeTestMaps::Map::Castle;
			const auto extent=highridgePlan ? IsekaiHighridgeBriefing::kExtent : IsekaiCastleBattle::kOpeningExtent;
			const auto briefing=IsekaiCastleBattle::LayoutBriefing(panelW,kArenaCastleSideTop+sideH+8.f,panelH-116.f,
				extent,highridgePlan ? IsekaiHighridgeBriefing::kMinimumHeight : 112.f);
			if (selectedSiegeMap==IsekaiSiegeTestMaps::Map::City && menu.castleAvailable) {
				const auto color=[](IsekaiMistbankBriefing::Ink ink) { return GameUiColor{ink.r,ink.g,ink.b,ink.a}; };
				IsekaiMistbankBriefing::Draw(panelW,kArenaCastleSideTop+sideH+8.f,panelH-116.f,
					mArenaCastleDefending,arenaText,
					[&](const auto& box,auto ink) {
						PushRect(rects,panelX+box.x,panelY+box.y,box.w,box.h,color(ink));
					},
					[&](const auto& box,const std::string& label,auto ink,float weight,bool mapSymbol) {
						const auto fit=mapSymbol ? weight :
							ScaleTextToWidth(label,box.w-8.f,scale*weight,scale*.38f);
						PushTextCenteredInBox(rects,panelX+box.x,panelY+box.y,box.w,box.h,label,fit,color(ink));
					});
			} else if (briefing.Ready() && menu.castleAvailable) {
				using namespace IsekaiCastleMap;
				const bool defending=mArenaCastleDefending;
				const auto& frame=briefing.frame;
				const auto& map=briefing.map;
				const auto& notes=briefing.notes;
				const GameUiColor stone{.49f,.45f,.37f,1}, earth{.24f,.29f,.20f,1}, paper{.14f,.18f,.15f,1};
				const GameUiColor marker{.98f,.79f,.40f,1};
				const GameUiColor side=defending ? GameUiColor{.38f,.88f,.72f,1} : GameUiColor{1,.60f,.38f,1};
				PushRect(rects,panelX+frame.x,panelY+frame.y,frame.w,frame.h,kOption);
				PushRectOutline(rects,panelX+frame.x,panelY+frame.y,frame.w,frame.h,1.f,kMutedText);
				PushRect(rects,panelX+map.x,panelY+map.y,map.w,map.h,paper);
				const auto project=[&](Point p){ return IsekaiCastleBattle::ProjectBriefing(map,p,extent); };
				const auto region=[&](IsekaiCastleMap::Bounds b,GameUiColor shade) {
					const auto a=project({b.lower.x,0,b.upper.z}),z=project({b.upper.x,0,b.lower.z});
					PushRect(rects,panelX+a.x,panelY+a.y,z.x-a.x,z.y-a.y,shade);
				};
				if (highridgePlan) {
					using IsekaiHighridgeBriefing::Region;
					IsekaiHighridgeBriefing::ForEachShape([&](const auto& shape) {
						GameUiColor ink=stone;
						switch (shape.kind) {
						case Region::Curtain: break;
						case Region::MasonryTarget: ink={.63f,.39f,.25f,1}; break;
						case Region::RoomFloor: ink={.40f,.36f,.27f,1}; break;
						case Region::RoomWall: ink={.77f,.72f,.60f,1}; break;
						case Region::CourtStair:
						case Region::SideStair: ink={.59f,.84f,.76f,1}; break;
						case Region::AssaultLadder: ink=marker; break;
						case Region::CampWalk: ink={.52f,.39f,.25f,1}; break;
						case Region::ServiceWalk: ink={.60f,.53f,.39f,1}; break;
						case Region::CampSolid: ink={.72f,.55f,.37f,1}; break;
						}
						region(shape.bounds,ink);
					});
					const auto north=project(IsekaiHighridgeBriefing::kNorthLabel);
					PushTextCenteredInBox(rects,panelX+north.x-6.f,panelY+north.y-6.f,12.f,12.f,"N",.92f,kText);
					const auto a=project(IsekaiHighridgeBriefing::kRulerStart),b=project(IsekaiHighridgeBriefing::kRulerEnd);
					PushRect(rects,panelX+a.x,panelY+a.y,b.x-a.x,1.5f,kText);
					PushRect(rects,panelX+a.x,panelY+a.y-2.f,1.5f,5.5f,kText);
					PushRect(rects,panelX+b.x,panelY+a.y-2.f,1.5f,5.5f,kText);
					PushTextCenteredInBox(rects,panelX+(a.x+b.x)*.5f-14.f,panelY+a.y-14.f,28.f,11.f,"20 m",.81f,kText);
				} else {
					region({{-30.4f,0,kFrontInnerZ},{30.4f,0,kNorthZ}},earth);
					for (std::size_t i=0;i<kCurtainSolids.size();++i)
						if (i!=2) region(kCurtainSolids[i],stone);
					region(kBreachBay,{.53f,.40f,.30f,1});
					for (const auto& room:kRooms) region(room.inside,{.72f,.64f,.49f,1});
					for (const auto& climb:kClimbingRoutes)
						region({{climb.foot.x-.65f,0,climb.foot.z},{climb.crest.x+.65f,0,climb.crest.z}},marker);
				}
				const auto badge=[&](IsekaiCastleBattle::BriefingPoint p,IsekaiCastleBattle::BriefingPoint offset,unsigned id) {
					if (highridgePlan) {
						const float joint=p.x+offset.x;
						PushRect(rects,panelX+(std::min)(p.x,joint),panelY+p.y-.5f,std::fabs(offset.x),1.f,marker);
						PushRect(rects,panelX+joint-.5f,panelY+(std::min)(p.y,p.y+offset.y),1.f,std::fabs(offset.y),marker);
					}
					PushRect(rects,panelX+p.x-1.6f,panelY+p.y-1.6f,3.2f,3.2f,marker);
					const float x=panelX+p.x+offset.x-6.f,y=panelY+p.y+offset.y-6.f;
					PushRect(rects,x,y,12,12,paper);
					PushTextCenteredInBox(rects,x,y,12,12,std::to_string(id),.98f,marker);
				};
				if (highridgePlan) for (const auto& mark:IsekaiHighridgeBriefing::Markers())
					badge(project(mark.world),mark.offset,mark.index);
				else for (std::size_t i=0;i<IsekaiCastleBattle::kBriefingRoutes.size();++i)
					badge(project(IsekaiCastleBattle::kBriefingRoutes[i]),{0.f,i==0 ? 8.f : i==1 ? -8.f : 9.f},
						static_cast<unsigned>(i)+1u);
				if (defending) for (const auto& supply:kWallSupplySites) {
					const auto at=project(supply.bin.base);
					PushRpgIcon(rects,"bow",panelX+at.x-5.f,panelY+at.y-5.f,10.f,side);
				}
				const auto spawn=project(IsekaiCastleBattle::BriefingSideEntry(defending
					? IsekaiCastleBattle::Side::Defenders : IsekaiCastleBattle::Side::Attackers,highridgePlan));
				PushRpgIcon(rects,defending ? "shield" : "sword",panelX+spawn.x-7.f,panelY+spawn.y-7.f,14.f,side);
				PushRpgIcon(rects,defending ? "shield" : "sword",panelX+notes.x,panelY+notes.y+2.f,16.f,side);
				const auto planTitle=highridgePlan
					? arenaText("高岭堡 · 城堡与南坡营地", "HIGHRIDGE · FORTRESS AND SOUTH CAMP", "高嶺砦・城内と南の野営地") : defending
					? arenaText("南段战线 · 守方从内院出发", "SOUTH FRONT · DEFENDERS START IN THE COURT", "南側の戦線・守備側は中庭から")
					: arenaText("南段战线 · 攻方从南坡出发", "SOUTH FRONT · ATTACKERS START ON THE SLOPE", "南側の戦線・攻撃側は南の坂から");
				PushTextCenteredInBox(rects,panelX+notes.x+22.f,panelY+notes.y,notes.w-22.f,22.f,planTitle,
					ScaleTextToWidth(planTitle,notes.w-24.f,scale*.65f,scale*.44f),side);
				const std::array<std::string,4> details=defending ? std::array<std::string,4>{{
					arenaText("1 正门 · 门卫", "1 MAIN GATE · GUARD POST", "1 正門・衛兵の持ち場"),
					arenaText("2 西墙 · 留意破口", "2 WEST WALL · WATCH FOR A BREACH", "2 西壁・突破口に注意"),
					arenaText("3 西翼 · 梯口与箭箱", "3 WEST FLANK · LADDER AND ARROWS", "3 西翼・梯子口と矢箱"),
					arenaText("4 东翼 · 梯口与箭箱", "4 EAST FLANK · LADDER AND ARROWS", "4 東翼・梯子口と矢箱")}} : std::array<std::string,4>{{
					arenaText("1 正门 · 冲车", "1 MAIN GATE · BATTERING RAM", "1 正門・破城槌"),
					arenaText("2 西墙 · 魔法投石机", "2 WEST WALL · ARC CATAPULT", "2 西壁・魔導投石機"),
					arenaText("3 西翼 · 搭梯登城", "3 WEST FLANK · LADDER", "3 西翼・攻城梯子"),
					arenaText("4 东翼 · 搭梯登城", "4 EAST FLANK · LADDER", "4 東翼・攻城梯子")}};
				const auto drawLegend=[&](const auto& labels,bool columns) {
					const float rowH=highridgePlan ? IsekaiHighridgeBriefing::kLegendRowHeight : 17.f;
					for (std::size_t i=0;i<labels.size();++i) {
						const float cellW=notes.w/(columns ? 2.f : 1.f);
						const float rowY=panelY+notes.y+IsekaiHighridgeBriefing::kLegendTitleHeight+
							static_cast<float>(columns ? i/2 : i)*rowH;
						const auto fit=ScaleTextToWidth(labels[i],cellW-8.f,scale*.56f,scale*.40f);
						PushTextCenteredInBox(rects,panelX+notes.x+(columns && i%2 ? cellW : 0.f),rowY,
							cellW,rowH,labels[i],fit,kText);
					}
				};
				if (highridgePlan) {
					const std::array<std::string,6> legend{{
						details[0],details[1],
						arenaText("3 西云梯 · 4 东云梯","3 WEST LADDER · 4 EAST LADDER","3 西の梯子・4 東の梯子"),
						arenaText("5 内院侧阶 · 双向通城墙","5 INNER STAIRS · BOTH WAYS TO THE WALL","5 中庭の側階段・城壁と往来"),
						arenaText("6 军械库 · 守方后院补箭","6 ARMOURY · DEFENDER ARROW RESUPPLY","6 武器庫・守備側の矢の補給"),
						arenaText("7 西墙 · 守城投石机","7 WEST WALL · DEFENDER CATAPULT","7 西壁・守備側の投石機")}};
					drawLegend(legend,false);
				} else drawLegend(details,notes.w>=580.f);
			}
			const bool showEntryNotice=menu.current && !menu.battleActive && !menu.castleActive &&
				!focus.arenaCastleEntryNotice.empty();
			const auto status = !menu.current
				? arenaText("竞技场入口已离开，返回入口再试。", "Arena control is no longer in reach. Return to the entrance.", "闘技場の操作地点に戻ってください。")
				: showEntryNotice ? focus.arenaCastleEntryNotice
				: !menu.castleAvailable ? arenaText("当前不能开始攻守城战。", "Siege is not available from here.", "ここでは攻城戦を開始できません。")
				: menu.castleActive ? arenaText("可换边重开，或撤回竞技场入口。", "Restart on either side, or return to the arena entrance.", "勢力を変えての再戦、または闘技場入口への帰還が可能です。")
				: menu.battleActive ? arenaText("先结束另一场战斗，再开始攻守城战。", "End the other battle before starting a siege.", "他の戦闘を終えてから攻城戦を開始してください。")
				: arenaText("点击地图与阵营，或在对应栏用左右切换。", "Click a map and side, or use left/right on their rows.", "地図と攻守をクリック、または各欄で左右キーを使って選択。");
			PushTextCenteredInBox(rects, panelX + 30.0f, statusY, panelW - 60.0f, 28.0f, status,
				scale * 0.60f, !showEntryNotice && menu.CanStartCastle(menu.castleActive) ? kMutedText : kWarnText);
			const std::string actionLabels[] = {
				arenaText("进入 ", "Enter ", "出撃：") + selectedSiegeName, arenaText("重开战斗", "RESTART", "再戦"),
				arenaText("撤回入口", "RETURN TO ENTRANCE", "入口に帰還"), arenaText("关闭面板", "CLOSE", "閉じる")
			};
			const bool enabled[] = { menu.CanStartCastle(false), menu.CanStartCastle(true), menu.castleActive && !menu.busy, true };
			const float actionsY = panelY + panelH - 68.0f;
			const float actionW = (panelW - 90.0f) / 4.0f;
			for (int action = 0; action < 4; ++action) {
				const bool selected = mSelectedIndex == 7 + action;
				const float x = panelX + 30.0f + static_cast<float>(action) * (actionW + 15.0f);
				PushRect(rects, x, actionsY, actionW, 44.0f, !enabled[action] ? kDisabled : selected ? kOptionSelected : kPrompt);
				PushRectOutline(rects, x, actionsY, actionW, 44.0f, selected ? 2.0f : 1.0f,
					selected ? kWarnText : kMutedText);
				PushTextCenteredInBox(rects, x + 6.0f, actionsY, actionW - 12.0f, 44.0f, actionLabels[action],
					ScaleTextToWidth(actionLabels[action],actionW-14.f,scale*.66f,scale*.40f), enabled[action] ? kText : kMutedText);
			}
			return data;
		}

		const int tabs = static_cast<int>(isekai::arena::Page::Count);
		const float tabW = (panelW * 0.50f - 36.0f) / tabs;
		for (int tab = 0; tab < tabs; ++tab) {
			const float x = panelX + 30.0f + tab * tabW;
			const bool active = static_cast<isekai::arena::Page>(tab) == mArenaPage;
			const auto label = tab == 0 ? arenaText("兵种编队", "TROOPS", "兵種編成") :
				tab == 1 ? arenaText("职业对练", "ADVENTURERS", "冒険者稽古") :
				arenaText("边境交锋", "FRONTIER", "辺境の交戦");
			PushRect(rects, x, panelY + 174.0f, tabW - 3.0f, 32.0f, active ? kOptionSelected : kOption);
			PushTextCenteredInBox(rects, x, panelY + 174.0f, tabW - 3.0f, 32.0f, label, scale * 0.62f, active ? kText : kMutedText);
		}
		const auto alliesLabel = countPlayer ? arenaText("盟友（不含你）", "ALLIES (EXCL. YOU)", "味方（自分を除く）") :
			arenaText("我方", "ALLIES", "味方");
		const float sideLabelW = panelW * 0.19f;
		PushTextCenteredInBox(rects, panelX + panelW * 0.52f, panelY + 176.0f,
			sideLabelW, 26.0f, alliesLabel, ScaleTextToWidth(alliesLabel, sideLabelW - 8.0f, scale * 0.64f, scale * 0.42f),
			GameUiColor{ 0.38f, 0.88f, 0.72f, 1.0f });
		PushTextCenteredInBox(rects, panelX + panelW * 0.74f, panelY + 176.0f,
			panelW * 0.19f, 26.0f, arenaText("敌方", "ENEMIES", "敵軍"), scale * 0.64f,
			GameUiColor{ 1.0f, 0.46f, 0.34f, 1.0f });
		struct RosterCard { const char *zh, *en, *ja, *roleZh, *roleEn, *roleJa, *icon; };
		static constexpr RosterCard cards[] = {
			{"哥布林","GOBLIN","ゴブリン","近战骚扰","Skirmisher","軽戦","axe"},
			{"劫匪","BANDIT","盗賊","近战突击","Sword rush","突撃","sword"},
			{"史莱姆","SLIME","スライム","跳跃骚扰","Leaping disruptor","跳躍攪乱","gel"},
			{"卫兵","GUARD","衛兵","盾线","Shield line","盾列","shield"},
			{"游侠","RANGER","レンジャー","远程压制","Ranged pressure","遠隔制圧","bow"},
			{"奥术师","ARCANIST","秘術師","法术压制","Spell pressure","術式制圧","staff"},
			{"兽人大剑士","Orc greatswordsman","オークの大剣士","双手大剑","Two-handed sword","両手大剣","sword"},
			{"半身人盾卫","Halfling vanguard","小人族の盾衛士","单手剑 · 盾","Sword and shield","片手剣・盾","shield"},
			{"狐族游侠","Foxfolk ranger","狐人の射手","长弓","Longbow","長弓","bow"},
			{"兽民战斧师","Axe warden","獣人の戦斧士","冒险者 · 贴身连斩","Adventurer · axe combo","冒険者・連斬","axe"},
			{"霜灵咒术师","Frost invoker","霜霊の呪術師","冒险者 · 远程咒弹","Adventurer · ranged spell","冒険者・遠隔術","staff"},
			{"蜥人祈祷师","Reed priest","蜥人の祈祷師","冒险者 · 医疗支援","Adventurer · field healer","冒険者・回復支援","heart"},
			{"行尸","Risen husk","さまよう屍","杂兵 · 徒手逼近","Troop · grasping melee","兵・素手で迫る","skull"},
			{"伐木斧兵","Woodcutter","木こりの斧兵","杂兵 · 单斧劈砍","Troop · single chop","兵・一撃の斧","axe"},
			{"山道弓兵","Levy bow","峠の弓兵","杂兵 · 后排弓射","Troop · backline bow","兵・後列射撃","bow"}
		};
		static_assert(std::size(cards) == kGameUiArenaRosterArchetypeCount);
		const float rowsTop = panelY + 216.0f;
		const float rowH = 52.0f;
		const int visibleRows = static_cast<int>(isekai::arena::Rows(mArenaPage));
		for (int row = 0; row < visibleRows; ++row) {
			const size_t slot = isekai::arena::Offset(mArenaPage) + row;
			const float y = rowsTop + static_cast<float>(row) * rowH;
			const bool selected = mSelectedIndex == row + 1;
			PushRect(rects, panelX + 30.0f, y, panelW - 60.0f, rowH - 5.0f,
				selected ? GameUiColor{ 0.24f, 0.30f, 0.34f, 1.0f } : kOption);
			PushRectOutline(rects, panelX + 30.0f, y, panelW - 60.0f, rowH - 5.0f,
				selected ? 2.0f : 1.0f, selected ? GameUiColor{ 0.98f, 0.70f, 0.30f, 1.0f } : GameUiColor{ 0.22f, 0.26f, 0.30f, 1.0f });
			const auto& card = cards[slot];
			PushRpgIcon(rects, card.icon, panelX + 42.0f, y + 7.0f, 36.0f,
				slot < 3 ? GameUiColor{ 0.62f, 0.80f, 0.46f, 1.0f } : GameUiColor{ 0.74f, 0.78f, 0.92f, 1.0f });
			const char* name = mLanguage == GameUiLanguage::English ? card.en : (mLanguage == GameUiLanguage::Japanese ? card.ja : card.zh);
			const char* role = mLanguage == GameUiLanguage::English ? card.roleEn : (mLanguage == GameUiLanguage::Japanese ? card.roleJa : card.roleZh);
			PushText(rects, panelX + 92.0f, y + 8.0f, name, ScaleTextToWidth(name, panelW*0.50f-94.0f, scale * 0.70f, scale * 0.50f), selected ? kText : kMutedText);
			PushText(rects, panelX + 92.0f, y + 30.0f, FitTextToWidth(role, panelW * 0.30f, scale * 0.48f), scale * 0.48f, kMutedText);
			const float cellW = panelW * 0.19f;
			const float cellXs[] = { panelX + panelW * 0.52f, panelX + panelW * 0.74f };
			const int counts[] = { mArenaAllyCounts[slot], mArenaEnemyCounts[slot] };
			for (int side = 0; side < 2; ++side) {
				const bool activeSide = (side == 1) == mArenaEditingEnemy && selected;
				const GameUiColor sideColor = side == 0
					? GameUiColor{ 0.38f, 0.88f, 0.72f, 1.0f }
					: GameUiColor{ 1.0f, 0.46f, 0.34f, 1.0f };
				const float x = cellXs[side];
				PushRect(rects, x, y + 7.0f, cellW, 36.0f, activeSide ? GameUiColor{ sideColor.r, sideColor.g, sideColor.b, 0.18f } : kPanel);
				PushRectOutline(rects, x, y + 7.0f, cellW, 36.0f, activeSide ? 2.0f : 1.0f, activeSide ? sideColor : GameUiColor{ 0.22f, 0.26f, 0.30f, 1.0f });
				PushTextCenteredInBox(rects, x + 4.0f, y + 7.0f, 28.0f, 36.0f, "-", scale * 0.82f, kMutedText);
				PushTextCenteredInBox(rects, x + 30.0f, y + 7.0f, cellW - 60.0f, 36.0f, std::to_string(counts[side]), scale * 0.78f, sideColor);
				PushTextCenteredInBox(rects, x + cellW - 32.0f, y + 7.0f, 28.0f, 36.0f, "+", scale * 0.82f, sideColor);
			}
		}
		const uint32_t allyTotal = isekai::arena::RosterTotal(ArenaAllyCounts());
		const uint32_t enemyTotal = isekai::arena::RosterTotal(ArenaEnemyCounts());
		const bool rosterReady = isekai::arena::SupportsRoster(allyTotal, enemyTotal, countPlayer);
		// Preview the focused drill, but never replace the editable formation.
		const bool drill = !castleSelected && ArenaPracticeCardIndex(mSelectedIndex) >= 0;
		const bool three = drill && mSelectedIndex == kArenaTntPracticeRow;
		const auto counts = drill ? (three ? "3  vs  3" : "2  vs  1") :
			std::to_string(isekai::arena::SideHeadcount(allyTotal, countPlayer)) + "  vs  " + std::to_string(enemyTotal);
		PushText(rects, panelX + 38.0f, panelY + panelH - 106.0f,
			drill ? arenaText("预设", "DRILL", "訓練") : arenaText("总人数", "TOTAL", "合計"), scale * 0.60f, kMutedText);
		PushText(rects, panelX + 112.0f, panelY + panelH - 106.0f,
			counts, scale * 0.70f,
			GameUiColor{ 0.98f, 0.78f, 0.34f, 1.0f });
		if (menu.busy && !focus.arenaCastleEntryNotice.empty()) {
			PushText(rects, panelX + 300.0f, panelY + panelH - 106.0f,
				FitTextToWidth(focus.arenaCastleEntryNotice, panelW - 330.0f, scale * 0.52f),
				scale * 0.52f, kWarnText);
		} else if (three) {
			const auto rule = arenaText("妮娅命中增幅  ·  你命中可抢爆  ·  只影响印内敌人",
				"Nia boosts. You ignite. Only foes inside the seal are hit.",
				"ニアの命中で強化  ·  自分の命中で早期起爆  ·  印の中の敵だけに有効");
			const float width = panelW - 330.f;
			PushText(rects, panelX + 300.f, panelY + panelH - 106.f, rule,
				ScaleTextToWidth(rule, width, scale * .53f, scale * .37f), kText);
		} else if (!rosterReady && (mSelectedIndex == 7 || mSelectedIndex == 8)) {
			const auto reason = countPlayer ? arenaText("至少配置一名敌人。", "Add at least one enemy.", "敵を1体以上配置してください。") :
				arenaText("双方至少各配置一名单位。", "Add at least one unit to each side.", "双方に最低1体ずつ配置してください。");
			PushText(rects, panelX + 300.0f, panelY + panelH - 106.0f,
				FitTextToWidth(reason, panelW - 330.0f, scale * 0.52f), scale * 0.52f, kWarnText);
		} else if (mSelectedIndex >= 1 && mSelectedIndex <= visibleRows) {
			PushText(rects, panelX + 300.0f, panelY + panelH - 106.0f,
				arenaText("确认 换组 · Q 换边 · 左右 人数", "Confirm: group  Q: side  Left/right: count", "決定: 編成切替　Q: 陣営　左右: 人数"), scale * 0.52f, kMutedText);
		}
		const char* actionZh[] = { "开始战斗", "重开战斗", "清除编队", "离开" };
		const char* actionEn[] = { "LAUNCH", "RESTART", "CLEAR", "LEAVE" };
		const char* actionJa[] = { "開始", "再戦", "編成解除", "退出" };
		const float actionsY = panelY + panelH - 68.0f;
		const float actionW = (panelW - 90.0f) / 4.0f;
		for (int action = 0; action < 4; ++action) {
			const bool selected = mSelectedIndex == 7 + action;
			const bool enabled = action == 3 || (!menu.busy && (action == 2 || rosterReady));
			const float x = panelX + 30.0f + static_cast<float>(action) * (actionW + 15.0f);
			PushRect(rects, x, actionsY, actionW, 44.0f, !enabled ? kDisabled : selected ? kOptionSelected : kPrompt);
			PushRectOutline(rects, x, actionsY, actionW, 44.0f, selected ? 2.0f : 1.0f,
				selected ? GameUiColor{ 0.98f, 0.70f, 0.30f, 1.0f } : GameUiColor{ 0.34f, 0.42f, 0.46f, 1.0f });
			PushTextCenteredInBox(rects, x + 6.0f, actionsY, actionW - 12.0f, 44.0f,
				mLanguage == GameUiLanguage::English ? actionEn[action] : (mLanguage == GameUiLanguage::Japanese ? actionJa[action] : actionZh[action]),
				scale * 0.68f, enabled && selected ? kText : kMutedText);
		}
		return data;
	}
