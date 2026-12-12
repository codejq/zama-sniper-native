#include "ai_director.h"
#include "audio.h"

#include "effects.h"
#include "player.h"
#include "world.h"

#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

namespace {
constexpr float NEAR_DIST = 70.0f, MID_DIST = 180.0f;
// Robot rules from the browser game (world/src/enemies/sentry.ts).
constexpr float SIGHT = 95.0f;                       // metres
constexpr float FOV_HALF = 3.14159265f * 0.31f;      // field of view 0.62 pi (alert: all round)
constexpr float HEARING = 75.0f, RADIO = 60.0f;
constexpr float PATROL_SPEED = 1.35f * 1.3f, HUNT_SPEED = 3.2f * 1.3f; // scaled for the 1.8x robots' stride
constexpr float EFFECTIVE_RANGE = 10.0f;             // robot rifles only hurt this close
constexpr float STANDOFF = 6.5f;                     // how close an alert robot comes before it stops
constexpr float ALERT_MEMORY = 7.0f;
constexpr float COVER_RADIUS = 16.0f;                // how far an enemy looks for its next cover
constexpr float SUPPRESS_MISS = 4.0f;                // a round this close makes an enemy dive for cover
constexpr float SUPPRESS_TIME = 2.5f;
constexpr float HIDE_RADIUS = 24.0f;                 // how far an enemy runs to get out of the shooter's sight

// Per kind: walk, run, seconds between shots, damage per hit (sentry.ts SENTRY_KINDS).
struct KindSpec { float patrol, hunt, fire_interval, damage; };
const KindSpec &spec(const Robot &r) {
	static const KindSpec robot{ PATROL_SPEED, HUNT_SPEED, 1.2f, 12.0f };
	static const KindSpec soldier{ 1.6f, 3.2f * 1.6f, 0.85f, 10.0f };
	return r.is_soldier() ? soldier : robot;
}

int tier_every(Tier t) { return t == Tier::Near ? 1 : (t == Tier::Mid ? 2 : 4); }
float tier_think(Tier t) { return t == Tier::Near ? 0.1f : (t == Tier::Mid ? 0.3f : 1.0f); }
Tier tier_for(float d) { return d < NEAR_DIST ? Tier::Near : (d < MID_DIST ? Tier::Mid : Tier::Far); }

Vector3 flat_dir(const Vector3 &from, const Vector3 &to) {
	Vector3 d(to.x - from.x, 0, to.z - from.z);
	float l = d.length();
	return l > 0.001f ? d / l : Vector3();
}
} // namespace

