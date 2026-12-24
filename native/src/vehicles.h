// Vehicles the sniper can drive: a jeep with a mounted machine gun, a quad bike
// (fast, light) and an armoured truck (slow, tough, rams anything). Arcade
// handling: they follow the ground, tilt to the slope, stop at walls, trunks and
// deep water, and run enemies down. E (or the pad's D-pad right) gets in and out.
//
// While driving, the sniper rides in the seat: enemies still aim at him, but the
// vehicle's armour takes most of each hit (see absorb).
#pragma once

#include "common.h"
#include "levels.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace godot {
class CPUParticles3D;
class SpotLight3D;
}

namespace zama {

class World;
class ZamaGame;
class Player;

enum class VehicleKind { Jeep = 0, Bike, Truck };

struct VehicleSpec {
	const char *name;
	float max_speed;      // m/s forward
	float accel;          // m/s^2
	float turn;           // rad/s at speed
	float health;
	float half_length, half_width;
	float seat_height;
	bool gun;             // mounted machine gun
	float share;          // part of each hit that reaches the driver
};
const VehicleSpec &vehicle_spec(VehicleKind k);

struct Vehicle {
	VehicleKind kind = VehicleKind::Jeep;
	godot::AnimatableBody3D *body = nullptr;
	godot::Node3D *model = nullptr, *gun = nullptr;
	godot::MeshInstance3D *flash = nullptr;
	std::vector<godot::Node3D *> wheels, front_wheels;
	godot::Node3D *chassis = nullptr;   // the body on its springs (wheels stay on the model)
	std::vector<godot::MeshInstance3D *> tail_lights;
	godot::Ref<godot::Material> tail_dim, tail_bright;
	godot::CPUParticles3D *dust = nullptr, *exhaust = nullptr;
	godot::SpotLight3D *headlight = nullptr;
	godot::Vector3 pos, up = godot::Vector3(0, 1, 0);
	float heading = 0, speed = 0, steer = 0, health = 100, wheel_spin = 0;
	float lateral = 0;                  // sideways slide, m/s (+ = to the right)
	float slip = 0;                     // how hard the tyres are scrubbing, m/s
	int gear = 1;                       // 1..gears; reverse drives in first
	float rpm = 850, shift_cut = 0, load = 0;
	float pitch = 0, pitch_v = 0, roll = 0, roll_v = 0, heave = 0, heave_v = 0;
	float odometer = 0, last_speed = 0, last_grade = 0, accel = 0;
	bool braking = false;
	float fire_cd = 0, heat = 0, flash_time = 0, smoke = 0;
	bool overheated = false, dead = false;
	float death_time = 0;
};

int vehicle_gears(VehicleKind k);

class Vehicles {
public:
	void spawn(godot::Node3D *parent, const World &world, const LevelDef &def, uint64_t seed, float armour_upgrade);
	// Getting in and out, driving, the gun, the chase camera. Call every physics frame.
	void step(float dt, ZamaGame &game, Player &player);
	bool driving() const { return current_ >= 0; }
	const Vehicle *current() const { return current_ >= 0 ? &list_[current_] : nullptr; }
	// The vehicle the sniper could get into now (for the HUD prompt), or null.
	const Vehicle *nearby() const { return nearby_ >= 0 ? &list_[nearby_] : nullptr; }
	// A hit on the driver: returns what reaches him; the vehicle takes the rest.
	float absorb(float amount, ZamaGame &game, Player &player);
	void blast(const godot::Vector3 &at, float radius, float damage, ZamaGame &game, Player &player);
	const std::vector<Vehicle> &list() const { return list_; }
	// Debug / screenshots: put the player in the first vehicle.
	void enter_first(ZamaGame &game, Player &player);

private:
	void build(Vehicle &v);
	void place(Vehicle &v);
	void enter(int index, ZamaGame &game, Player &player);
	void exit(ZamaGame &game, Player &player, bool thrown);
	void drive(Vehicle &v, float dt, ZamaGame &game, Player &player);
	void fire_gun(Vehicle &v, ZamaGame &game, Player &player);
	void update_camera(Vehicle &v, float dt, Player &player);
	void wreck(Vehicle &v, ZamaGame &game, Player &player);
	void detail(Vehicle &v);
	void suspension(Vehicle &v, float dt);
	void effects(Vehicle &v, bool driven);

	const World *world_ = nullptr;
	godot::Node3D *parent_ = nullptr;
	std::vector<Vehicle> list_;
	godot::Camera3D *camera_ = nullptr;
	int current_ = -1, nearby_ = -1;
	int hinted_ = -1;   // the vehicle whose "get in" hint was shown last
	float armour_ = 0;          // Armoury upgrade: damage the vehicle takes is cut by this
	float enter_cd_ = 0;
	godot::Vector3 cam_pos_;
	bool cam_init_ = false;
	float cam_fov_ = 70.0f, cam_shake_ = 0.0f, cam_time_ = 0.0f;
	bool fx_scaled_ = false;
	// Debug / screenshots: --vehicle=N picks which one --at-vehicle enters; --drive-test
	// holds the throttle, steers and pulls the handbrake on a timer.
	int debug_vehicle_ = 0;
	bool drive_test_ = false;
	float drive_t_ = 0;
};

} // namespace zama
