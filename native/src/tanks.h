// Tanks, ported from the browser game (world/src/enemies/tank.ts and tank-mesh.ts):
// they drive patrol routes (a ring round the village and loops across open
// country), notice the player like the robots do, swing the turret round, halt
// and fire shells that burst with splash damage, and hear gunshots. Rifle rounds
// take 100 of their 400 armour, carbine rounds 25. A destroyed tank goes dark,
// its turret slumps, and it smokes.
//
// Each tank is an AnimatableBody3D on the robot layer (so rounds and the player
// hit it) whose transform is set every physics frame, tilted to the ground.
#pragma once

#include "common.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace zama {

class World;
class Player;
class AiDirector;
class ZamaGame;

struct Tank {
	enum class Mode { Patrol, Alert, Dead };

	godot::AnimatableBody3D *body = nullptr;
	godot::Node3D *turret = nullptr, *barrel = nullptr;
	godot::CollisionShape3D *turret_shape = nullptr;
	godot::MeshInstance3D *muzzle = nullptr;
	std::vector<godot::MeshInstance3D *> wheels, paint, puffs;

	std::vector<godot::Vector3> route;
	int waypoint = 0, direction = 1;
	godot::Vector3 pos;
	float heading = 0;      // hull, radians, 0 = +Z (forward is (sin, 0, cos))
	float turret_yaw = 0;   // world space
	Mode mode = Mode::Patrol;
	float health = 400;
	float awareness = 0;
	bool has_last = false;
	godot::Vector3 last_known;
	float sight_timer = 0, since_seen = 99, fire_cooldown = 2, since_shot = 99, death_time = 0, odometer = 0;
	bool sees = false;

	bool alive() const { return mode != Mode::Dead; }
};

class Tanks {
public:
	void spawn(godot::Node3D *parent, const World &world, int count, uint64_t seed);
	void step(float dt, Player &player, AiDirector &ai, ZamaGame &game);
	// A gunshot at `origin`: tanks within earshot swing round to look.
	void hear(const godot::Vector3 &origin);
	// The tank whose body is `collider`, if any.
	Tank *find(godot::Object *collider);
	// A round hit the tank. Returns true when it is destroyed.
	bool damage(Tank &t, float amount, const godot::Vector3 &shooter);
	int alive() const;
	int total() const { return int(tanks_.size()); }
	const std::vector<Tank> &list() const { return tanks_; }
	std::vector<Tank> &list() { return tanks_; }
	// A fireball and smoke (and its sound) at `at`; size 1 is a shell burst.
	void explode(const godot::Vector3 &at, float size);

private:
	struct Shell { godot::Vector3 from, to; float flight = 0, age = 0; godot::MeshInstance3D *mesh = nullptr; };
	struct Blast { godot::MeshInstance3D *fire = nullptr, *smoke = nullptr; float age = 0, size = 1; bool active = false; };

	void build(Tank &t, const godot::Color &paint);
	void place(Tank &t);
	void pose(Tank &t, float time);
	bool fire(Tank &t, Player &player, Shell &out);
	bool clear_line(const godot::Vector3 &from, const godot::Vector3 &to, godot::Vector3 *hit) const;
	std::vector<std::vector<godot::Vector3>> plan_routes(int count, Rng &rng) const;

	const World *world_ = nullptr;
	godot::Node3D *parent_ = nullptr;
	std::vector<Tank> tanks_;
	std::vector<Shell> shells_;
	std::vector<godot::MeshInstance3D *> shell_pool_;
	std::vector<Blast> blasts_;
	Rng rng_;
	float time_ = 0;
};

} // namespace zama