void AiDirector::spawn(Node3D *parent, const World &world, const QualityPreset &q, uint64_t seed) {
	world_ = &world;
	parent_ = parent;
	q_ = q;
	Rng rng(seed ^ 0xB07ull);

	Node3D *robots_root = memnew(Node3D);
	robots_root->set_name("Robots");
	parent->add_child(robots_root);
	Node3D *civ_root = memnew(Node3D);
	civ_root->set_name("Civilians");
	parent->add_child(civ_root);

	// Robots in squads of five, away from the player start and the village.
	const Vector3 start = world.player_start();
	int squad = 0;
	bool squad_guard = false;
	godot::Vector3 squad_post;
	auto place = [&](const Vector3 &p, EnemyKind kind) {
		Robot *r = memnew(Robot);
		r->set_name(vformat("%s_%d", kind == EnemyKind::Soldier ? "Soldier" : "Robot", int(robots_.size())));
		r->setup(squad, p, rng.next(), kind);
		robots_root->add_child(r);
		r->set_global_position(p + Vector3(0, 0.3f, 0));
		r->set_rotation(Vector3(0, rng.range(0.0f, 6.28f), 0));
		r->guard = squad_guard;
		// Soldiers carry any of the four guns (carbine, SMG, shotgun, DMR); robots the carbine.
		r->gun_type = kind == EnemyKind::Soldier ? std::min(3, int(rng.range(0.0f, 4.0f))) : 0;
		r->post = squad_post;
		robots_.push_back(r);
	};
	auto squad_center = [&]() {
		Vector3 center;
		for (int tries = 0; tries < 50; tries++) {
			center = world.random_land_point(rng, start, 120.0f);
			if (flat_dist(center, world.village_center()) > 45.0f) break;
		}
		return center;
	};
	int robots = 0;
	while (robots < q.robots) {
		Vector3 center = squad_center();
		// Two squads in three guard their area; the rest roam and hunt.
		squad_guard = rng.chance(0.67f);
		squad_post = center;
		for (int k = 0; k < 5 && robots < q.robots; k++, robots++) {
			Vector3 p = world.ground(center.x + rng.range(-10.0f, 10.0f), center.z + rng.range(-10.0f, 10.0f));
			if (world.is_water(p.x, p.z)) p = center;
			place(p, EnemyKind::Robot);
		}
		squad++;
	}
	// Human soldiers in squads of two or three, walking the same beat.
	int soldiers = q.soldiers >= 0 ? q.soldiers : std::max(6, q.robots * 3 / 8);
	for (int placed = 0; placed < soldiers; squad++) {
		Vector3 center = squad_center();
		squad_guard = rng.chance(0.67f);
		squad_post = center;
		int size = std::min(soldiers - placed, 2 + int(rng.chance(0.5f)));
		for (int k = 0; k < size; k++, placed++) {
			Vector3 p = world.ground(center.x + (k % 2 ? -1.6f : 1.6f) * float((k + 1) / 2), center.z + k * 1.2f);
			if (world.is_water(p.x, p.z)) p = center;
			place(p, EnemyKind::Soldier);
		}
	}

	// Civilians live in households: one or two grown-ups, often children, and half
	// the time a dog. About half the households are in the village houses; the rest
	// are families out in the valley (one in sight of the start), as in the browser
	// game. q.civilians counts people; dogs come on top.
	const auto &houses = world.houses();
	auto add_civilian = [&](int home, const Vector3 &anchor, CivKind kind) {
		Vector3 p = wander_point(rng, anchor, kind == CivKind::Adult ? 6.0f : 4.0f);
		Civilian *c = memnew(Civilian);
		c->set_name(vformat("%s_%d", kind == CivKind::Dog ? "Dog" : (kind == CivKind::Child ? "Child" : "Civilian"), int(civilians_.size())));
		c->setup(home, p, rng.next(), kind);
		c->anchor = anchor;
		civ_root->add_child(c);
		c->set_global_position(p + Vector3(0, 0.3f, 0));
		civilians_.push_back(c);
	};
	int people = 0, household = 0;
	while (people < q.civilians) {
		int home = -1;
		Vector3 anchor;
		bool village = !houses.empty() && (household % 2 == 1) && household / 2 < int(houses.size());
		if (village) {
			home = (household / 2) % int(houses.size());
			anchor = houses[home].door;
		} else if (household == 0) {
			// In view from the start: the player looks north (-Z) into the valley.
			anchor = start + Vector3(rng.range(-10.0f, 10.0f), 0, -rng.range(40.0f, 55.0f));
			if (world.is_water(anchor.x, anchor.z)) anchor = start + Vector3(0, 0, -60.0f);
			anchor = world.ground(anchor.x, anchor.z);
		} else {
			anchor = world.random_land_point(rng, start, 90.0f);
		}
		int adults = 1 + int(rng.chance(0.65f));
		int children = household == 0 ? 2 : int(rng.range(0.0f, 2.99f));
		for (int k = 0; k < adults && people < q.civilians; k++, people++) add_civilian(home, anchor, CivKind::Adult);
		for (int k = 0; k < children && people < q.civilians; k++, people++) add_civilian(home, anchor, CivKind::Child);
		if (household == 0 || rng.chance(0.5f)) add_civilian(home, anchor, CivKind::Dog);
		household++;
	}
}

Vector3 AiDirector::wander_point(Rng &rng, const Vector3 &around, float radius) const {
	for (int tries = 0; tries < 12; tries++) {
		float a = rng.range(0.0f, 6.2831853f), r = radius * std::sqrt(rng.unit());
		float x = around.x + std::cos(a) * r, z = around.z + std::sin(a) * r;
		if (world_->in_bounds(x, z, 30.0f) && !world_->is_water(x, z)) return world_->ground(x, z);
	}
	return around;
}

bool AiDirector::line_of_sight(const Vector3 &from, const Vector3 &to) {
	rays_left_--;
	stats_.rays++;
	PhysicsDirectSpaceState3D *space = parent_->get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from, to, LAYER_WORLD);
	return space->intersect_ray(q).is_empty();
}

bool AiDirector::blocked_ahead(CharacterBody3D &body, const Vector3 &dir) {
	rays_left_--;
	stats_.rays++;
	Vector3 from = body.get_global_position() + Vector3(0, 0.7f, 0);
	PhysicsDirectSpaceState3D *space = parent_->get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from, from + dir * 2.4f, LAYER_WORLD);
	Dictionary hit = space->intersect_ray(q);
	if (hit.is_empty()) return false;
	Vector3 n = hit["normal"];
	return n.y < 0.6f; // a wall or trunk, not a slope
}

