#include "tanks.h"
#include "audio.h"

#include "actors.h"
#include "ai_director.h"
#include "game.h"
#include "materials.h"
#include "player.h"
#include "world.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

// The browser game's TANK constants.
constexpr float HALF_WIDTH = 1.7f, HALF_LENGTH = 2.9f, HULL_HEIGHT = 1.5f, EYE_HEIGHT = 2.5f;
constexpr float HEALTH = 400.0f, SPEED = 3.4f, TURN_RATE = 0.55f, TURRET_RATE = 0.8f;
constexpr float SIGHT_RANGE = 85.0f, FIRE_RANGE = 35.0f, FIRE_INTERVAL = 4.2f, SHELL_SPEED = 140.0f;
constexpr float SPLASH_RADIUS = 3.5f, SPLASH_DAMAGE = 32.0f, HEARING_RANGE = 90.0f;
constexpr float PI = 3.14159265f;

float angle_diff(float a, float b) { return std::remainder(a - b, 2.0f * PI); }
Vector3 forward(float yaw) { return Vector3(std::sin(yaw), 0, std::cos(yaw)); }

Color hexc(uint32_t v) { return Color(((v >> 16) & 255) / 255.0f, ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f); }

MeshInstance3D *add_mesh(Node3D *parent, const Ref<Mesh> &mesh, const Ref<Material> &mat, const Vector3 &pos,
		const Vector3 &rot = Vector3(), const Vector3 &scale = Vector3(1, 1, 1), float vis_end = 0) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(mesh);
	mi->set_material_override(mat);
	mi->set_position(pos);
	mi->set_rotation(rot);
	mi->set_scale(scale);
	if (vis_end > 0) mi->set_visibility_range_end(vis_end);
	parent->add_child(mi);
	return mi;
}

Ref<BoxMesh> box(float w, float h, float d) {
	Ref<BoxMesh> b;
	b.instantiate();
	b->set_size(Vector3(w, h, d));
	return b;
}

Ref<CylinderMesh> cylinder(float top, float bottom, float height, int segments = 12) {
	Ref<CylinderMesh> c;
	c.instantiate();
	c->set_top_radius(top);
	c->set_bottom_radius(bottom);
	c->set_height(height);
	c->set_radial_segments(segments);
	c->set_rings(1);
	return c;
}

Ref<SphereMesh> sphere(float r, int segments = 10) {
	Ref<SphereMesh> s;
	s.instantiate();
	s->set_radius(r);
	s->set_height(r * 2);
	s->set_radial_segments(segments);
	s->set_rings(segments / 2 + 1);
	return s;
}

