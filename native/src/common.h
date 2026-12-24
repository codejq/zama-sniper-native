// Shared constants and small helpers for the Zama Sniper prototype.
#pragma once

#include <godot_cpp/variant/string.hpp>

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cmath>
#include <cstdint>

namespace zama {

// Text with non-ASCII characters (the middle dot, ellipsis): godot::String reads a
// plain char* as Latin-1, so UTF-8 literals must go through here.
inline godot::String U(const char *utf8) { return godot::String::utf8(utf8); }


// Physics layers (bit values). Keep in sync with docs/PLAN.md "Physics layers".
constexpr uint32_t LAYER_WORLD = 1u << 0;     // terrain, houses, trees, rocks
constexpr uint32_t LAYER_PLAYER = 1u << 1;
constexpr uint32_t LAYER_ROBOT = 1u << 2;
constexpr uint32_t LAYER_VEHICLE = 1u << 4;
constexpr uint32_t LAYER_CIVILIAN = 1u << 3;

constexpr float GRAVITY = 9.8f;

// World size: a square of WORLD_SIZE metres centred on the origin.
constexpr int WORLD_SIZE = 512;   // 512 m: heightmap is 513x513 (power of two + 1, what Jolt wants)
constexpr float WATER_LEVEL = -2.5f;

// Input from the on-screen touch controls, read by the player each frame.
struct TouchState {
	godot::Vector2 move;          // joystick, -1..1 on both axes (y forward = -1)
	godot::Vector2 look_delta;    // pixels dragged since last frame
	bool fire = false;            // edge: set when pressed, cleared by the player
	bool scope_toggle = false;    // edge
	bool jump = false;            // edge
	bool crouch_toggle = false;   // edge
	bool reload = false;          // edge
	bool melee = false;           // edge
	bool grenade = false;         // edge
	bool interact = false;        // edge (enter / leave a vehicle, plant a charge)
	bool brake = false;           // held: the vehicle's handbrake
	bool fire_held = false;       // held: automatic guns and the vehicle gun keep firing
	bool weapon_next = false;     // edge: next weapon
	bool missile = false;         // edge: fire a missile
	bool view_next = false;       // edge: next camera view (behind, face, first person)
	bool active = false;          // any touch input seen this session
};

// Simple deterministic PRNG (xorshift) so worlds and AI are reproducible from a seed.
struct Rng {
	uint64_t s;
	explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
	uint64_t next() {
		s ^= s << 13;
		s ^= s >> 7;
		s ^= s << 17;
		return s;
	}
	float unit() { return float(next() >> 40) / float(1ull << 24); }               // [0,1)
	float range(float a, float b) { return a + (b - a) * unit(); }
	int range_i(int a, int b) { return a + int(next() % uint64_t(b - a + 1)); }    // [a,b]
	bool chance(float p) { return unit() < p; }
};

inline float flat_dist(const godot::Vector3 &a, const godot::Vector3 &b) {
	float dx = a.x - b.x, dz = a.z - b.z;
	return std::sqrt(dx * dx + dz * dz);
}

} // namespace zama