void AiDirector::radio(const Robot &caller, const Vector3 &where) {
	Vector3 cp = caller.get_global_position();
	for (Robot *r : robots_) {
		if (r == &caller || !r->alive() || r->state == RobotState::Engage) continue;
		if (flat_dist(r->get_global_position(), cp) > RADIO) continue;
		r->awareness = std::max(r->awareness, 0.6f);
		r->last_known = where + Vector3(r->rng.range(-4.0f, 4.0f), 0, r->rng.range(-4.0f, 4.0f));
		r->has_last_known = true;
		r->search_timer = 18.0f;
		r->set_state(RobotState::Search);
	}
}

void AiDirector::suppress(Robot &r, const Vector3 &shooter) {
	order_hide(r, shooter + Vector3(0, 1.6f, 0), SUPPRESS_TIME + r.rng.unit() * 1.5f);
}

// Get out of the shooter's sight and stay down for `seconds`. Each enemy gets its
// own time, so a squad does not pop back up all at once.
void AiDirector::order_hide(Robot &r, const Vector3 &shooter_eye, float seconds) {
	if (!r.alive()) return;
	const Vector3 here = r.get_global_position();
	// Already tucked in behind cover from this direction: just stay down longer.
	bool same_threat = r.hiding && flat_dist(r.hide_from, shooter_eye) < 10.0f;
	r.suppressed = std::max(r.suppressed, seconds);
	r.hide_from = shooter_eye;
	r.hiding = true;
	// They know roughly where the shot came from.
	float err = flat_dist(here, shooter_eye) * 0.08f;
	r.last_known = Vector3(shooter_eye.x + r.rng.range(-err, err), shooter_eye.y - 1.6f, shooter_eye.z + r.rng.range(-err, err));
	r.has_last_known = true;
	r.awareness = std::max(r.awareness, 0.8f);
	if (!(same_threat && r.tactic == Tactic::Cover)) {
		r.has_move_target = false;
		r.tactic = Tactic::Advance; // forces a fresh cover search
	}
	if (r.state == RobotState::Patrol || r.state == RobotState::Suspicious) {
		r.search_timer = 20.0f;
		r.set_state(RobotState::Search);
	}
}

// One think of hiding: run (sprinting) to cover that hides it from `threat`, then
// crouch there facing the threat. With nothing to hide behind it dashes sideways out
// of the line of fire and gets low.
void AiDirector::hide(Robot &r, const Vector3 &threat, Vector3 &dir, float &speed) {
	const Vector3 here = r.get_global_position();
	const float run = spec(r).hunt * 1.25f;
	if (r.tactic != Tactic::Cover || !r.has_move_target) {
		r.tactic = Tactic::Cover;
		Vector3 spot;
		if (find_cover(r, threat, HIDE_RADIUS, nullptr, spot)) {
			set_move_target(r, spot, run);
		} else {
			Vector3 away = flat_dir(threat, here);
			Vector3 side(-away.z, 0, away.x);
			Vector3 to = here + side * r.side * 5.0f + away * 2.0f;
			set_move_target(r, world_->ground(to.x, to.z), run);
		}
	}
	r.target = Vector3(threat.x, here.y, threat.z);
	bool arrived = flat_dist(r.move_target, here) < 0.9f || r.move_budget <= 0;
	if (arrived) {
		r.hunkered = true;
		r.face_move = false;
		return;
	}
	dir = flat_dir(here, r.move_target);
	speed = run;
	r.face_move = true;
}

void AiDirector::on_player_fired(const Vector3 &pos, const Vector3 &eye, const Vector3 &dir) {
	for (Robot *r : robots_) {
		if (!r->alive()) continue;
		// A round passing close by sends the enemy diving for cover.
		Vector3 to = r->chest() - eye;
		float along = to.dot(dir);
		if (along > 0 && along < 400.0f && (to - dir * along).length() < SUPPRESS_MISS * (r->is_soldier() ? 1.0f : 1.3f)) suppress(*r, pos);
		if (r->state == RobotState::Engage) continue;
		float d = flat_dist(r->get_global_position(), pos);
		if (d > HEARING) continue;
		// Sound gives a rough direction, not an exact position.
		float err = d * 0.18f;
		r->awareness = std::max(r->awareness, 0.5f + (1.0f - d / HEARING) * 0.3f);
		r->last_known = pos + Vector3(r->rng.range(-err, err), 0, r->rng.range(-err, err));
		r->has_last_known = true;
		r->search_timer = std::max(r->search_timer, 14.0f);
		r->set_state(RobotState::Search);
	}
	scare_civilians(pos, 45.0f);
}

