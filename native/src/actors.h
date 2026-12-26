// Robots and civilians. They hold state and visuals only; all decisions and
// movement are driven by the AiDirector, which updates them on a time budget.
#pragma once

#include "common.h"

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace zama {

// Robot moods, as in the browser game: the visor glows cyan (patrol),
// amber (suspicious or searching) or red (alert: hunting the player).
enum class RobotState { Patrol, Suspicious, Search, Engage, Dead };
enum class CivilianState { Wander, Flee, Hide, Dead };
// Innocents: grown-ups, children (the same bodies, smaller) and family dogs.
enum class CivKind { Adult, Child, Dog };

// Update tier by distance to the player (see docs/PLAN.md "AI level of detail").
enum class Tier { Near = 0, Mid = 1, Far = 2 };

// Combat robots are 1.8x human size: big, slow, armoured. Human soldiers are
// life-size, quicker on their feet and fire faster (browser game: SENTRY_KINDS).
constexpr float ROBOT_SCALE = 1.8f;
enum class EnemyKind { Robot, Soldier };

// How an alerted enemy fights (browser game: sentry.ts planTactic):
//  Cover   - running to, or holding, a spot behind a trunk or wall;
//  Flank   - swinging round to the player's side;
//  Engage  - in range: shooting and sidestepping;
//  Advance - no cover ahead: straight at the player.
enum class Tactic { Advance, Cover, Flank, Engage };

class Robot : public godot::CharacterBody3D {
	GDCLASS(Robot, godot::CharacterBody3D)

public:
	void setup(int squad, const godot::Vector3 &spawn, uint64_t seed, EnemyKind kind = EnemyKind::Robot);
	// Returns true if this hit destroyed the robot.
	bool take_hit(float height_on_body, float damage);
	bool is_head_height(float height_on_body) const { return height_on_body > (crouched_ ? 1.0f : 1.52f) * scale; }
	bool alive() const { return state != RobotState::Dead; }
	bool is_soldier() const { return kind == EnemyKind::Soldier; }
	void animate(float delta, float speed);
	void set_state(RobotState s);
	godot::Vector3 eye() const { return get_global_position() + godot::Vector3(0, 1.7f * scale, 0); }
	godot::Vector3 chest() const { return get_global_position() + godot::Vector3(0, (crouched_ ? 0.8f : 1.2f) * scale, 0); }
	bool is_crouched() const { return crouched_; }
	godot::Vector3 gun() const;
	// The carbine falls from its hands when it dies (the player can take it).
	void drop_gun();
	float body_radius() const { return is_soldier() ? 0.35f : 0.65f; }

	// Driven by the director.
	RobotState state = RobotState::Patrol;
	Tier tier = Tier::Far;
	int squad = 0;
	float health = 100.0f;
	float awareness = 0;          // 0..1.2: 0.35 suspicious, 1 alert
	godot::Vector3 spawn;
	godot::Vector3 target;        // where it is walking to
	godot::Vector3 last_known;    // last known player position
	bool has_last_known = false;
	float think_timer = 0, fire_timer = 1, since_seen = 99, search_timer = 0;
	float avoid_timer = 0, avoid_sign = 1, strafe_timer = 0, strafe_sign = 1;
	float dead_time = 0;
	bool sees_player = false;
	godot::Vector3 move_dir;
	float move_speed = 0;
	Rng rng;

	EnemyKind kind = EnemyKind::Robot;
	float scale = ROBOT_SCALE;
	// Guards hold their ground: they patrol, fight and hide within guard_radius of
	// their post and never chase the player across the valley, so the player has to
	// go to them. The other squads hunt as before.
	bool guard = false;
	int gun_type = 0;         // the Gun it drops: robots the carbine, soldiers any kind
	float since_fired = 99;   // seconds since it last shot at the player (auto-aim goes for it)
	godot::Vector3 post;
	float guard_radius = 25.0f;
	// Tactics while alert (see Tactic).
	Tactic tactic = Tactic::Advance;
	float tactic_timer = 0;
	float suppressed = 0;         // seconds left diving for cover after shots landed close
	bool flanker = false;         // swings round to the side instead of bounding forward
	float side = 1;
	godot::Vector3 move_target;
	bool has_move_target = false;
	float move_budget = 0;        // seconds left to reach move_target before giving up
	bool face_move = false;       // face where it runs (else keep the gun on the player)
	bool hunkered = false;        // crouched in cover
	bool hiding = false;          // ordered into cover after a squad mate was shot
	bool commander = false;       // a mission target: gold crest, tougher
	bool boss = false;            // the Warlord: giant, armoured, fires rockets
	void make_commander();
	void make_boss(float size, float hp);
	godot::Vector3 hide_from;     // where that shot came from (eye height)

protected:
	static void _bind_methods() {}

private:
	void apply_mood();
	std::vector<godot::Node3D *> gun_parts_;
	godot::CollisionShape3D *shape_ = nullptr;
	bool crouched_ = false;       // the hitbox is lowered while it crouches
	void set_crouched(bool c);
	godot::Node3D *visual_ = nullptr;
	godot::Node3D *beacon_ = nullptr;
	godot::AnimationPlayer *anim_ = nullptr; // null when the model files are missing
	godot::StringName anim_name_;
	std::vector<godot::GeometryInstance3D *> glow_parts_;  // eyes, visor, chest core
	RobotState shown_mood_ = RobotState::Dead;
	float walk_phase_ = 0;
};

class Civilian : public godot::CharacterBody3D {
	GDCLASS(Civilian, godot::CharacterBody3D)

public:
	void setup(int home, const godot::Vector3 &spawn, uint64_t seed, CivKind kind = CivKind::Adult);
	void kill();
	bool is_dog() const { return kind == CivKind::Dog; }
	bool is_child() const { return kind == CivKind::Child; }
	bool alive() const { return state != CivilianState::Dead; }
	void animate(float delta, float speed);

	CivilianState state = CivilianState::Wander;
	Tier tier = Tier::Far;
	int home = 0;
	godot::Vector3 target;
	float think_timer = 0, panic_timer = 0, dead_time = 0;
	godot::Vector3 move_dir;
	float move_speed = 0;
	bool talker = false;
	// Villagers live by a house (home >= 0); families out in the valley have an
	// anchor spot instead and run from danger, then crouch where they are.
	godot::Vector3 anchor;
	godot::Vector3 threat;
	CivKind kind = CivKind::Adult;
	float scale = 1.0f;           // children are 0.55-0.72
	Rng rng;

protected:
	static void _bind_methods() {}

private:
	godot::Node3D *visual_ = nullptr;
	godot::AnimationPlayer *anim_ = nullptr;
	godot::StringName anim_name_;
	float walk_phase_ = 0, time_ = 0;
	void build_dog();
	void animate_dog(float delta, float speed);
	std::vector<godot::Node3D *> dog_legs_;   // hip pivots: front left, front right, back left, back right
	godot::Node3D *dog_tail_ = nullptr, *dog_head_ = nullptr;
};

void actors_clear_cache();
// The soldiers' plate carrier and pouch belt, hung on a body's skeleton, all in
// `cloth` (the sniper wears them in snow white).
void attach_vest(godot::Skeleton3D *sk, const godot::Ref<godot::Material> &cloth);

} // namespace zama
