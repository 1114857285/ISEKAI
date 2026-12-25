#include "../../CharacterShieldDefense.h"

#include <cstdio>

int main() {
	using namespace CharacterShieldDefense;
	using P = PartVector;
	const P torso{0, .96f, 0};
	const P front{0,0,1};
	const P close{0,0,.748f};
	P witness{};
	const auto block = [&](P source, P face = P{0,0,1}, float scale = 1.f) {
		return TryFrontalMeleeGuardWitness(torso, face, source, scale, PlateShape::Standard, witness);
	};
	const bool faceWorks = block(close) && witness.y > torso.y && witness.z > 0.f && witness.z < close.z;
	const bool rotatedWorks = block({.748f,0,0},{1,0,0}) && witness.x > 0 && witness.z == 0;
	const bool veryClose = block({0,0,.10f}) && witness.z > 0 && witness.z < .10f;
	if (!faceWorks || !rotatedWorks || !veryClose || block({0,0,-.748f},front) || block({.748f,0,0},front) ||
		block(close,front,0.f) || block(torso,front)) {
		std::fputs("Frontal guard failed an angle, rotation, or source-order invariant.\n", stderr);
		return 1;
	}
	State guard = Standard();
	const auto impact = InterceptAtPlate(guard,16.f);
	if (!impact.FullyBlocked() || guard.remaining != Standard().remaining-16.f || Intercept(guard,false,true,16.f).Blocked()) return 1;
	std::puts("Frontal guard geometry and one-impact resource semantics passed.");
}