void AiDirector::on_robot_hit(Robot *victim, const Vector3 &shooter_eye, bool killed) {
	Vector3 p = victim->get_global_position();
	// The whole squad (they talk on the radio) and anyone close enough to see it happen
	// get behind something. Soldiers stay down longer than robots.
	for (Robot *r : robots_) {
		if (!r->alive()) continue;
		float d = flat_dist(r->get_global_position(), p);
		bool mate = r->squad == victim->squad && d < 90.0f;
		if (!mate && d > 30.0f) continue;
		float base = r->is_soldier() ? 5.0f : 3.5f;
		order_hide(*r, shooter_eye, base + r->rng.unit() * 4.0f);
	}
	if (killed) scare_civilians(p, 45.0f);
}

void AiDirector::scare_civilians(const Vector3 &where, float radius) {
	for (Civilian *c : civilians_) {
		if (!c->alive() || flat_dist(c->get_global_position(), where) > radius) continue;
		if (c->state == CivilianState::Wander) {
			c->state = CivilianState::Flee;
			// Some cry out; dogs bark.
			if (c->is_dog()) sound().bark(c->get_global_position());
			else if (c->rng.chance(0.35f)) sound().scream(c->get_global_position() + Vector3(0, 1.5f, 0));
		}
		c->threat = where;
		c->panic_timer = 30.0f;
	}
}

void AiDirector::move_body(CharacterBody3D &body, const Vector3 &dir, float speed, float dt, bool face_target, const Vector3 &face) {
	Vector3 v = body.get_velocity();
	v.x = dir.x * speed;
	v.z = dir.z * speed;
	v.y = body.is_on_floor() ? -0.5f : v.y - GRAVITY * dt;
	// move_and_slide integrates one physics tick; when this body is only updated
	// every k-th tick, scale the velocity so it still covers the right distance.
	float k = std::max(1.0f, dt / float(body.get_physics_process_delta_time()));
	body.set_velocity(v * k);
	body.move_and_slide();
	body.set_velocity(body.get_velocity() / k);

	Vector3 look = face_target ? flat_dir(body.get_global_position(), face) : dir;
	if (look.length_squared() > 0.01f) {
		float target_yaw = std::atan2(-look.x, -look.z);
		Vector3 rot = body.get_rotation();
		float diff = std::remainder(target_yaw - rot.y, 6.2831853f);
		rot.y += diff * std::min(1.0f, dt * 8.0f);
		body.set_rotation(rot);
	}
}

// A spot behind a trunk or house that hides the enemy from `threat`. With `toward`
// set it only accepts cover that gets it at least 3 m closer to that point, but not
// inside the standoff distance (for bounding forward). sentry.ts findCover.
bool AiDirector::find_cover(const Robot &r, const Vector3 &threat, float radius, const Vector3 *toward, Vector3 &out) {
	const Vector3 here = r.get_global_position();
	covers_.clear();
	world_->covers_near(here, radius + 4.5f, covers_);
	float current_gap = toward ? flat_dist(*toward, here) : 0.0f;
	struct Candidate { Vector3 spot; float score; };
	std::vector<Candidate> found;
	for (const Cover &c : covers_) {
		Vector3 away = flat_dir(threat, c.pos);
		if (away == Vector3()) continue;
		Vector3 spot = c.pos + away * (c.radius + r.body_radius() + 0.35f);
		float travel = flat_dist(spot, here);
		if (travel > radius) continue;
		float gap = 0;
		if (toward) {
			gap = flat_dist(*toward, spot);
			if (gap > current_gap - 3.0f || gap < STANDOFF) continue;
		}
		if (!world_->in_bounds(spot.x, spot.z, 20.0f) || world_->is_water(spot.x, spot.z)) continue;
		// A thin trunk barely hides a body: prefer houses, rocks and big trees.
		float thin = c.radius < r.body_radius() * 1.3f ? 8.0f : 0.0f;
		found.push_back({ spot, travel + gap * 0.6f + thin });
	}
	std::sort(found.begin(), found.end(), [](const Candidate &a, const Candidate &b) { return a.score < b.score; });
	// Check the best few really are out of sight. Hiding is checked at crouching head
	// height and always gets its rays; bounding forward checks while the budget lasts.
	const bool hiding = toward == nullptr;
	const float h = (hiding ? 1.0f : 1.1f) * r.scale;
	for (size_t i = 0; i < found.size() && i < (hiding ? 5u : 3u); i++) {
		Vector3 g = world_->ground(found[i].spot.x, found[i].spot.z);
		if ((!hiding && rays_left_ <= 0) || !line_of_sight(threat, g + Vector3(0, h, 0))) {
			out = g;
			return true;
		}
	}
	if (!hiding) return false;
	// No trunk, rock or house: a fold in the ground or the far side of a rise will do.
	Vector3 away = flat_dir(threat, here);
	int rays = 0;
	for (float dist : { 5.0f, 9.0f, 14.0f, 19.0f }) {
		for (float ang : { 0.0f, 0.7f, -0.7f, 1.4f, -1.4f }) {
			if (++rays > 12) return false;
			Vector3 p = here + away.rotated(Vector3(0, 1, 0), ang) * dist;
			if (!world_->in_bounds(p.x, p.z, 20.0f) || world_->is_water(p.x, p.z)) continue;
			Vector3 g = world_->ground(p.x, p.z);
			if (!line_of_sight(threat, g + Vector3(0, h, 0))) {
				out = g;
				return true;
			}
		}
	}
	return false;
}

