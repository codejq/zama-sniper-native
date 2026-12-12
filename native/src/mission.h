// The mission objective of the current level (see levels.cpp): what has to be
// done to win, its progress, and the marker the HUD points at.
//
//  Eliminate     every enemy and tank
//  DestroyTanks  every tank (the infantry is optional)
//  Assassinate   N commanders, picked out by a gold crest and beam
//  Sabotage      N fuel depots (rifle rounds, grenades or a vehicle's gun)
//  Extract       take the intel case from a house to the extraction flare
//  Survive       hold the radio mast's zone for N seconds against waves
//  Boss          defeat the Warlord, a giant robot that fires rockets
#pragma once

#include "common.h"
#include "levels.h"

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/variant/string.hpp>

#include <vector>

namespace zama {

class ZamaGame;
class World;
class AiDirector;
class Tanks;
class Robot;

class Mission {
public:
	void setup(ZamaGame *game, const World &world, AiDirector &ai, Tanks &tanks, const LevelDef &def, uint64_t seed);
	void step(float dt);
	// A round hit `collider`: true if it was a depot (it takes the damage).
	bool hit(godot::Object *collider, const godot::Vector3 &pos, float damage);
	void blast(const godot::Vector3 &at, float radius, float damage);

	bool complete() const { return complete_; }
	godot::String objective_line() const;
	godot::String short_goal() const;   // the briefing's one-line goal
	bool has_marker() const { return has_marker_; }
	godot::Vector3 marker() const { return marker_; }
	godot::String marker_label() const { return marker_label_; }
	const Robot *boss() const { return boss_; }
	float boss_max_health() const { return boss_max_; }
	float zone_radius() const { return zone_radius_; }
	bool in_zone() const { return in_zone_; }

private:
	struct Depot {
		godot::StaticBody3D *body = nullptr;
		godot::Node3D *node = nullptr;
		godot::Vector3 pos;
		float health = 300;
		bool destroyed = false;
	};
	void build_depot(const godot::Vector3 &pos);
	void destroy_depot(Depot &d);
	godot::Node3D *beam(const godot::Vector3 &at, const godot::Color &c, float height);
	void alert_wave(int squads);

	ZamaGame *game_ = nullptr;
	const World *world_ = nullptr;
	AiDirector *ai_ = nullptr;
	Tanks *tanks_ = nullptr;
	LevelDef def_{};
	godot::Node3D *root_ = nullptr;

	bool complete_ = false;
	bool has_marker_ = false;
	godot::Vector3 marker_;
	godot::String marker_label_;
	float time_ = 0;

	std::vector<Depot> depots_;
	std::vector<Robot *> commanders_;
	Robot *boss_ = nullptr;
	float boss_max_ = 1, rocket_timer_ = 4, salvo_gap_ = 0;
	int salvo_left_ = 0;

	// Extract.
	godot::Node3D *intel_ = nullptr, *intel_item_ = nullptr, *flare_ = nullptr;
	godot::Vector3 intel_pos_, extract_pos_;
	bool carrying_ = false;
	float hold_ = 0;

	// Survive.
	godot::Node3D *mast_ = nullptr;
	godot::MeshInstance3D *mast_light_ = nullptr;
	godot::Vector3 mast_pos_;
	float held_ = 0, wave_timer_ = 12;
	int wave_ = 0;
	float zone_radius_ = 0;
	bool in_zone_ = false;
};

} // namespace zama
