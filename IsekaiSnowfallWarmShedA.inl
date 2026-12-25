// Included only inside GameplaySceneProfileConfig.cpp's local helper scope.
void AddSnowfallWarmShedA(GameplayTestLevelDesc& desc) {
	namespace layout = SnowfallSnow::WarmShedA;
	using IsekaiSandboxScale::SnowfallMeters;
	using IsekaiSandboxScale::SnowfallSafetyBedTopY;
	const DirectX::XMFLOAT4 stone{.27f,.32f,.36f,1}, boards{.44f,.28f,.17f,1};
	const DirectX::XMFLOAT4 wood{.55f,.37f,.23f,1}, beam{.26f,.16f,.105f,1};
	const DirectX::XMFLOAT4 roof{.76f,.85f,.92f,1}, slate{.29f,.42f,.51f,1};
	const DirectX::XMFLOAT4 brass{.76f,.42f,.16f,1}, amber{.99f,.68f,.26f,1};
	const DirectX::XMFLOAT4 iron{.29f,.28f,.26f,1};
	constexpr float floorY = layout::FloorY;
	constexpr float wallTop = 3.48f, doorTop = floorY+layout::ClearDoorHeight;
	constexpr float doorHalf = layout::DoorWidth*0.5f, wall = .24f;
	constexpr float west = layout::WarmingRoom.x0, mid = layout::InternalDoorX, east = layout::SupplyRoom.x1;
	constexpr float warmNorth = layout::WarmingRoom.z0, warmSouth = layout::WarmingRoom.z1;
	constexpr float supplyNorth = layout::SupplyRoom.z0, supplySouth = layout::SupplyRoom.z1;
	constexpr float joinZ = layout::InternalDoorZ;
	const auto name = [](const char* part) { return std::string("Isekai.Snowfall.WarmShedA.")+part; };
	const auto box = [&](const char* part, float x, float y, float z, float sx, float sy, float sz,
		const DirectX::XMFLOAT4& color, PhysicsColliderRole role = PhysicsColliderRole::Wall) {
		AddIsekaiBox(desc, name(part).c_str(), SnowfallMeters(x,y,z), {sx,sy,sz}, color, role);
	};
	const auto detail = [&](const char* part, float x, float y, float z, float sx, float sy, float sz,
		const DirectX::XMFLOAT4& color) {
		AddIsekaiStaticVisual(desc, name(part).c_str(), PrimitiveMeshKind::Cube,
			SnowfallMeters(x,y,z), {sx,sy,sz}, color);
	};
	const auto wallX = [&](const char* part, float x0, float x1, float z, float y0, float y1,
		const DirectX::XMFLOAT4& color) {
		box(part, (x0+x1)*.5f, (y0+y1)*.5f, z, x1-x0, y1-y0, wall, color);
	};
	const auto wallZ = [&](const char* part, float x, float z0, float z1, float y0, float y1,
		const DirectX::XMFLOAT4& color) {
		box(part, x, (y0+y1)*.5f, (z0+z1)*.5f, wall, y1-y0, z1-z0, color);
	};
	const auto foundation = [&](const char* id, const layout::RoomXZ& room) {
		const float x = (room.x0+room.x1)*.5f, z = (room.z0+room.z1)*.5f;
		// Exactly one rendered top per room. The named static mesh and Ground
		// proxy share the same footprint and top; no coplanar trim on the floor.
		const auto position = SnowfallMeters(x,(floorY+SnowfallSafetyBedTopY)*.5f,z);
		const DirectX::XMFLOAT3 size{room.x1-room.x0, floorY-SnowfallSafetyBedTopY, room.z1-room.z0};
		const auto slabName = name(id);
		AddIsekaiGroundCollision(desc, slabName.c_str(), position, size);
		detail(id, x, floorY-.07f, z, size.x, .14f, size.z, boards);
		const auto plinthName = std::string(id)+".StonePlinth";
		detail(plinthName.c_str(), x, (floorY-.14f+SnowfallSafetyBedTopY)*.5f, z,
			size.x, floorY-.14f-SnowfallSafetyBedTopY, size.z, stone);
	};
	foundation("Floor.Main", layout::WarmingRoom);
	foundation("Floor.Supply", layout::SupplyRoom);

	// Outer walls and the partition are true pieces; there is no spanning front
	// or divider collision over either authored 2.40 m opening.
	wallZ("Warming.WestWall", west, warmNorth-wall*.5f, warmSouth+wall*.5f, floorY, wallTop, wood);
	wallX("Warming.BackWall", west, mid+wall*.5f, warmNorth, floorY, wallTop, wood);
	wallX("Warming.FrontWest", west, layout::DoorX-doorHalf, warmSouth, floorY, wallTop, wood);
	wallX("Warming.FrontEast", layout::DoorX+doorHalf, mid+wall*.5f, warmSouth, floorY, wallTop, wood);
	wallX("Warming.FrontLintel", layout::DoorX-doorHalf, layout::DoorX+doorHalf, warmSouth, doorTop, wallTop, beam);
	wallX("Supply.BackWall", mid-wall*.5f, east, supplyNorth, floorY, wallTop, wood);
	wallX("Supply.FrontWall", mid, east, supplySouth, floorY, wallTop, wood);
	wallZ("Supply.EastWall", east, supplyNorth-wall*.5f, supplySouth+wall*.5f, floorY, wallTop, wood);
	wallZ("Shared.North", mid, supplyNorth, joinZ-doorHalf, floorY, wallTop, wood);
	wallZ("Shared.South", mid, joinZ+doorHalf, warmSouth, floorY, wallTop, wood);
	wallZ("Shared.Lintel", mid, joinZ-doorHalf, joinZ+doorHalf, doorTop, wallTop, beam);

	const auto cap = [&](const char* id, const layout::RoomXZ& room, bool warming) {
		const float x = (room.x0+room.x1)*.5f, z = (room.z0+room.z1)*.5f;
		const std::string stem = name(id);
		// Visible dark soffit resists glare when looking back out at snow and
		// provides a physical ceiling. Gables above are presentation only.
		box(id, x, wallTop+.08f, z, room.x1-room.x0+.12f, .16f, room.z1-room.z0+.16f, beam);
		const float gableHeight = warming ? 1.30f : 1.10f;
		// A wedge includes a flat base. Keep it inside the upper part of the
		// opaque ceiling, not coplanar with (or below) the visible soffit.
		const float gableCenterY = wallTop + .11f + gableHeight*.5f;
		AddIsekaiGabledRoofAsset(desc, stem.c_str(), SnowfallMeters(x,0,z),
			gableCenterY, room.x1-room.x0+.68f, room.z1-room.z0+(warming?.96f:.64f),
			gableHeight, roof, beam);
	};
	cap("Warming.Roof", layout::WarmingRoom, true);
	cap("Supply.Roof", layout::SupplyRoom, false);

	// Warm, nearby contrast around the actual arrival opening; hardware and
	// posts stay out of the clear reveal. A small canvas wind vane differentiates
	// the shelter from the existing closed homes at ordinary eye level.
	for (int side : {-1,1}) {
		const float sx = layout::DoorX+side*(doorHalf+.16f);
		const std::string stem = side < 0 ? "Entry.West" : "Entry.East";
		detail((stem+".Jamb").c_str(),sx,(doorTop+floorY)*.5f,warmSouth+.105f,.26f,layout::ClearDoorHeight,.20f,beam);
		detail((stem+".LanternBox").c_str(),sx,2.37f,warmSouth+.27f,.27f,.41f,.27f,beam);
		detail((stem+".LanternGlass").c_str(),sx,2.38f,warmSouth+.415f,.18f,.27f,.031f,amber);
	}
	detail("Entry.Header",layout::DoorX,doorTop+.145f,warmSouth+.14f,2.83f,.22f,.25f,beam);
	detail("Entry.Badge",layout::DoorX,doorTop+.145f,warmSouth+.28f,.53f,.14f,.035f,brass);
	AddIsekaiPointLight(desc, name("Entry.WarmLight").c_str(), SnowfallMeters(layout::DoorX,2.20f,warmSouth+.45f),
		{1.0f,.60f,.25f}, 5.5f, 2.5f);

	// The south portal still opens into the full snow court. These low markers
	// set back from the free path locate the slope; they do not draw or collide
	// as a paved route on top of the deformable surface.
	const float toeAnchorZ = layout::ToeZ-.35f;
	for (int side : {-1,1}) {
		const float x = layout::DoorX+2.03f*side;
		const std::string post = side < 0 ? "Court.Approach.West" : "Court.Approach.East";
		box((post+".Post").c_str(),x,.405f,toeAnchorZ,.23f,1.47f,.23f,beam);
		detail((post+".Reflector").c_str(),x,.85f,toeAnchorZ+.13f,.20f,.19f,.034f,brass);
	}
	// A low sled rail is a recognisable place for gear instead of occupying
	// the center of the court. It keeps the eastern snow loop open.
	box("Court.SledRail.Front",2.55f,.19f,-6.58f,.29f,1.04f,.29f,beam);
	box("Court.SledRail.Back",2.55f,.19f,-8.35f,.29f,1.04f,.29f,beam);
	box("Court.SledRail.Rail",2.55f,.71f,-7.465f,.16f,.19f,1.88f,boards);

	// The eastern half of the shelter stays open as the approach to the next
	// door. Use the deep west nook as the warm seat/oven, leaving turning space.
	// An inset masonry fireback gives the actual stove a distinct surround at
	// player height. It is only part of the existing north wall's finish: no
	// new collision, light, floor trim, or overlapping ceiling planes.
	{
		constexpr float firebackLeft = west+.32f, firebackWidth = 2.74f;
		constexpr float firebackBottom = floorY+.09f, courseHeight = .55f;
		constexpr float insideWall = warmNorth+wall*.5f;
		constexpr float joint = .024f;
		constexpr float boundaries[][4] = {
			{0.0f,.83f,1.76f,firebackWidth}, {0.0f,1.09f,2.02f,firebackWidth},
			{0.0f,.69f,1.62f,firebackWidth}, {0.0f,.96f,1.94f,firebackWidth}
		};
		const DirectX::XMFLOAT4 mortar{.27f,.26f,.25f,1};
		const DirectX::XMFLOAT4 faces[] = {
			{.38f,.35f,.31f,1}, {.32f,.33f,.34f,1}, {.34f,.32f,.30f,1}
		};
		detail("Warming.Fireback.Mortar",firebackLeft+firebackWidth*.5f,firebackBottom+1.10f,
			insideWall+.014f,firebackWidth,2.20f,.038f,mortar);
		for (int row = 0; row < 4; ++row) {
			for (int column = 0; column < 3; ++column) {
				const float x0 = boundaries[row][column], x1 = boundaries[row][column+1];
				const float depth = ((row+column)&1) ? .034f : .046f;
				const std::string part = "Warming.Fireback.Block."+std::to_string(row)+"."+std::to_string(column);
				detail(part.c_str(),firebackLeft+(x0+x1)*.5f,firebackBottom+(row+.5f)*courseHeight,
					insideWall+.039f,x1-x0-joint,courseHeight-joint,depth,faces[(row+2*column)%3]);
			}
		}
		detail("Warming.Fireback.Cap",firebackLeft+firebackWidth*.5f,firebackBottom+2.25f,
			insideWall+.050f,firebackWidth,.10f,.050f,stone);
	}
	box("Warming.Hearth.Stone", -6.63f,.91f,-16.92f, 1.53f,.70f,1.42f, stone);
	box("Warming.Hearth.Iron", -6.63f,1.50f,-17.04f, 1.07f,.49f,.94f, iron);
	detail("Warming.Hearth.HeatWindow",-6.63f,1.48f,-16.56f,.67f,.19f,.025f,brass);
	detail("Warming.Hearth.Flue",-6.90f,2.58f,-17.26f,.27f,1.73f,.27f,iron);
	box("Warming.Seat",-7.43f,.80f,-13.02f,.50f,.48f,1.83f,boards);
	box("Warming.Logs",-5.50f,.84f,-17.75f,.74f,.55f,.63f,beam);
	AddIsekaiPointLight(desc, name("Warming.Hearth.Light").c_str(), SnowfallMeters(-6.63f,1.66f,-16.42f),
		{1.0f,.56f,.22f}, 6.8f, 5.3f);

	// The restock table is a physical work surface, not an interaction-only
	// marker. Its approach below is free; the room can be left via the same door.
	box("Supply.Counter",2.21f,1.00f,-17.98f,2.02f,.88f,.69f,boards);
	detail("Supply.Counter.Cloth",2.25f,1.45f,-18.02f,1.11f,.033f,.58f,slate);
	box("Supply.Crate",3.31f,.96f,-13.25f,.82f,.80f,.83f,wood);
	detail("Supply.WallShelf",3.27f,1.86f,-16.16f,.63f,.12f,2.35f,boards);
	AddIsekaiPointLight(desc, name("Supply.Light").c_str(), SnowfallMeters(2.05f,2.73f,-17.65f),
		{1.0f,.79f,.51f}, 6.6f, 3.9f);
	AddIsekaiStaticInteractable(desc, IsekaiSnowfallWarmShedService::CoalEntity, "Snowfall Coal Shelf",
		EcsInteractableKind::Pickup, SnowfallMeters(2.20f,1.16f,-17.56f), 0.0f, .40f, .46f, false, false);
	AddIsekaiStaticInteractable(desc, IsekaiSnowfallWarmShedService::HearthEntity, "Snowfall Hearth",
		EcsInteractableKind::Pickup, SnowfallMeters(-6.63f,1.13f,-16.24f), 0.0f, .40f, .46f, false, false);
}