void AiDirector::set_move_target(Robot &r, const Vector3 &t, float speed) {
	r.move_target = t;
	r.has_move_target = true;
	r.move_budget = flat_dist(t, r.get_global_position()) / std::max(0.5f, speed) + 3.0f;
}

// How an alerted enemy moves this think (sentry.ts planTactic). Under fire it dives
// for cover; out of range, assault enemies bound from cover to cover towards the
// player while flankers swing round to the player's side; in range it fights where
// it is, sidestepping so it is harder to hit, and relocates every few seconds.
void AiDirector::plan_tactic(Robot &r, const Vector3 &known, const Vector3 &threat_eye, float d, bool see, Vector3 &dir, float &speed) {
	const Vector3 here = r.get_global_position();
	const KindSpec &k = spec(r);
	const bool arrived = r.has_move_target && (flat_dist(r.move_target, here) < 0.9f || r.move_budget <= 0);
	const Vector3 threat = see ? threat_eye : Vector3(known.x, threat_eye.y, known.z);
	auto go = [&](const Vector3 &to, float s, bool face_move) {
		r.face_move = face_move;
		if (flat_dist(to, here) < 0.3f) return;
		dir = flat_dir(here, to);
		speed = s;
	};
	auto hold = [&]() { r.hunkered = true; r.face_move = false; };

	if (r.suppressed > 0) {
		hide(r, r.hiding ? r.hide_from : threat, dir, speed);
		if (r.suppressed < 0.6f) r.tactic_timer = 1.0f + r.rng.unit() * 1.5f; // stay put a moment longer, then move on
		return;
	}

	if (d <= EFFECTIVE_RANGE && see) {
		if (r.tactic != Tactic::Engage || r.tactic_timer <= 0) {
			r.tactic = Tactic::Engage;
			r.tactic_timer = 1.6f + r.rng.unit() * 1.4f;
			r.side = -r.side;
			// Sidestep across the player's line of fire.
			Vector3 away = flat_dir(known, here);
			set_move_target(r, here + Vector3(-away.z, 0, away.x) * r.side * 2.5f, k.patrol);
		}
		if (d > STANDOFF + 1.5f) go(r.move_target + flat_dir(here, known) * 1.5f, k.patrol, false);
		else go(r.move_target, k.patrol * 0.8f, false);
		return;
	}

	// Out of range, or the player is out of sight: work closer.
	if (r.flanker && r.tactic != Tactic::Cover) {
		if (r.tactic != Tactic::Flank || !r.has_move_target) {
			// Swing round ~65 degrees to one side, just outside firing range...
			Vector3 away(here.x - known.x, 0, here.z - known.z);
			float len = std::max(0.001f, away.length());
			float radius = std::max(EFFECTIVE_RANGE - 1.0f, std::min(len * 0.45f, 14.0f));
			float angle = std::atan2(away.x, away.z) + 1.1f * r.side;
			r.tactic = Tactic::Flank;
			r.tactic_timer = 1.0f;
			set_move_target(r, known + Vector3(std::sin(angle), 0, std::cos(angle)) * radius, k.hunt);
		} else if (arrived || r.tactic_timer < 0) {
			// ...then close in from the side (tactic_timer < 0 marks this stage).
			r.tactic_timer = -1.0f;
			set_move_target(r, known, k.hunt);
		}
		go(r.move_target, k.hunt, true);
		return;
	}

	// Assault: bound from cover to cover, pausing in each.
	if (r.tactic == Tactic::Cover && r.has_move_target && !arrived) {
		go(r.move_target, k.hunt, true);
		return;
	}
	if (r.tactic == Tactic::Cover && r.tactic_timer > 0) {
		hold();
		return;
	}
	if (r.tactic == Tactic::Advance && r.tactic_timer > 0 && r.has_move_target) {
		go(known, k.hunt, true); // no cover last time: keep coming before looking again
		return;
	}
	Vector3 next;
	if (find_cover(r, threat, COVER_RADIUS, &known, next)) {
		r.tactic = Tactic::Cover;
		set_move_target(r, next, k.hunt);
		r.tactic_timer = 1.2f + r.rng.unit() * 1.4f;
		go(next, k.hunt, true);
		return;
	}
	r.tactic = Tactic::Advance;
	r.tactic_timer = 1.5f;
	set_move_target(r, known, k.hunt);
	go(known, k.hunt, true);
}