std::vector<Vector3> densify(const std::vector<Vector3> &points, float spacing) {
	std::vector<Vector3> out;
	for (size_t i = 0; i + 1 < points.size(); i++) {
		const Vector3 &a = points[i], &b = points[i + 1];
		int steps = std::max(1, int(std::ceil(flat_dist(a, b) / spacing)));
		for (int s = 0; s < steps; s++) out.push_back(a.lerp(b, float(s) / steps));
	}
	if (!points.empty()) out.push_back(points.back());
	return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Routes: a ring round the village, then loops and out-and-back runs across open
// country away from the start, each clear of houses, trees and water for the
// whole width of a tank (placement.ts).

std::vector<std::vector<Vector3>> Tanks::plan_routes(int count, Rng &rng) const {
	const World &w = *world_;
	std::vector<Cover> covers;
	auto flat = [&](float x, float z) {
		float dx = w.height_at(x + 2, z) - w.height_at(x - 2, z);
		float dz = w.height_at(x, z + 2) - w.height_at(x, z - 2);
		return std::sqrt(dx * dx + dz * dz) / 4.0f < 0.35f;
	};
	auto clear = [&](float x, float z) {
		if (!w.in_bounds(x, z, 20.0f) || w.height_at(x, z) < WATER_LEVEL + 0.8f || !flat(x, z)) return false;
		covers.clear();
		Vector3 p(x, 0, z);
		w.covers_near(p, 8.0f, covers);
		for (const Cover &c : covers) {
			if (flat_dist(c.pos, p) < c.radius + 2.6f) return false;
		}
		return true;
	};
	auto run_clear = [&](const Vector3 &a, const Vector3 &b) {
		int steps = std::max(1, int(std::ceil(flat_dist(a, b) / 3.0f)));
		for (int s = 0; s <= steps; s++) {
			Vector3 p = a.lerp(b, float(s) / steps);
			if (!clear(p.x, p.z)) return false;
		}
		return true;
	};

	std::vector<std::vector<Vector3>> routes;
	// The ring: wide enough to pass outside every house in the village.
	Vector3 village = w.village_center();
	float radius = 40.0f;
	for (const House &h : w.houses()) radius = std::max(radius, flat_dist(h.center, village) + 4.2f + 8.0f);
	std::vector<Vector3> ring;
	for (int step = 0; step < 20; step++) {
		float a = step / 20.0f * 2.0f * PI;
		for (float reach : { radius, radius - 8.0f, radius + 8.0f, radius + 16.0f }) {
			Vector3 p = village + Vector3(std::cos(a), 0, std::sin(a)) * reach;
			if (clear(p.x, p.z)) { ring.push_back(p); break; }
		}
	}
	if (ring.size() >= 8) {
		ring.push_back(ring.front());
		routes.push_back(densify(ring, 8.0f));
	}

	const float half = WORLD_SIZE * 0.5f * 0.78f;
	const Vector3 start = w.player_start();
	for (int attempt = 0; attempt < 160 && int(routes.size()) < count + 2; attempt++) {
		Vector3 c(rng.range(-half * 0.8f, half * 0.8f), 0, rng.range(-half * 0.8f, half * 0.8f));
		if (flat_dist(c, start) < 90.0f || flat_dist(c, village) < radius + 10.0f) continue;
		float r = rng.range(16.0f, 34.0f);
		float a0 = rng.range(0.0f, 2.0f * PI);
		std::vector<Vector3> corners;
		for (int i = 0; i < 8; i++) {
			float a = a0 + i / 8.0f * 2.0f * PI;
			for (float s : { 1.0f, 0.8f, 1.2f, 0.6f, 1.4f, 0.45f }) {
				Vector3 p = c + Vector3(std::cos(a), 0, std::sin(a)) * r * s;
				if (clear(p.x, p.z) && (corners.empty() || run_clear(corners.back(), p))) { corners.push_back(p); break; }
			}
		}
		if (corners.size() < 5 || !run_clear(corners.back(), corners.front())) continue;
		corners.push_back(corners.front());
		routes.push_back(densify(corners, 8.0f));
	}
	// Dense forest leaves little room for loops: straight runs across clearings fill the gaps.
	for (int attempt = 0; attempt < 240 && int(routes.size()) < count + 1; attempt++) {
		Vector3 a(rng.range(-half * 0.85f, half * 0.85f), 0, rng.range(-half * 0.85f, half * 0.85f));
		if (flat_dist(a, start) < 90.0f || !clear(a.x, a.z)) continue;
		float ang = rng.range(0.0f, 2.0f * PI);
		for (float len : { 50.0f, 40.0f, 30.0f, 22.0f }) {
			Vector3 b = a + Vector3(std::cos(ang), 0, std::sin(ang)) * len;
			if (clear(b.x, b.z) && run_clear(a, b)) { routes.push_back(densify({ a, b }, 8.0f)); break; }
		}
	}
	for (auto &route : routes) {
		for (Vector3 &p : route) p.y = w.height_at(p.x, p.z);
	}
	return routes;
}

void Tanks::spawn(Node3D *parent, const World &world, int count, uint64_t seed) {
	world_ = &world;
	parent_ = parent;
	rng_ = Rng(seed * 2654435761ull + 0x7A4Bull);
	std::vector<std::vector<Vector3>> routes = plan_routes(count, rng_);
	if (routes.empty()) return;
	// The ring always gets a tank; the rest are shuffled so different loops are used each run.
	for (size_t i = routes.size() - 1; i > 1; i--) std::swap(routes[i], routes[1 + rng_.next() % i]);

	const Color paint = hexc(0x55603f);
	const Vector3 start = world.player_start();
	tanks_.reserve(count);
	for (int i = 0; i < count; i++) {
		// Not enough routes: the first ones take a second tank, starting on the far side.
		const std::vector<Vector3> &route = routes[i % routes.size()];
		if (route.size() < 2) continue;
		Tank t;
		t.route = route;
		int n = int(route.size());
		int first = i < int(routes.size()) ? rng_.range_i(0, n - 2) : (n / 2);
		for (int tries = 0; tries < 12 && flat_dist(route[first], start) < 80.0f; tries++) first = rng_.range_i(0, n - 2);
		t.pos = route[first];
		t.waypoint = first + 1;
		t.heading = std::atan2(route[first + 1].x - t.pos.x, route[first + 1].z - t.pos.z);
		t.turret_yaw = t.heading;
		t.health = HEALTH;
		t.fire_cooldown = 2.0f;
		tanks_.push_back(t);
		build(tanks_.back(), paint);
		place(tanks_.back());
	}

	// Shells and blasts come from small fixed pools.
	Ref<Material> shell_mat = Materials::glow(Color(1.0f, 0.75f, 0.4f), 6.0f);
	Ref<SphereMesh> shell_mesh = sphere(0.14f, 6);
	for (int i = 0; i < 8; i++) {
		MeshInstance3D *mi = add_mesh(parent, shell_mesh, shell_mat, Vector3());
		mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		mi->set_visible(false);
		shell_pool_.push_back(mi);
	}
	Ref<Material> fire_mat = Materials::glow(Color(1.0f, 0.55f, 0.2f), 4.0f);
	Ref<Material> smoke_mat = Materials::solid(Color(0.16f, 0.15f, 0.14f), 1.0f);
	Ref<SphereMesh> ball = sphere(1.0f, 12);
	blasts_.resize(6);
	for (Blast &b : blasts_) {
		b.fire = add_mesh(parent, ball, fire_mat, Vector3());
		b.smoke = add_mesh(parent, ball, smoke_mat, Vector3());
		for (MeshInstance3D *m : { b.fire, b.smoke }) {
			m->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			m->set_visible(false);
		}
	}
}

// A main battle tank (tank-mesh.ts): hull with a sloped glacis, tracks with road
// wheels, track guards and stowage boxes, a turret with a hatch and antenna, and a
// long gun with a muzzle brake. Built facing +Z.
void Tanks::build(Tank &t, const Color &paint) {
	Ref<Material> body = Materials::pbr("metal", 1.5f, paint * 1.6f, 0.75f, 0.3f);
	Ref<Material> dark = Materials::solid(paint * 0.6f, 0.8f);
	Ref<Material> track = Materials::solid(hexc(0x1c1c1c), 0.95f);
	Ref<Material> steel = Materials::metal(hexc(0x3a3c3e));

	AnimatableBody3D *b = memnew(AnimatableBody3D);
	b->set_name("Tank");
	b->set_sync_to_physics(false);
	b->set_collision_layer(LAYER_ROBOT);
	b->set_collision_mask(0);
	parent_->add_child(b);
	t.body = b;

	Ref<BoxShape3D> hull_box;
	hull_box.instantiate();
	hull_box->set_size(Vector3(HALF_WIDTH * 2, 1.3f, HALF_LENGTH * 2));
	CollisionShape3D *hull_shape = memnew(CollisionShape3D);
	hull_shape->set_shape(hull_box);
	hull_shape->set_position(Vector3(0, 0.85f, 0));
	b->add_child(hull_shape);
	Ref<BoxShape3D> turret_box;
	turret_box.instantiate();
	turret_box->set_size(Vector3(2.4f, 0.9f, 2.6f));
	t.turret_shape = memnew(CollisionShape3D);
	t.turret_shape->set_shape(turret_box);
	t.turret_shape->set_position(Vector3(0, HULL_HEIGHT + 0.45f, 0));
	b->add_child(t.turret_shape);

	const float w = HALF_WIDTH, l = HALF_LENGTH;
	t.paint.push_back(add_mesh(b, box(w * 2 - 0.9f, 0.7f, l * 2), body, Vector3(0, 0.95f, 0)));
	t.paint.push_back(add_mesh(b, box(w * 2 - 0.9f, 0.5f, 1.1f), body, Vector3(0, 1.15f, l - 0.2f), Vector3(0.6f, 0, 0)));
	Ref<CylinderMesh> wheel = cylinder(0.3f, 0.3f, 0.14f, 12);
	for (float side : { -1.0f, 1.0f }) {
		t.paint.push_back(add_mesh(b, box(0.55f, 0.12f, l * 2 + 0.3f), dark, Vector3(side * (w - 0.28f), 1.28f, 0)));
		add_mesh(b, box(0.5f, 0.75f, l * 2), track, Vector3(side * (w - 0.28f), 0.5f, 0));
		for (int i = 0; i < 6; i++) {
			Vector3 at(side * (w - 0.02f), 0.42f, -l + 0.5f + i * ((l * 2 - 1) / 5));
			t.wheels.push_back(add_mesh(b, wheel, steel, at, Vector3(0, 0, PI / 2), Vector3(1, 1, 1), 160.0f));
		}
		t.paint.push_back(add_mesh(b, box(0.4f, 0.3f, 1.2f), dark, Vector3(side * (w - 0.55f), 1.45f, -l + 1), Vector3(), Vector3(1, 1, 1), 160.0f));
	}

	t.turret = memnew(Node3D);
	t.turret->set_position(Vector3(0, HULL_HEIGHT, 0));
	b->add_child(t.turret);
	t.paint.push_back(add_mesh(t.turret, box(2.3f, 0.75f, 2.4f), body, Vector3(0, 0.38f, -0.1f)));
	t.paint.push_back(add_mesh(t.turret, box(2.0f, 0.6f, 0.6f), body, Vector3(0, 0.35f, 1.25f), Vector3(-0.35f, 0, 0)));
	t.paint.push_back(add_mesh(t.turret, box(0.7f, 0.18f, 0.7f), dark, Vector3(0.45f, 0.82f, -0.4f), Vector3(), Vector3(1, 1, 1), 160.0f));
	add_mesh(t.turret, cylinder(0.01f, 0.015f, 2.2f, 5), steel, Vector3(-0.8f, 1.8f, -1.0f), Vector3(), Vector3(1, 1, 1), 160.0f);

	t.barrel = memnew(Node3D);
	t.barrel->set_position(Vector3(0, 0.4f, 1.3f));
	t.turret->add_child(t.barrel);
	add_mesh(t.barrel, cylinder(0.1f, 0.13f, 3.6f), steel, Vector3(0, 0, 1.8f), Vector3(PI / 2, 0, 0));
	add_mesh(t.barrel, cylinder(0.16f, 0.16f, 0.35f), steel, Vector3(0, 0, 3.55f), Vector3(PI / 2, 0, 0));
	t.muzzle = add_mesh(t.barrel, sphere(0.5f, 8), Materials::glow(Color(1.0f, 0.75f, 0.45f), 6.0f), Vector3(0, 0, 4.1f), Vector3(), Vector3(1, 1, 2));
	t.muzzle->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	t.muzzle->set_visible(false);

	// Burning-wreck smoke, shown once destroyed.
	Ref<Material> smoke = Materials::solid(Color(0.13f, 0.13f, 0.13f), 1.0f);
	for (int i = 0; i < 6; i++) {
		MeshInstance3D *puff = add_mesh(b, sphere(0.6f + i * 0.15f, 8), smoke, Vector3(std::sin(i * 2.1f) * 0.4f, 2.2f + i * 0.9f, std::cos(i * 1.7f) * 0.4f));
		puff->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		puff->set_visible(false);
		t.puffs.push_back(puff);
	}
}

// Sets the body's transform: on the ground, heading along the hull, tilted to the slope.
void Tanks::place(Tank &t) {
	const World &w = *world_;
	Vector3 f = forward(t.heading), s(std::cos(t.heading), 0, -std::sin(t.heading));
	auto at = [&](const Vector3 &p) { return Vector3(p.x, w.height_at(p.x, p.z), p.z); };
	Vector3 front = at(t.pos + f * 2.4f), back = at(t.pos - f * 2.4f);
	Vector3 right = at(t.pos + s * 1.4f), left = at(t.pos - s * 1.4f);
	Vector3 z = (front - back).normalized();
	Vector3 x0 = (right - left).normalized();
	Vector3 y = z.cross(x0).normalized();
	Vector3 x = y.cross(z).normalized();
	t.pos.y = std::max(w.height_at(t.pos.x, t.pos.z), (front.y + back.y + left.y + right.y) * 0.25f) - 0.05f;
	t.body->set_global_transform(Transform3D(Basis(x, y, z), t.pos));
}

void Tanks::pose(Tank &t, float time) {
	float local = angle_diff(t.turret_yaw, t.heading);
	t.turret->set_rotation(Vector3(0, local, t.alive() ? 0.0f : std::min(0.25f, t.death_time * 0.5f)));
	t.turret_shape->set_rotation(Vector3(0, local, 0));
	for (MeshInstance3D *wheel : t.wheels) wheel->set_rotation(Vector3(t.odometer / 0.3f, 0, PI / 2));
	float kick = t.since_shot < 0.3f ? 1.0f - t.since_shot / 0.3f : 0.0f;
	t.barrel->set_position(Vector3(0, 0.4f, 1.3f - kick * 0.4f));
	t.muzzle->set_visible(t.since_shot < 0.12f);
	if (!t.alive()) {
		for (size_t i = 0; i < t.puffs.size(); i++) {
			MeshInstance3D *p = t.puffs[i];
			float rise = std::fmod(time * 0.8f + i * 0.9f, 5.4f);
			p->set_visible(true);
			p->set_position(Vector3(std::sin(i * 2.1f) * 0.4f + rise * 0.15f, 2.2f + rise, std::cos(i * 1.7f) * 0.4f));
			float sc = 0.8f + std::fmod(time * 0.3f + i * 0.2f, 1.2f);
			p->set_scale(Vector3(sc, sc, sc));
			p->set_transparency(0.35f + rise / 5.4f * 0.6f);
		}
	}
}

bool Tanks::clear_line(const Vector3 &from, const Vector3 &to, Vector3 *hit) const {
	PhysicsDirectSpaceState3D *space = parent_->get_world_3d()->get_direct_space_state();
	Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from, to, LAYER_WORLD);
	Dictionary r = space->intersect_ray(q);
	if (r.is_empty()) return true;
	if (hit) *hit = r["position"];
	return false;
}

