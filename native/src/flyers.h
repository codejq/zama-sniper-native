// Birds and drones in the sky: ten kinds, none of them needed to finish a mission.
//  * The red bird is a friend: shooting it gives bonus points and health.
//  * Crows, hawks, eagles and vultures dive at the sniper and peck.
//  * Drones: a scout and a gun drone that shoot, a kamikaze drone that dives and
//    explodes, a bomber that drops bombs from above and a heavy drone with rockets.
// They are not physics bodies: rounds, the vehicle gun, missiles and blasts test
// against their spheres here, so nothing else (line of sight, the AI) sees them or
// changes because of them. Auto-aim asks `attacking_drone` for drones that are
// attacking the sniper right now, and only those.
#pragma once

#include "common.h"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <vector>

namespace zama {

class ZamaGame;
class Player;
class World;

enum class FlyerKind { RedBird = 0, Crow, Hawk, Eagle, Vulture, ScoutDrone, GunDrone, KamikazeDrone, BomberDrone, HeavyDrone, COUNT };
constexpr int FLYER_KINDS = int(FlyerKind::COUNT);

struct FlyerSpec {
	const char *name;
	bool drone;
	float health;     // a rifle round does 100 to the body
	float speed;      // m/s cruising
	float span;       // wingspan or frame size (m)
	float radius;     // hit sphere (generous: they are small and far)
	int points;
	float damage;     // a peck, a burst, a blast
	float aggro;      // starts attacking within this distance of the sniper (0: never)
};
const FlyerSpec &flyer_spec(FlyerKind k);

class Flyers {
public:
	// `count` flyers at once; each one shot down comes back as a new one later.
	void spawn(godot::Node3D *parent, const World &world, int count, uint64_t seed);
	void step(float dt, ZamaGame &game, Player &player);
	// A round from `a` to `b`: hits the nearest flyer on the way, if any. Returns its
	// index and where it was hit, or -1.
	int ray_hit(const godot::Vector3 &a, const godot::Vector3 &b, godot::Vector3 &at) const;
	// Damage from the sniper (rounds, the vehicle gun, missiles). Gives the score.
	void damage(int index, float amount, ZamaGame &game, Player &player);
	// A blast: hurts every flyer within `radius` (scored only when it is the sniper's).
	void blast(const godot::Vector3 &at, float radius, float damage, bool by_player, ZamaGame &game, Player &player);
	int alive() const;
	// Screenshots and tests (--sky-test): every kind in a row ahead of `eye`, hovering.
	void gather(const godot::Vector3 &eye, const godot::Vector3 &forward, bool attack = false);
	// The nearest flyer still in the air (tests). False if there is none.
	bool nearest(const godot::Vector3 &from, godot::Vector3 &out) const;
	// Auto-aim: true while flyer `index` is a drone attacking the sniper (diving at him,
	// shooting, bombing or firing rockets); `pos` is where it is and `name` its kind.
	bool attacking_drone(int index, godot::Vector3 &pos, const char **name = nullptr) const;
	// Test (--drone-aim-test): one gun drone, attacking, off to the side of `eye`.
	void debug_attacker(const godot::Vector3 &eye, const godot::Vector3 &forward);
	// Drones shot down by the sniper since the mission started (tests).
	int drones_down() const { return drones_down_; }
	int size() const { return int(list_.size()); }
	// Flyer `index`'s model and its kind (debug cameras).
	godot::Node3D *node(int index) const { return index >= 0 && index < int(list_.size()) ? list_[index].node : nullptr; }
	FlyerKind kind(int index) const { return index >= 0 && index < int(list_.size()) ? list_[index].kind : FlyerKind::Crow; }

private:
	enum State { CRUISE, ATTACK, RETREAT, FALLING, GONE };
	struct Flyer {
		FlyerKind kind = FlyerKind::Crow;
		godot::Node3D *node = nullptr;
		godot::Node3D *wing_l = nullptr, *wing_r = nullptr;   // birds: shoulder pivots
		godot::Node3D *hand_l = nullptr, *hand_r = nullptr;   // and wrist pivots (the wing tips curl)
		std::vector<godot::Node3D *> rotors;                    // drones
		godot::Vector3 pos, vel, home;
		float health = 1, altitude = 30, orbit = 40, angle = 0, phase = 0;
		float cooldown = 0, timer = 0, respawn = 0, spin = 0;
		State state = GONE;
	};
	void make(Flyer &f, FlyerKind kind, const godot::Vector3 &near);
	void build_mesh(Flyer &f);
	void kill(Flyer &f, ZamaGame &game, Player &player, bool by_player);
	FlyerKind pick_kind();
	void steer(Flyer &f, const godot::Vector3 &target, float speed, float dt, float turn);

	godot::Ref<godot::Mesh> ball_, box_, disc_, cone_;
	// Feathered panels (unit size, scaled per bird): inner wing, outer wing, tail fan.
	godot::Ref<godot::Mesh> wing_in_, wing_out_, tail_;
	godot::Node3D *parent_ = nullptr;
	const World *world_ = nullptr;
	std::vector<Flyer> list_;
	Rng rng_;
	float hint_ = 12.0f;   // seconds until the one-time hint about them
	int drones_down_ = 0;
	bool birds_placed_ = false;   // birds moved in round the sniper on the first step
};

} // namespace zama