void AiDirector::think_robot(Robot &r, Player &player, Effects &fx, float interval) {
	const Vector3 pos = r.get_global_position();
	const Vector3 pp = player.get_global_position();
	const float d = flat_dist(pos, pp);
	const KindSpec &k = spec(r);
	r.fire_timer -= interval;
	r.since_fired += interval;
	r.avoid_timer -= interval;
	r.strafe_timer -= interval;
	r.suppressed = std::max(0.0f, r.suppressed - interval);
	if (r.suppressed <= 0) r.hiding = false;
	r.move_budget -= interval;
	if (r.tactic_timer >= 0) r.tactic_timer = std::max(0.0f, r.tactic_timer - interval);
	r.hunkered = false;
	r.face_move = false;
	const bool alert = r.state == RobotState::Engage;

	// ---- Perception: awareness builds while the player is in view ----
	bool see = false;
	if (!player.is_dead() && d < SIGHT && rays_left_ > 0) {
		Vector3 fwd = -r.get_global_transform().basis.get_column(2);
		float facing = std::acos(std::clamp(fwd.dot(flat_dir(pos, pp)), -1.0f, 1.0f));
		if (alert || facing < FOV_HALF) see = line_of_sight(r.eye(), player.chest_position());
	}
	r.sees_player = see;
	r.since_seen = see ? 0.0f : r.since_seen + interval;
	if (see) {
		float stance = player.stance() == Stance::Stand ? 1.0f : (player.stance() == Stance::Crouch ? 0.55f : 0.22f);
		float motion = player.is_sprinting() ? 1.35f : (player.is_moving() ? 1.0f : 0.5f);
		float range = std::pow(std::max(0.0f, 1.0f - d / SIGHT), 1.25f);
		r.awareness = std::min(1.2f, r.awareness + stance * motion * range * (alert ? 4.0f : 1.7f) * interval);
		if (r.awareness > 0.3f) {
			r.last_known = pp;
			r.has_last_known = true;
		}
	} else {
		r.awareness = std::max(0.0f, r.awareness - (alert ? 0.08f : 0.18f) * interval);
	}

	// ---- Mood ----
	if (r.awareness >= 1.0f) {
		if (!alert) {
			if (!r.is_soldier()) sound().robot_alert(r.eye());
			radio(r, pp);
			r.tactic = Tactic::Advance;
			r.tactic_timer = 0;
			r.has_move_target = false;
		}
		r.set_state(RobotState::Engage);
	} else if (alert && r.since_seen > ALERT_MEMORY) {
		r.search_timer = 14.0f;
		r.set_state(RobotState::Search);
	} else if (r.state == RobotState::Patrol && r.awareness > 0.35f) {
		r.set_state(RobotState::Suspicious);
	} else if (r.state == RobotState::Suspicious && r.awareness < 0.1f) {
		r.set_state(RobotState::Patrol);
	}

	// ---- Act ----
	// r.target: the patrol point while walking; what to look at while standing still.
	Vector3 dir;
	float speed = 0;
	switch (r.state) {
		case RobotState::Patrol: {
			if (r.guard) {
				if (flat_dist(pos, r.target) < 2.0f || flat_dist(r.target, r.post) > r.guard_radius) r.target = wander_point(r.rng, r.post, r.guard_radius * 0.6f);
			} else if (flat_dist(pos, r.target) < 2.0f || flat_dist(r.target, r.spawn) > 40.0f) {
				r.target = wander_point(r.rng, r.spawn, 35.0f);
			}
			dir = flat_dir(pos, r.target);
			speed = k.patrol;
		} break;
		case RobotState::Suspicious:
			// Stop and stare towards the disturbance.
			r.target = r.has_last_known ? r.last_known : pos;
			break;
		case RobotState::Engage: {
			Vector3 known = see ? pp : r.last_known;
			r.target = pp;
			if (see && d <= EFFECTIVE_RANGE && r.fire_timer <= 0 && r.suppressed <= 0) {
				r.fire_timer = k.fire_interval * (0.8f + r.rng.unit() * 0.5f);
				r.since_fired = 0;
				float stance = player.stance() == Stance::Stand ? 1.0f : (player.stance() == Stance::Crouch ? 0.7f : 0.4f);
				float motion = player.is_sprinting() ? 0.55f : (player.is_moving() ? 0.8f : 1.0f);
				float chance = std::clamp(0.85f * (1.0f - d / (EFFECTIVE_RANGE * 2.5f)) * stance * motion, 0.1f, 0.85f);
				bool hit = r.rng.chance(chance);
				Vector3 aim = player.chest_position();
				if (!hit) aim += Vector3(r.rng.range(-1.2f, 1.2f), r.rng.range(-0.3f, 1.2f), r.rng.range(-1.2f, 1.2f));
				fx.tracer(r.gun(), aim, true);
				sound().enemy_shot(r.gun());
				if (!hit && d < 40.0f) sound().bullet_snap();   // a near miss cracks past
				if (hit) player.damage(k.damage, pos);
			}
			plan_tactic(r, known, player.eye_position(), d, see, dir, speed);
		} break;
		case RobotState::Search: {
			r.search_timer -= interval;
			if (r.suppressed > 0 && r.has_last_known) {
				// Shot at, or a squad mate was: get out of the shooter's sight first.
				hide(r, r.hiding ? r.hide_from : r.last_known + Vector3(0, 1.6f, 0), dir, speed);
			} else if (r.has_last_known && flat_dist(pos, r.last_known) > 1.5f) {
				dir = flat_dir(pos, r.last_known);
				speed = k.hunt * 0.7f;
			} else {
				// Look around.
				r.target = pos + Vector3(std::sin(r.search_timer), 0, std::cos(r.search_timer)) * 5.0f;
			}
			if (r.search_timer <= 0) {
				r.awareness = 0;
				r.has_last_known = false;
				r.has_move_target = false;
				r.tactic = Tactic::Advance;
				if (r.guard) {
					r.target = r.post; // back to the post
				} else {
					r.spawn = pos; // patrol around here from now on
					r.target = pos;
				}
				r.set_state(RobotState::Patrol);
			}
		} break;
		case RobotState::Dead:
			break;
	}

	// ---- Guards stay on their ground: no step further out than guard_radius ----
	if (r.guard && speed > 0) {
		float from_post = flat_dist(pos, r.post);
		Vector3 next = pos + dir;
		if (flat_dist(next, r.post) > r.guard_radius && flat_dist(next, r.post) > from_post) {
			if (from_post > r.guard_radius + 4.0f) {
				dir = flat_dir(pos, r.post); // pushed out (cover dash, debug move): walk back
				speed = k.patrol;
				r.face_move = true;
			} else {
				speed = 0; // hold the edge and fight from here
				r.has_move_target = false;
				if (r.state == RobotState::Engage && !see) r.hunkered = true;
			}
		}
	}

	// ---- Obstacles (only worth a ray when the player can see it) ----
	if (speed > 0 && r.tier == Tier::Near && r.avoid_timer <= 0 && rays_left_ > 0 && blocked_ahead(r, dir)) {
		r.avoid_timer = 1.2f;
		r.avoid_sign = r.rng.chance(0.5f) ? 1.0f : -1.0f;
	}
	if (r.avoid_timer > 0 && speed > 0) dir = dir.rotated(Vector3(0, 1, 0), 1.1f * r.avoid_sign);

	r.move_dir = dir;
	r.move_speed = speed;
}