// The gunner leads a little and misses by a few metres; the first solid thing on
// the way stops the shell.
bool Tanks::fire(Tank &t, Player &player, Shell &out) {
	Vector3 from = t.pos + forward(t.turret_yaw) * 3.6f + Vector3(0, EYE_HEIGHT - 0.15f, 0);
	float scatter = player.is_moving() ? 3.2f : 1.8f;
	Vector3 aim = player.get_global_position() + Vector3(rng_.range(-0.5f, 0.5f) * scatter, 0.3f, rng_.range(-0.5f, 0.5f) * scatter);
	Vector3 to = aim;
	clear_line(from, aim, &to);
	out.from = from;
	out.to = to;
	sound().cannon(from);
	out.flight = from.distance_to(to) / SHELL_SPEED;
	out.age = 0;
	return true;
}

void Tanks::explode(const Vector3 &at, float size) {
	sound().explosion(at);
	for (Blast &b : blasts_) {
		if (b.active) continue;
		b.active = true;
		b.age = 0;
		b.size = size;
		b.fire->set_global_position(at);
		b.smoke->set_global_position(at);
		b.fire->set_visible(true);
		b.smoke->set_visible(true);
		return;
	}
}

void Tanks::step(float dt, Player &player, AiDirector &ai, ZamaGame &game) {
	time_ += dt;
	const Vector3 peye = player.eye_position();
	const Vector3 ppos = player.get_global_position();
	for (Tank &t : tanks_) {
		t.since_shot += dt;
		if (!t.alive()) {
			t.death_time += dt;
			pose(t, time_);
			continue;
		}
		Vector3 eye = t.pos + Vector3(0, EYE_HEIGHT, 0);
		float d = flat_dist(eye, peye);
		t.sight_timer -= dt;
		if (t.sight_timer <= 0) {
			t.sight_timer = 0.25f + rng_.unit() * 0.1f;
			t.sees = !player.is_dead() && d < SIGHT_RANGE && clear_line(eye, peye, nullptr);
		}
		t.since_seen = t.sees ? 0 : t.since_seen + dt;
		if (t.sees) {
			float stance = player.stance() == Stance::Stand ? 1.0f : (player.stance() == Stance::Crouch ? 0.55f : 0.22f);
			float motion = player.is_moving() ? 1.3f : 1.0f;
			float range = std::clamp(1.0f - d * 0.8f / SIGHT_RANGE, 0.1f, 1.0f);
			t.awareness = std::min(1.2f, t.awareness + stance * motion * range * 2.2f * dt);
			if (t.awareness > 0.4f) { t.last_known = ppos; t.has_last = true; }
		} else {
			t.awareness = std::max(0.0f, t.awareness - 0.06f * dt);
		}
		if (t.awareness >= 1.0f) t.mode = Tank::Mode::Alert;
		else if (t.mode == Tank::Mode::Alert && t.since_seen > 12.0f) t.mode = Tank::Mode::Patrol;

		// Turret: onto the player when hunting, back along the hull when not.
		float goal = t.mode == Tank::Mode::Alert && t.has_last ? std::atan2(t.last_known.x - t.pos.x, t.last_known.z - t.pos.z) : t.heading;
		t.turret_yaw += std::clamp(angle_diff(goal, t.turret_yaw), -TURRET_RATE * dt, TURRET_RATE * dt);

		float drive = SPEED;
		if (t.mode == Tank::Mode::Alert) {
			// Halt to fire when in range, otherwise creep closer along the route.
			drive = d <= FIRE_RANGE ? 0.0f : SPEED * 0.6f;
			t.fire_cooldown -= dt;
			bool aligned = std::abs(angle_diff(goal, t.turret_yaw)) < 0.05f;
			if (t.sees && aligned && d <= FIRE_RANGE && t.fire_cooldown <= 0) {
				t.fire_cooldown = FIRE_INTERVAL * (0.85f + rng_.unit() * 0.4f);
				t.since_shot = 0;
				Shell s;
				fire(t, player, s);
				game.effects().tracer(s.from, s.to, true);
				ai.scare(s.from, 60.0f);
				for (MeshInstance3D *m : shell_pool_) {
					if (m->is_visible()) continue;
					s.mesh = m;
					m->set_global_position(s.from);
					m->set_visible(true);
					break;
				}
				shells_.push_back(s);
			}
		}
		if (drive > 0 && t.route.size() > 1) {
			const Vector3 &target = t.route[t.waypoint];
			float desired = std::atan2(target.x - t.pos.x, target.z - t.pos.z);
			float turn = angle_diff(desired, t.heading);
			t.heading += std::clamp(turn, -TURN_RATE * dt, TURN_RATE * dt);
			// Tracks pivot slowly on the spot for sharp turns.
			float step = drive * dt * std::max(0.15f, std::cos(turn));
			t.pos += forward(t.heading) * step;
			t.odometer += step;
			if (flat_dist(target, t.pos) < 2.5f) {
				int next = t.waypoint + t.direction;
				if (next < 0 || next >= int(t.route.size())) t.direction = -t.direction;
				t.waypoint = std::clamp(t.waypoint + t.direction, 0, int(t.route.size()) - 1);
			}
		}
		place(t);
		pose(t, time_);
	}

	// Shells in flight; each bursts where it lands.
	for (size_t i = 0; i < shells_.size();) {
		Shell &s = shells_[i];
		s.age += dt;
		float k = std::min(1.0f, s.age / std::max(s.flight, 0.01f));
		if (s.mesh) s.mesh->set_global_position(s.from.lerp(s.to, k));
		if (k < 1.0f) { i++; continue; }
		if (s.mesh) s.mesh->set_visible(false);
		explode(s.to, 1.0f);
		Vector3 c = ppos + Vector3(0, 0.6f, 0);
		float dist = std::sqrt((c.x - s.to.x) * (c.x - s.to.x) + (c.y - s.to.y) * (c.y - s.to.y) * 0.36f + (c.z - s.to.z) * (c.z - s.to.z));
		if (dist < SPLASH_RADIUS) {
			player.damage(SPLASH_DAMAGE * (1.0f - dist / SPLASH_RADIUS), s.from);
		}
		for (Civilian *civ : ai.civilians()) {
			if (civ->alive() && civ->get_global_position().distance_to(s.to) < SPLASH_RADIUS) {
				civ->kill();
				game.show_message(civ->is_dog() ? "A tank shell killed a dog" : "A tank shell killed a civilian", 2.5f);
			}
		}
		ai.scare(s.to, 40.0f);
		shells_[i] = shells_.back();
		shells_.pop_back();
	}

	// Blasts: a fireball that swells and fades, and dark smoke that rises after it.
	for (Blast &b : blasts_) {
		if (!b.active) continue;
		b.age += dt;
		float f = b.age / 0.8f;
		float fire_scale = (0.5f + f * SPLASH_RADIUS) * b.size;
		b.fire->set_scale(Vector3(fire_scale, fire_scale * 0.8f, fire_scale));
		b.fire->set_transparency(std::clamp(0.1f + f * 0.9f, 0.0f, 1.0f));
		b.fire->set_visible(f < 1.0f);
		float sm = b.age / 2.4f;
		float smoke_scale = (0.8f + sm * 3.0f) * b.size;
		b.smoke->set_scale(Vector3(smoke_scale, smoke_scale * 0.7f, smoke_scale));
		b.smoke->translate(Vector3(0, dt * 1.6f, 0));
		b.smoke->set_transparency(std::clamp(0.3f + sm * 0.7f, 0.0f, 1.0f));
		if (sm >= 1.0f) {
			b.active = false;
			b.fire->set_visible(false);
			b.smoke->set_visible(false);
		}
	}
}

