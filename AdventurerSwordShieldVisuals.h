#pragma once

#include "CharacterShieldDefense.h"
#include "CombatWeaponGeometry.h"
#include "CubeMeshEquipmentJoin.h"
#include "CubeMeshSwordGrip.h"
#include "PrimitiveMeshFactory.h"

namespace isekai::adventurer {

// Model-local art shared by both attachment paths. The caller owns sockets,
// instance transforms and gameplay; these recipes supply only visible parts.
template<class Palette, class Append>
void EmitSwordVisual(const Palette& palette, bool wornIron, Append&& append) {
	const auto& blade = CombatSwordBladeGeometry();
	const auto finish = wornIron ? DirectX::XMFLOAT4{.38f,.41f,.42f,1.f} : palette.weapon;
	using Mesh = PrimitiveMeshKind;
	append(Mesh::Octahedron,18u,{0.f,-.23f,0.f},{.16f,.16f,.15f},palette.metal,.30f,{});
	append(Mesh::Cylinder,18u,CubeMesh::kLongswordHilt.Center(),CubeMesh::kLongswordHilt.Size(),palette.leather,.72f,{});
	append(Mesh::Cylinder,18u,{0.f,.055f,0.f},CubeMesh::Attachment::SwordGuard.CylinderSize(),
		palette.metal,.24f,CubeMesh::Attachment::CrossguardRoll);
	const auto& cap=CubeMesh::Attachment::SwordCap;
	for (float side : {-1.f,1.f})
		append(Mesh::Pyramid,18u,cap.Center(side),cap.size,palette.metal,.24f,cap.Roll(side));
	append(Mesh::Cube,19u,blade.lowerCenter,blade.lowerSize,finish,wornIron ? .64f : .34f,{});
	append(Mesh::Cube,19u,blade.upperCenter,blade.upperSize,finish,wornIron ? .60f : .30f,{});
	append(Mesh::Pyramid,19u,blade.tipCenter,blade.tipSize,finish,wornIron ? .57f : .26f,{});
	append(Mesh::Cube,19u,{0.f,.67f,.051f},{.030f,.88f,.018f},palette.metal,.18f,{});
}

template<class Palette, class Append>
void EmitShieldVisual(const Palette& palette, uint32_t mask, bool showGrip, float shieldHandleZ, Append&& append) {
	using namespace CharacterShieldDefense;
	using Mesh = PrimitiveMeshKind;
	const auto shape=PlateShapeForEquipment(mask);
	const bool timber=shape==PlateShape::Timber;
	if (timber) {
		for (float y : {-.117f,.205f})
			append(Mesh::Cube,20u,{0.f,y,kTimberStrapZ},{.445f,.053f,.046f},palette.leather,.85f,{});
	} else if (showGrip) {
		append(Mesh::Cylinder,66u,{0.f,0.f,shieldHandleZ},{.048f,.21f,.048f},palette.leather,.72f,{});
		for (float y : {-.09f,.09f})
			append(Mesh::Cube,67u,{0.f,y,-.082f},{.054f,.042f,.081f},palette.metal,.54f,{});
	}
	ForEachPlatePart(shape,[&](const PlatePart& part) {
		const auto mesh=part.mesh==PartMesh::Wedge ? Mesh::Wedge :
			part.mesh==PartMesh::Pyramid ? Mesh::Pyramid :
			part.mesh==PartMesh::Cylinder ? Mesh::Cylinder : Mesh::Cube;
		auto color=palette.shield;
		float roughness=.64f;
		switch (part.finish) {
		case PartFinish::Rim: color=palette.metal; roughness=.26f; break;
		case PartFinish::Spine: color=palette.metal; roughness=.18f; break;
		case PartFinish::Boss: color=timber ? DirectX::XMFLOAT4{.31f,.29f,.25f,1.f} : palette.weapon;
			roughness=timber ? .59f : .20f; break;
		case PartFinish::TimberCenter: color={.39f,.26f,.14f,1.f}; roughness=.90f; break;
		case PartFinish::TimberEdge: color={.29f,.19f,.11f,1.f}; roughness=.90f; break;
		case PartFinish::Plate: break;
		}
		append(mesh,20u,{part.center.x,part.center.y,part.center.z},{part.size.x,part.size.y,part.size.z},
			color,roughness,{part.pitch,0.f,part.roll});
	});
}

} // namespace isekai::adventurer