void AiDirector::think_civilian(Civilian &c, Player &player, float interval) {
	const auto &houses = world_->houses();
	const bool villager = c.home >= 0 && c.home < int(houses.size());
	const Vector3 pos = c.get_global_position();
	Vector3 dir;
	float speed = 0;
	switch (c.state) {
		case CivilianState::Wander: {
			Vector3 around = villager ? houses[c.home].door : c.anchor;
			if (flat_dist(pos, c.target) < 1.5f) {
				// Dogs potter about more and range further; children stay close by.
				float stay = c.is_dog() ? 0.15f : 0.3f;
				float range = (villager ? 16.0f : 9.0f) * (c.is_child() ? 0.6f : (c.is_dog() ? 1.2f : 1.0f));
				c.target = c.rng.chance(stay) ? pos : wander_point(c.rng, around, range);
			}
			if (flat_dist(pos, c.target) > 1.5f) {
				dir = flat_dir(pos, c.target);
				speed = c.is_dog() ? (c.rng.chance(0.3f) ? 3.2f : 1.4f) : (c.is_child() ? 1.0f : 1.2f);
			}
		} break;
		case CivilianState::Flee: {
			c.panic_timer -= interval;
			if (villager) {
				// Run indoors.
				const House &h = houses[c.home];
				bool outside = flat_dist(pos, h.inside) > 4.5f;
				Vector3 goal = outside && flat_dist(pos, h.door) > 1.5f ? h.door : h.inside;
				dir = flat_dir(pos, goal);
				speed = c.is_dog() ? 6.0f : (c.is_child() ? 3.6f : 4.5f);
				if (flat_dist(pos, h.inside) < 1.2f) c.state = CivilianState::Hide;
			} else {
				// Out in the open: run away from the danger, then crouch down.
				dir = flat_dir(c.threat, pos);
				if (dir == Vector3()) dir = Vector3(1, 0, 0);
				speed = c.is_dog() ? 6.0f : (c.is_child() ? 3.6f : 4.5f);
				if (c.panic_timer < 22.0f) c.state = CivilianState::Hide;
			}
			if (c.panic_timer <= 0) c.state = CivilianState::Wander;
		} break;
		case CivilianState::Hide:
			c.panic_timer -= interval;
			if (c.panic_timer <= 0) {
				c.state = CivilianState::Wander;
				c.target = villager ? houses[c.home].door : pos;
				if (!villager) c.anchor = pos; // settle down where they ended up
			}
			break;
		case CivilianState::Dead:
			break;
	}
	if (speed > 0 && c.tier == Tier::Near && rays_left_ > 0 && blocked_ahead(c, dir)) dir = dir.rotated(Vector3(0, 1, 0), 1.2f);
	c.move_dir = dir;
	c.move_speed = speed;
}