void Tanks::hear(const Vector3 &origin) {
	for (Tank &t : tanks_) {
		if (!t.alive() || flat_dist(t.pos, origin) > HEARING_RANGE) continue;
		t.last_known = origin;
		t.has_last = true;
		t.awareness = std::max(t.awareness, 0.7f);
	}
}

Tank *Tanks::find(Object *collider) {
	for (Tank &t : tanks_) {
		if (t.body == collider) return &t;
	}
	return nullptr;
}

bool Tanks::damage(Tank &t, float amount, const Vector3 &shooter) {
	if (!t.alive()) return false;
	t.health -= amount;
	t.last_known = shooter;
	t.has_last = true;
	t.awareness = std::max(t.awareness, 1.0f);
	t.mode = Tank::Mode::Alert;
	if (t.health > 0) return false;
	t.mode = Tank::Mode::Dead;
	t.death_time = 0;
	Ref<Material> burnt = Materials::solid(hexc(0x1a1816), 0.95f);
	for (MeshInstance3D *m : t.paint) m->set_material_override(burnt);
	t.muzzle->set_visible(false);
	explode(t.pos + Vector3(0, 1.5f, 0), 2.2f);
	return true;
}

int Tanks::alive() const {
	int n = 0;
	for (const Tank &t : tanks_) n += t.alive() ? 1 : 0;
	return n;
}

} // namespace zama
