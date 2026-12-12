// Runs every robot and civilian from one place, on a budget:
//  * Tiers by distance: near agents move every physics frame, mid every 2nd,
//    far every 4th; far agents that are not hunting do not move at all.
//  * Thinking (decisions + line-of-sight raycasts) is time-sliced: each agent
//    thinks at 10 / 3 / 1 Hz by tier, and raycasts per frame are capped.
//  * Squad radio: a robot that sees the player tells nearby robots.
// This is the main reason the native build holds frame rate on old CPUs.
#pragma once

#include "actors.h"
#include "common.h"
#include "quality.h"
#include "world.h"

#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace zama {

class World;
class Player;
class Effects;

struct AiStats {
	int robots_alive = 0, civilians_alive = 0;
	int near = 0, mid = 0, far = 0;       // robots per tier
	int thinks = 0, rays = 0;             // this frame
};

class AiDirector {
public:
	void spawn(godot::Node3D *parent, const World &world, const QualityPreset &q, uint64_t seed);
	void physics_step(float delta, Player &player, Effects &fx);
	// The player fired from `pos` (eye at `eye`, round heading along `dir`).
	void on_player_fired(const godot::Vector3 &pos, const godot::Vector3 &eye, const godot::Vector3 &dir);
	// A round hit `victim` (killed or not), fired by someone at `shooter_eye`: its squad
	// and anyone close by get behind cover that hides them from there.
	void on_robot_hit(Robot *victim, const godot::Vector3 &shooter_eye, bool killed);
	// Civilians within `radius` of `where` panic (tank shells).
	void scare(const godot::Vector3 &where, float radius) { scare_civilians(where, radius); }
	const AiStats &stats() const { return stats_; }
	const std::vector<Robot *> &robots() const { return robots_; }
	const std::vector<Civilian *> &civilians() const { return civilians_; }

private:
	void think_robot(Robot &r, Player &player, Effects &fx, float interval);
	void think_civilian(Civilian &c, Player &player, float interval);
	void move_body(godot::CharacterBody3D &body, const godot::Vector3 &dir, float speed, float dt, bool face_target, const godot::Vector3 &face);
	bool line_of_sight(const godot::Vector3 &from, const godot::Vector3 &to);
	bool blocked_ahead(godot::CharacterBody3D &body, const godot::Vector3 &dir);
	void radio(const Robot &caller, const godot::Vector3 &where);
	void suppress(Robot &r, const godot::Vector3 &shooter);
	void order_hide(Robot &r, const godot::Vector3 &shooter_eye, float seconds);
	void hide(Robot &r, const godot::Vector3 &threat, godot::Vector3 &dir, float &speed);
	void scare_civilians(const godot::Vector3 &where, float radius);
	bool find_cover(const Robot &r, const godot::Vector3 &threat, float radius, const godot::Vector3 *toward, godot::Vector3 &out);
	void set_move_target(Robot &r, const godot::Vector3 &t, float speed);
	void plan_tactic(Robot &r, const godot::Vector3 &known, const godot::Vector3 &threat_eye, float d, bool see, godot::Vector3 &dir, float &speed);
	godot::Vector3 wander_point(Rng &rng, const godot::Vector3 &around, float radius) const;

	const World *world_ = nullptr;
	godot::Node3D *parent_ = nullptr;
	std::vector<Robot *> robots_;
	std::vector<Civilian *> civilians_;
	std::vector<Cover> covers_;   // scratch for find_cover
	QualityPreset q_{};
	AiStats stats_;
	int rays_left_ = 0;
	uint64_t frame_ = 0;
};

} // namespace zama
