#include "../../AdventurerWeaponPose.h"
#include "../../AdventurerBowVisuals.h"

#include <array>
#include <cstdio>
#include <limits>

namespace {
using namespace DirectX;
using namespace isekai::adventurer;

int failures = 0;
int checks = 0;
void Check(bool pass, const char* description) {
	++checks;
	if (!pass) {
		std::fprintf(stderr, "FAIL: %s\n", description);
		++failures;
	}
}
bool Near(XMVECTOR a, XMVECTOR b) {
	return XMVectorGetX(XMVector3LengthSq(a - b)) < 1.e-8f;
}
}

int main() {
	XMFLOAT3 base{}, tip{};
	float radius = 0.f;
	const auto& blade = CombatSwordBladeGeometry();
	const auto bladeBase = blade.Base(), bladeTip = blade.Tip();
	const auto placement = XMMatrixRotationY(XM_PIDIV2) * XMMatrixTranslation(5.f, 2.f, -3.f);
	Check(SwordEdge(placement, 1.f, base, tip, radius), "blade sampled from equipped socket");
	Check(Near(XMLoadFloat3(&base), XMVector3TransformCoord(XMLoadFloat3(&bladeBase), placement)) &&
		Near(XMLoadFloat3(&tip), XMVector3TransformCoord(XMLoadFloat3(&bladeTip), placement)),
		"world sweep preserves the actual weapon model endpoints");
	Check(std::fabs(radius - blade.sweepRadius) < 1.e-5f, "existing sword sweep thickness");
	Check(!SwordEdge(placement, -1.f, base, tip, radius), "reject invalid blade scale");
	const auto invalid = XMMatrixTranslation(std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f);
	Check(!SwordEdge(invalid, 1.f, base, tip, radius), "reject invalid blade frame");

	const auto bow = XMMatrixTranslation(-.1f, 1.28f, .47f);
	const auto draw = XMMatrixTranslation(.15f, 1.32f, .04f);
	const auto origin = XMMatrixIdentity();
	XMFLOAT3 shelf{}, forward{};
	constexpr float heldBowScale = 1.32f;
	Check(BowShelfAndDirection(bow, draw, origin, heldBowScale, shelf, forward), "find arrow shelf");
	Check(Near(XMLoadFloat3(&shelf), CubeMesh::Contact::BowWindow(bow.r[3], bow, heldBowScale)),
		"arrow shelf matches rendered bow window");
	Check(Near(XMLoadFloat3(&forward), XMVector3Normalize(XMLoadFloat3(&shelf) - draw.r[3])),
		"arrow direction uses the drawing hand");
	XMFLOAT3 placedShelf{}, placedForward{};
	Check(BowShelfAndDirection(bow * placement, draw * placement, placement, heldBowScale, placedShelf, placedForward)
		&& Near(XMLoadFloat3(&placedShelf), XMVector3TransformCoord(XMLoadFloat3(&shelf), placement))
		&& Near(XMLoadFloat3(&placedForward), XMVector3TransformNormal(XMLoadFloat3(&forward), placement)),
		"rotating/translating the actor moves the projectile with the bow");
	Check(BowShelfAndDirection(bow, XMMatrixTranslation(0.f, 1.3f, .9f), origin, 1.f, shelf, forward)
		&& Near(XMLoadFloat3(&forward), origin.r[2]), "recovery pose cannot fire backwards through the archer");
	Check(!BowShelfAndDirection(bow, invalid, origin, 1.f, shelf, forward), "missing drawing hand is not a successful shot");
	Check(!BowShelfAndDirection(bow, draw, origin, 0.f, shelf, forward), "reject invalid bow scale");
	Check(!BowShelfAndDirection(XMMatrixScaling(0.f, 1.f, 1.f), draw, origin, 1.f, shelf, forward),
		"reject a collapsed bow frame");
	// In the actual arena the hand is read from a world matrix (W=1) but
	// the shelf is carried by an XMFLOAT3 (W=0). No point may leak its W into
	// the transformed local shaft, even a kilometre from the origin.
	const XMVECTOR farHand = XMVectorSet(1040.f,1.32f,-6.1f,1.f);
	const XMFLOAT3 farShelf{1039.7f,1.4f,-5.7f};
	const auto& arrow = AdventurerArrowModelGeometry();
	const auto& legacyArrow = CombatArrowModelGeometry();
	Check(arrow.shaftCenter.z == legacyArrow.shaftCenter.z && arrow.shaftSize.z == legacyArrow.shaftSize.z &&
		arrow.tipCenter.z == legacyArrow.tipCenter.z && arrow.tipSize.z == legacyArrow.tipSize.z &&
		Near(XMLoadFloat3(&arrow.nockedRoot), XMLoadFloat3(&legacyArrow.nockedRoot)),
		"adventurer arrow preserves nock, axial length and point while changing only the visible profile");
	Check(arrow.shaftSize.x < .015f && arrow.shaftSize.x == arrow.shaftSize.y && legacyArrow.shaftSize.x == .050f &&
		arrow.featherCenter.x + .5f*arrow.featherSize.x < .055f &&
		arrow.featherCenter.x - .5f*arrow.featherSize.x <= .5f*arrow.shaftSize.x,
		"narrow fletching stays attached and the legacy bolt profile does not change");
	unsigned heldArrowParts = 0;
	float heldWidth = 0.f;
	struct HeldTestPalette { XMFLOAT4 weapon{}, leather{}, metal{}; } heldPalette;
	EmitHeldArrowVisual(heldPalette,[&](auto part,auto position,auto size,auto,auto){
		if (heldArrowParts++ == 0 && part == 26u && position.z == arrow.shaftCenter.z) heldWidth = size.x;
	});
	Check(heldArrowParts == 5u && heldWidth == arrow.shaftSize.x,
		"the visible held arrow uses the same assigned profile as projectile presentation");
	const float shaftRear = arrow.shaftCenter.z-.5f*arrow.shaftSize.z;
	XMMATRIX held{};
	const bool heldReady = CubeMesh::Contact::HeldArrowFrame(farHand,XMLoadFloat3(&farShelf),
		XMVectorSet(0.f,1.f,0.f,0.f),1.f,shaftRear,1.f,held);
	Check(heldReady && XMVectorGetW(held.r[0]) == 0.f && XMVectorGetW(held.r[1]) == 0.f &&
		XMVectorGetW(held.r[2]) == 0.f && XMVectorGetW(held.r[3]) == 1.f,
		"held arrow is affine even when point inputs use different W");
	const auto rear = XMVector3TransformCoord(XMVectorSet(0.f,0.f,shaftRear,1.f),held);
	const auto head = XMVector3TransformCoord(XMVectorSet(0.f,0.f,shaftRear+arrow.shaftSize.z,1.f),held);
	Check(heldReady && Near(rear,farHand) &&
		std::fabs(CubeMesh::Contact::Length(head-rear)-arrow.shaftSize.z) < .001f,
		"arrow shaft remains attached to the hand and 0.72m in the remote arena");
	auto palmedSword = placement;
	CenterHiltAtPalm(palmedSword,farHand,-.08f);
	Check(Near(palmedSword.r[1],placement.r[1]) &&
		Near(XMVector3TransformCoord(XMVectorSet(0,-.08f,0,1),palmedSword),farHand),
		"palm receives the actual hilt centre without changing the authored blade axis");
	auto upright = XMMatrixRotationX(-1.f)*bow;
	Check(BuildUprightBowGrip(upright,draw.r[3],origin) && Near(upright.r[3],bow.r[3]) &&
		std::fabs(XMVectorGetX(XMVector3Dot(upright.r[1],upright.r[2]))) < .0001f &&
		XMVectorGetY(upright.r[1]) > .95f && XMVectorGetW(upright.r[2]) == 0.f,
		"the bow keeps its socket position and rigid upright limbs independently of wrist twist");
	Check(!BowUsesHandAim("BowIdle") && !BowUsesHandAim("BowAimWalk") && !BowUsesHandAim("BowRun") &&
		!BowUsesHandAim("BowHit") && BowUsesHandAim("BowDraw") && BowUsesHandAim("BowRelease"),
		"carry and hit reactions do not use the free hand to aim the bow");
	Check(BowDrawClipHoldsArrow("BowDraw") && BowDrawClipHoldsArrow("BowOverdraw") &&
		!BowDrawClipHoldsArrow("BowIdle") && !BowDrawClipHoldsArrow("BowAimWalk") && !BowDrawClipHoldsArrow("BowRelease"),
		"approved rigs may show the in-hand arrow during active draw only");
	const auto carryingSocket = (XMMatrixRotationX(-1.f)*bow)*placement;
	auto carried = carryingSocket;
	Check(BuildUprightBowGrip(carried,(draw*placement).r[3],placement,false) &&
		Near(carried.r[3],carryingSocket.r[3]) && Near(carried.r[1],placement.r[1]) && Near(carried.r[2],placement.r[2]),
		"the carried bow remains on the live palm and follows body forward through a turn");
	struct BowTestPalette { XMFLOAT4 weapon{}, leather{}, metal{}; } testPalette;
	struct BowTestPart { XMFLOAT3 center{}, dimensions{}, rotation{}; };
	const auto recipe = [&](BowBendPlane plane) {
		std::array<BowTestPart,5> parts{};
		EmitBowVisual(testPalette,1.f,[&](auto, uint32_t id, const XMFLOAT3& p, const XMFLOAT3& size,
			const XMFLOAT4&, float, const XMFLOAT3& rotation) { parts[id-21u] = {p,size,rotation}; },plane);
		return parts;
	};
	const auto oldBow = recipe(BowBendPlane::Legacy), alignedBow = recipe(BowBendPlane::Arrow);
	const auto bowTip = [](const BowTestPart& p,float sign) {
		const auto axis=XMMatrixRotationRollPitchYaw(p.rotation.x,p.rotation.y,p.rotation.z).r[1];
		return XMLoadFloat3(&p.center)+axis*(p.dimensions.y*.5f*sign);
	};
	const auto upperTip = bowTip(alignedBow[0],1.f), lowerTip = bowTip(alignedBow[1],-1.f);
	Check(Near(XMLoadFloat3(&alignedBow[2].center),XMLoadFloat3(&oldBow[2].center)) &&
		std::fabs(XMVectorGetX(upperTip)-kLegacyBowGripCenter.x) < .0001f &&
		std::fabs(XMVectorGetX(lowerTip)-kLegacyBowGripCenter.x) < .0001f &&
		XMVectorGetZ(upperTip) < kLegacyBowGripCenter.z && XMVectorGetZ(lowerTip) < kLegacyBowGripCenter.z,
		"approved limbs curve behind the same grip in the arrow's plane");
	Check(std::fabs(CubeMesh::Contact::Length(upperTip-lowerTip)-
		CubeMesh::Contact::Length(bowTip(oldBow[0],1.f)-bowTip(oldBow[1],-1.f))) < .0001f &&
		Near(XMLoadFloat3(&oldBow[0].dimensions),XMLoadFloat3(&alignedBow[0].dimensions)),
		"changing the bend plane does not stretch the rigid bow or its limb-tip distance");
	const auto runSocket = XMMatrixTranslation(-.15f,.68f,.10f);
	auto runCarry = runSocket;
	Check(BowCarryPitch("BowIdle") == 0.f && BowCarryPitch("BowDraw") == 0.f &&
		BuildUprightBowGrip(runCarry,invalid.r[3],origin,false,BowCarryPitch("BowRun")) &&
		Near(runCarry.r[3],runSocket.r[3]) && XMVectorGetZ(runCarry.r[1]) > .30f,
		"run carries the bow pitched forward around the same hand even if the free hand is invalid");
	const auto toRun = XMMatrixTranslation(-kLegacyBowGripCenter.x,-kLegacyBowGripCenter.y,-kLegacyBowGripCenter.z)*runCarry;
	const float lowerTipY=XMVectorGetY(XMVector3TransformCoord(bowTip(alignedBow[1],-1.f),toRun));
	const float lowerRadius=alignedBow[1].dimensions.x*.5f;
	Check(lowerTipY-lowerRadius > .030f,
		"the running lower limb clears the floor by at least 3 cm at the observed low grip anchor");
	Check(BowStringSeatWeight(.46f,1.f,1.f) == 1.f && BowStringSeatWeight(1.064f,1.f,1.f) == 0.f,
		"a true seated stance pulls the string; a quiver reach beyond the rigid arrow cannot pull it");
	const auto contactFade = BowStringSeatWeight(.72f,1.f,1.f);
	Check(contactFade > .48f && contactFade < .52f,
		"geometric nock blend through the real arrowhead clearance avoids a binary snap");
	const auto airborne = XMMatrixRotationX(-XM_PIDIV2)*placement;
	auto shield = airborne;
	Check(SeatShieldOnPalm(shield,farHand,placement,-.115f,true) && Near(shield.r[2],placement.r[2]) &&
		Near(shield.r[1],g_XMIdentityR1) &&
		Near(XMVector3TransformCoord(XMVectorSet(0.f,0.f,-.115f,1.f),shield),farHand),
		"raised plate faces defending body yaw and its rear handle stays on the live palm");
	shield = airborne;
	Check(SeatShieldOnPalm(shield,farHand,placement,-.051f,false) &&
		XMVectorGetX(XMVector3Dot(shield.r[2],placement.r[2])) > .98f && std::fabs(XMVectorGetY(shield.r[2])) < .15f &&
		Near(XMVector3TransformCoord(XMVectorSet(0.f,0.f,-.051f,1.f),shield),farHand),
		"lowered shield keeps its strap at the palm and cannot turn horizontal with a bent wrist");
	shield = XMMatrixRotationY(-XM_PIDIV2)*placement;
	Check(SeatShieldOnPalm(shield,farHand,placement,-.115f,false) &&
		XMVectorGetX(XMVector3Dot(shield.r[2],placement.r[2])) > .94f &&
		XMVectorGetX(XMVector3Dot(shield.r[2],placement.r[2])) < .99f &&
		Near(XMVector3TransformCoord(XMVectorSet(0.f,0.f,-.115f,1.f),shield),farHand),
		"lowered standard shield retains small arm-driven sway while its handle stays seated");
	for (float handle : {-.051f,-.115f}) {
		const auto authored = XMMatrixRotationY(-XM_PIDIV2) * XMMatrixRotationX(.36f) * placement;
		auto defended = authored;
		Check(SeatShieldOnPalm(defended,farHand,placement,handle,true), "exact raised reference");
		float lastAlignment = -1.f;
		for (int i = 0; i <= 16; ++i) {
			auto easing = authored;
			const bool seated = SeatShieldOnPalm(easing,farHand,placement,handle,false,static_cast<float>(i)/16.f);
			const float alignment = XMVectorGetX(XMVector3Dot(easing.r[2],defended.r[2]));
			Check(seated && alignment >= lastAlignment - 1.e-6f &&
				Near(XMVector3TransformCoord(XMVectorSet(0.f,0.f,handle,1.f),easing),farHand),
				"guard preparation faces forward smoothly without detaching either handle depth");
			lastAlignment = alignment;
			if (i==16) Check(Near(easing.r[0],defended.r[0]) && Near(easing.r[1],defended.r[1]) &&
				Near(easing.r[2],defended.r[2]) && Near(easing.r[3],defended.r[3]),
				"prepared shield frame is identical to native raised orientation at full weight");
		}
	}
	std::printf("Adventurer weapon pose: %d/%d passed\n", checks - failures, checks);
	return failures == 0 ? 0 : 1;
}