void AiDirector::physics_step(float delta, Player &player, Effects &fx) {
	frame_++;
	rays_left_ = q_.ai_rays_per_frame;
	stats_ = AiStats();
	const Vector3 pp = player.get_global_position();

	for (size_t i = 0; i < robots_.size(); i++) {
		Robot &r = *robots_[i];
		float d = flat_dist(r.get_global_position(), pp);
		r.tier = tier_for(d);
		int every = tier_every(r.tier);
		bool my_frame = ((frame_ + i) % every) == 0;
		float dt = delta * every;
		if (!r.alive()) {
			if (my_frame && r.dead_time < 3.0f) r.animate(dt, 0); // let the fall play out
			continue;
		}
		stats_.robots_alive++;
		(r.tier == Tier::Near ? stats_.near : r.tier == Tier::Mid ? stats_.mid : stats_.far)++;

		r.think_timer -= delta;
		if (r.think_timer <= 0 && rays_left_ > 0) {
			float interval = tier_think(r.tier);
			think_robot(r, player, fx, interval);
			r.think_timer = interval;
			stats_.thinks++;
		}
		if (!my_frame) continue;
		if (r.tier == Tier::Far && r.state == RobotState::Patrol) continue; // asleep until something happens
		bool stare = !r.face_move && (r.state == RobotState::Engage || r.move_speed <= 0);
		move_body(r, r.move_dir, r.move_speed, dt, stare, r.state == RobotState::Engage ? pp : r.target);
		r.animate(dt, r.move_speed);
	}

	for (size_t i = 0; i < civilians_.size(); i++) {
		Civilian &c = *civilians_[i];
		float d = flat_dist(c.get_global_position(), pp);
		c.tier = tier_for(d);
		int every = tier_every(c.tier);
		bool my_frame = ((frame_ + i) % every) == 0;
		float dt = delta * every;
		if (!c.alive()) {
			if (my_frame && c.dead_time < 3.0f) c.animate(dt, 0);
			continue;
		}
		stats_.civilians_alive++;
		c.think_timer -= delta;
		if (c.think_timer <= 0) {
			float interval = tier_think(c.tier) * 2.0f; // civilians think half as often
			think_civilian(c, player, interval);
			c.think_timer = interval;
			stats_.thinks++;
		}
		if (!my_frame) continue;
		if (c.tier == Tier::Far && c.state != CivilianState::Flee) continue;
		// Civilians don't collide with each other (cheaper physics), so keep them from
		// standing inside one another: ease apart anyone closer than 0.8 m.
		Vector3 cp = c.get_global_position(), push;
		for (size_t j = 0; j < civilians_.size(); j++) {
			if (j == i || !civilians_[j]->alive()) continue;
			Vector3 off = cp - civilians_[j]->get_global_position();
			off.y = 0;
			float l = off.length();
			if (l >= 0.8f) continue;
			push += l > 1e-3f ? off / l * (0.8f - l) : Vector3(std::cos(float(i)), 0, std::sin(float(i))) * 0.8f;
		}
		if (push.length_squared() > 0) c.set_global_position(cp + push * std::min(1.0f, dt * 4.0f));
		move_body(c, c.move_dir, c.move_speed, dt, false, pp);
		c.animate(dt, c.move_speed);
	}
}

} // namespace zama
