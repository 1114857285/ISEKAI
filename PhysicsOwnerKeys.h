#pragma once

#include <cstdint>

namespace PhysicsOwnerKeys {
// A motion controller has a generation-stamped owner; legacy authored ECS
// bodies may still publish the plain entity id. A self-query may exclude both.
constexpr std::uint64_t CharacterController(std::uint32_t id, std::uint32_t generation) {
	return (static_cast<std::uint64_t>(generation) << 32) | id;
}
}
