#include "vehicles.h"

#include "actors.h"
#include "ai_director.h"
#include "audio.h"
#include "game.h"
#include "materials.h"
#include "player.h"
#include "world.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

const VehicleSpec SPECS[3] = {
	// name        max   accel turn  health len   wid   seat  gun    share
	{ "JEEP",      24.0f, 9.0f, 1.25f, 320.0f, 2.1f, 1.0f, 1.7f, true,  0.2f },
	{ "QUAD BIKE", 30.0f, 13.0f, 1.8f, 150.0f, 1.1f, 0.6f, 1.45f, false, 0.55f },
	{ "ARMOURED TRUCK", 17.0f, 5.5f, 0.85f, 800.0f, 3.1f, 1.3f, 2.5f, true, 0.08f },
};

Vector3 forward(float h) { return Vector3(std::sin(h), 0, std::cos(h)); }

MeshInstance3D *part(Node3D *parent, const Vector3 &size, const Vector3 &at, const Ref<Material> &mat) {
	Ref<BoxMesh> m;
	m.instantiate();
	m->set_size(size);
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(m);
	mi->set_material_override(mat);
	mi->set_position(at);
	parent->add_child(mi);
	return mi;
}

Node3D *wheel(Node3D *parent, float radius, float width, const Vector3 &at, const Ref<Material> &tyre, const Ref<Material> &hub) {
	Node3D *pivot = memnew(Node3D);
	pivot->set_position(at);
	parent->add_child(pivot);
	Node3D *spin = memnew(Node3D);
	pivot->add_child(spin);
	Ref<CylinderMesh> m;
	m.instantiate();
	m->set_top_radius(radius);
	m->set_bottom_radius(radius);
	m->set_height(width);
	m->set_radial_segments(14);
	MeshInstance3D *t = memnew(MeshInstance3D);
	t->set_mesh(m);
	t->set_material_override(tyre);
	t->set_rotation(Vector3(0, 0, 1.5708f));
	spin->add_child(t);
	// A hub cap so the spin can be seen.
	Ref<BoxMesh> b;
	b.instantiate();
	b->set_size(Vector3(width + 0.02f, radius * 0.9f, radius * 0.25f));
	MeshInstance3D *h = memnew(MeshInstance3D);
	h->set_mesh(b);
	h->set_material_override(hub);
	spin->add_child(h);
	return pivot;
}

void burn(Node *n, const Ref<Material> &burnt) {
	if (MeshInstance3D *m = Object::cast_to<MeshInstance3D>(n)) m->set_material_override(burnt);
	for (int i = 0; i < n->get_child_count(); i++) burn(n->get_child(i), burnt);
}

} // namespace

const VehicleSpec &vehicle_spec(VehicleKind k) { return SPECS[std::clamp(int(k), 0, 2)]; }

void Vehicles::build(Vehicle &v) {
	const VehicleSpec &s = vehicle_spec(v.kind);
	v.body = memnew(AnimatableBody3D);
	v.body->set_name(vformat("Vehicle_%d", int(&v - list_.data())));
	v.body->set_collision_layer(LAYER_VEHICLE);
	v.body->set_collision_mask(0);
	v.body->set_sync_to_physics(false);
	parent_->add_child(v.body);
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(Vector3(s.half_width * 2.0f, 1.4f, s.half_length * 2.0f));
	CollisionShape3D *cs = memnew(CollisionShape3D);
	cs->set_shape(box);
	cs->set_position(Vector3(0, 0.9f, 0));
	v.body->add_child(cs);

	v.model = memnew(Node3D);
	v.body->add_child(v.model);
	Ref<Material> tyre = Materials::solid(Color(0.07f, 0.07f, 0.07f), 0.95f);
	Ref<Material> hub = Materials::metal(Color(0.35f, 0.35f, 0.33f));
	Ref<Material> dark = Materials::metal(Color(0.1f, 0.1f, 0.11f));
	Ref<Material> glass = Materials::solid(Color(0.25f, 0.32f, 0.38f), 0.1f);
	Ref<Material> lamp = Materials::glow(Color(1.0f, 0.92f, 0.7f), 2.0f);
	Node3D *m = v.model;
	switch (v.kind) {
		case VehicleKind::Jeep: {
			Ref<Material> paint = Materials::solid(Color(0.3f, 0.34f, 0.2f), 0.7f);
			part(m, Vector3(1.9f, 0.55f, 4.1f), Vector3(0, 0.85f, 0), paint);              // tub
			part(m, Vector3(1.8f, 0.35f, 1.3f), Vector3(0, 1.25f, 1.35f), paint);          // bonnet
			part(m, Vector3(1.7f, 0.6f, 0.06f), Vector3(0, 1.6f, 0.65f), glass);           // windscreen
			part(m, Vector3(1.86f, 0.08f, 0.08f), Vector3(0, 1.92f, 0.65f), dark);
			part(m, Vector3(1.9f, 0.18f, 0.25f), Vector3(0, 0.75f, 2.1f), dark);           // bumper
			part(m, Vector3(0.08f, 0.9f, 0.08f), Vector3(0.85f, 1.6f, -0.7f), dark);       // roll bar
			part(m, Vector3(0.08f, 0.9f, 0.08f), Vector3(-0.85f, 1.6f, -0.7f), dark);
			part(m, Vector3(1.78f, 0.08f, 0.08f), Vector3(0, 2.05f, -0.7f), dark);
			part(m, Vector3(0.6f, 0.4f, 0.6f), Vector3(0.45f, 1.25f, -0.1f), dark);        // seats
			part(m, Vector3(0.6f, 0.4f, 0.6f), Vector3(-0.45f, 1.25f, -0.1f), dark);
			part(m, Vector3(0.3f, 0.16f, 0.05f), Vector3(0.6f, 1.1f, 2.05f), lamp);
			part(m, Vector3(0.3f, 0.16f, 0.05f), Vector3(-0.6f, 1.1f, 2.05f), lamp);
			part(m, Vector3(0.7f, 0.7f, 0.25f), Vector3(0, 1.05f, -2.15f), dark);          // spare wheel
			float z[2] = { 1.35f, -1.35f };
			for (int i = 0; i < 2; i++) {
				for (int sx = -1; sx <= 1; sx += 2) {
					Node3D *w = wheel(m, 0.45f, 0.32f, Vector3(sx * 0.95f, 0.45f, z[i]), tyre, hub);
					v.wheels.push_back(w);
					if (i == 0) v.front_wheels.push_back(w);
				}
			}
			// Machine gun on a post behind the seats.
			part(m, Vector3(0.12f, 0.8f, 0.12f), Vector3(0, 1.5f, -1.4f), dark);
			v.gun = memnew(Node3D);
			v.gun->set_position(Vector3(0, 2.0f, -1.4f));
			m->add_child(v.gun);
			part(v.gun, Vector3(0.22f, 0.24f, 0.7f), Vector3(0, 0, -0.1f), dark);
			part(v.gun, Vector3(0.07f, 0.07f, 0.9f), Vector3(0, 0.03f, -0.85f), dark);
			part(v.gun, Vector3(0.5f, 0.4f, 0.06f), Vector3(0, 0.12f, -0.4f), Materials::solid(Color(0.26f, 0.29f, 0.18f)));   // shield
			v.flash = part(v.gun, Vector3(0.22f, 0.22f, 0.35f), Vector3(0, 0.03f, -1.45f), Materials::glow(Color(1.0f, 0.75f, 0.3f), 6.0f));
			v.flash->set_visible(false);
			break;
		}
		case VehicleKind::Bike: {
			Ref<Material> paint = Materials::solid(Color(0.7f, 0.18f, 0.1f), 0.5f);
			part(m, Vector3(0.9f, 0.4f, 1.9f), Vector3(0, 0.75f, 0), paint);
			part(m, Vector3(0.5f, 0.22f, 0.8f), Vector3(0, 1.05f, -0.25f), dark);          // seat
			part(m, Vector3(1.1f, 0.1f, 0.5f), Vector3(0, 0.95f, 0.85f), paint);           // front rack
			part(m, Vector3(1.1f, 0.1f, 0.6f), Vector3(0, 0.95f, -0.8f), paint);           // rear rack
			part(m, Vector3(0.08f, 0.5f, 0.08f), Vector3(0, 1.15f, 0.55f), dark);          // steering column
			part(m, Vector3(0.8f, 0.06f, 0.06f), Vector3(0, 1.4f, 0.55f), dark);           // handlebar
			part(m, Vector3(0.22f, 0.12f, 0.05f), Vector3(0, 1.0f, 1.1f), lamp);
			float z[2] = { 0.75f, -0.7f };
			for (int i = 0; i < 2; i++) {
				for (int sx = -1; sx <= 1; sx += 2) {
					Node3D *w = wheel(m, 0.34f, 0.3f, Vector3(sx * 0.6f, 0.34f, z[i]), tyre, hub);
					v.wheels.push_back(w);
					if (i == 0) v.front_wheels.push_back(w);
				}
			}
			break;
		}
		case VehicleKind::Truck: {
			Ref<Material> paint = Materials::pbr("metal", 2.0f, Color(0.34f, 0.37f, 0.3f), 0.6f, 0.5f);
			part(m, Vector3(2.5f, 1.6f, 4.0f), Vector3(0, 1.7f, -1.0f), paint);            // armoured box
			part(m, Vector3(2.4f, 1.3f, 1.9f), Vector3(0, 1.55f, 2.0f), paint);            // cab
			part(m, Vector3(2.2f, 0.4f, 0.06f), Vector3(0, 1.95f, 2.96f), glass);          // slit windows
			part(m, Vector3(2.6f, 0.3f, 6.2f), Vector3(0, 0.75f, 0), dark);                // chassis
			part(m, Vector3(2.5f, 0.5f, 0.3f), Vector3(0, 0.95f, 3.1f), dark);             // ram bar
			part(m, Vector3(0.35f, 0.18f, 0.05f), Vector3(0.85f, 1.3f, 2.97f), lamp);
			part(m, Vector3(0.35f, 0.18f, 0.05f), Vector3(-0.85f, 1.3f, 2.97f), lamp);
			float z[3] = { 2.1f, -0.8f, -2.2f };
			for (int i = 0; i < 3; i++) {
				for (int sx = -1; sx <= 1; sx += 2) {
					Node3D *w = wheel(m, 0.58f, 0.4f, Vector3(sx * 1.25f, 0.58f, z[i]), tyre, hub);
					v.wheels.push_back(w);
					if (i == 0) v.front_wheels.push_back(w);
				}
			}
			// Roof gun ring.
			v.gun = memnew(Node3D);
			v.gun->set_position(Vector3(0, 2.85f, -0.6f));
			m->add_child(v.gun);
			part(v.gun, Vector3(0.28f, 0.28f, 0.8f), Vector3(0, 0, -0.1f), dark);
			part(v.gun, Vector3(0.09f, 0.09f, 1.1f), Vector3(0, 0.03f, -0.95f), dark);
			v.flash = part(v.gun, Vector3(0.25f, 0.25f, 0.4f), Vector3(0, 0.03f, -1.6f), Materials::glow(Color(1.0f, 0.75f, 0.3f), 6.0f));
			v.flash->set_visible(false);
			break;
		}
	}
	for (int i = 0; i < m->get_child_count(); i++) {
		if (GeometryInstance3D *g = Object::cast_to<GeometryInstance3D>(m->get_child(i))) g->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
	}
}

void Vehicles::spawn(Node3D *parent, const World &world, const LevelDef &def, uint64_t seed, float armour_upgrade) {
	world_ = &world;
	parent_ = parent;
	armour_ = armour_upgrade;
	Rng rng(seed ^ 0xCA75ull);
	Node3D *root = memnew(Node3D);
	root->set_name("Vehicles");
	parent->add_child(root);
	parent_ = root;
	std::vector<VehicleKind> kinds;
	for (int i = 0; i < def.jeeps; i++) kinds.push_back(VehicleKind::Jeep);
	for (int i = 0; i < def.bikes; i++) kinds.push_back(VehicleKind::Bike);
	for (int i = 0; i < def.trucks; i++) kinds.push_back(VehicleKind::Truck);
	list_.reserve(kinds.size());
	const Vector3 start = world.player_start();
	for (size_t i = 0; i < kinds.size(); i++) {
		Vehicle v;
		v.kind = kinds[i];
		v.health = vehicle_spec(v.kind).health;
		Vector3 p;
		if (i == 0) {
			// The first one is parked near the start, so it is found straight away.
			for (int tries = 0; tries < 40; tries++) {
				float a = rng.range(-0.9f, 0.9f) + 3.14159f;   // ahead of the start (the start looks toward -Z)
				p = world.ground(start.x + std::sin(a) * rng.range(12.0f, 22.0f), start.z + std::cos(a) * rng.range(12.0f, 22.0f));
				if (!world.is_water(p.x, p.z)) break;
			}
		} else {
			for (int tries = 0; tries < 60; tries++) {
				p = world.random_land_point(rng, start, 60.0f);
				bool ok = true;
				for (const Vehicle &o : list_) ok = ok && flat_dist(o.pos, p) > 70.0f;
				if (ok) break;
			}
		}
		v.pos = p;
		v.heading = rng.range(0.0f, 6.28f);
		list_.push_back(v);
	}
	for (Vehicle &v : list_) {
		build(v);
		place(v);
	}
	camera_ = memnew(Camera3D);
	camera_->set_name("VehicleCamera");
	camera_->set_fov(70.0f);
	camera_->set_near(0.1f);
	parent->add_child(camera_);
}

void Vehicles::place(Vehicle &v) {
	const VehicleSpec &s = vehicle_spec(v.kind);
	Vector3 f = forward(v.heading), r(-f.z, 0, f.x);
	float hf = world_->ground(v.pos.x + f.x * s.half_length, v.pos.z + f.z * s.half_length).y;
	float hb = world_->ground(v.pos.x - f.x * s.half_length, v.pos.z - f.z * s.half_length).y;
	float hr = world_->ground(v.pos.x + r.x * s.half_width, v.pos.z + r.z * s.half_width).y;
	float hl = world_->ground(v.pos.x - r.x * s.half_width, v.pos.z - r.z * s.half_width).y;
	Vector3 along = (f * s.half_length * 2.0f + Vector3(0, hf - hb, 0));
	Vector3 across = (r * s.half_width * 2.0f + Vector3(0, hr - hl, 0));
	Vector3 up = across.cross(along).normalized();
	if (up.y < 0) up = -up;
	v.up = v.up.lerp(up, 0.35f).normalized();
	v.pos.y = std::max((hf + hb + hr + hl) * 0.25f, world_->ground(v.pos.x, v.pos.z).y) - 0.05f;
	Vector3 x = v.up.cross(f).normalized();
	Vector3 z = x.cross(v.up).normalized();
	v.body->set_global_transform(Transform3D(Basis(x, v.up, z), v.pos));
}

void Vehicles::enter(int index, ZamaGame &game, Player &player) {
	current_ = index;
	Vehicle &v = list_[index];
	player.set_driving(true);
	Vector3 f = forward(v.heading);
	player.set_global_position(v.pos + v.up * vehicle_spec(v.kind).seat_height);
	player.face(player.get_global_position() + f * 20.0f + Vector3(0, 1.0f, 0));
	cam_init_ = false;
	camera_->make_current();
	enter_cd_ = 0.5f;
	sound().pickup(false);
	const VehicleSpec &s = vehicle_spec(v.kind);
	game.show_message(vformat(U("%s · W/S drive · A/D steer · mouse looks%s · Space brakes · E gets out"), s.name, s.gun ? String(U(" · click fires the gun")) : String()), 4.0f);
}

void Vehicles::exit(ZamaGame &game, Player &player, bool thrown) {
	if (current_ < 0) return;
	Vehicle &v = list_[current_];
	const VehicleSpec &s = vehicle_spec(v.kind);
	Vector3 f = forward(v.heading), left(f.z, 0, -f.x);
	Vector3 spot;
	bool found = false;
	for (int side = 0; side < 4 && !found; side++) {
		Vector3 dir = side == 0 ? left : (side == 1 ? -left : (side == 2 ? -f : f));
		float off = (side < 2 ? s.half_width : s.half_length) + (thrown ? 2.5f : 1.3f);
		spot = world_->ground(v.pos.x + dir.x * off, v.pos.z + dir.z * off);
		found = !world_->is_water(spot.x, spot.z);
	}
	if (!found) spot = world_->ground(v.pos.x + left.x * 3.0f, v.pos.z + left.z * 3.0f);
	current_ = -1;
	v.speed = 0;
	v.steer = 0;
	if (v.flash) v.flash->set_visible(false);
	player.set_driving(false);
	player.set_global_position(spot + Vector3(0, 0.3f, 0));
	player.face(spot + f * 20.0f + Vector3(0, 1.6f, 0));
	enter_cd_ = 0.5f;
}

void Vehicles::enter_first(ZamaGame &game, Player &player) {
	if (!list_.empty()) enter(0, game, player);
}

float Vehicles::absorb(float amount, ZamaGame &game, Player &player) {
	if (current_ < 0) return amount;
	Vehicle &v = list_[current_];
	const VehicleSpec &s = vehicle_spec(v.kind);
	v.health -= amount * (1.0f - s.share) * (1.0f - armour_);
	if (v.health <= 0) {
		wreck(v, game, player);
		return amount * 0.5f;
	}
	return amount * s.share;
}

void Vehicles::wreck(Vehicle &v, ZamaGame &game, Player &player) {
	if (v.dead) return;
	v.dead = true;
	v.health = 0;
	bool inside = current_ >= 0 && &list_[current_] == &v;
	if (inside) {
		exit(game, player, true);
		game.show_message(U("Your vehicle was destroyed!"), 2.5f);
	}
	burn(v.model, Materials::solid(Color(0.06f, 0.055f, 0.05f), 0.95f));
	game.explosion(v.pos + Vector3(0, 1.0f, 0), 6.0f, 90.0f, true, KILL_EXPLOSION);
}

void Vehicles::blast(const Vector3 &at, float radius, float damage, ZamaGame &game, Player &player) {
	for (Vehicle &v : list_) {
		if (v.dead) continue;
		float d = flat_dist(v.pos, at);
		if (d > radius + 2.0f) continue;
		float hit = damage * std::clamp(1.0f - d / (radius + 2.0f), 0.2f, 1.0f) * (1.0f - armour_);
		v.health -= hit;
		if (v.health <= 0) wreck(v, game, player);
	}
}

void Vehicles::fire_gun(Vehicle &v, ZamaGame &game, Player &player) {
	if (!v.gun || !camera_) return;
	PhysicsDirectSpaceState3D *space = v.body->get_world_3d()->get_direct_space_state();
	TypedArray<RID> exclude;
	exclude.push_back(v.body->get_rid());
	exclude.push_back(player.get_rid());
	// Aim where the screen centre points (the camera ray), fire from the muzzle.
	Transform3D ct = camera_->get_global_transform();
	Vector3 cdir = -ct.basis.get_column(2);
	Vector3 aim = ct.origin + cdir * 500.0f;
	Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(ct.origin + cdir * 3.0f, aim, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN, exclude);
	Dictionary h = space->intersect_ray(q);
	if (!h.is_empty()) aim = h["position"];
	Vector3 muzzle = v.flash ? v.flash->get_global_position() : v.gun->get_global_position();
	Rng r(uint64_t(v.heat * 1e6f) + uint64_t(v.wheel_spin * 1000.0f) + 3);
	Vector3 dir = (aim - muzzle).normalized();
	dir = (dir + Vector3(r.range(-1.0f, 1.0f), r.range(-1.0f, 1.0f), r.range(-1.0f, 1.0f)) * 0.008f).normalized();
	Vector3 end = muzzle + dir * 600.0f;
	Ref<PhysicsRayQueryParameters3D> q2 = PhysicsRayQueryParameters3D::create(muzzle, end, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN, exclude);
	Dictionary hit = space->intersect_ray(q2);
	sound().gun_shot(1);
	game.player_fired(muzzle, ct.origin, dir);
	if (!hit.is_empty()) {
		Vector3 at = hit["position"];
		game.effects().tracer(muzzle, at, false);
		game.set_hit_cause(KILL_VEHICLE);
		game.player_hit(Object::cast_to<Object>(hit["collider"]), at, muzzle.distance_to(at), 34.0f, 70.0f);
		game.clear_hit_cause();
	} else {
		game.effects().tracer(muzzle, end, false);
	}
	v.flash_time = 0.05f;
}

void Vehicles::update_camera(Vehicle &v, float dt, Player &player) {
	const VehicleSpec &s = vehicle_spec(v.kind);
	float yaw = player.yaw(), pitch = player.pitch();
	Vector3 look(-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
	Vector3 pivot = v.pos + Vector3(0, s.seat_height + 0.9f, 0);
	float dist = s.half_length * 2.2f + 2.5f;
	Vector3 want = pivot - look * dist + Vector3(0, 0.8f, 0);
	float floor = world_->ground(want.x, want.z).y + 0.8f;
	want.y = std::max(want.y, floor);
	if (!cam_init_) { cam_pos_ = want; cam_init_ = true; }
	cam_pos_ = cam_pos_.lerp(want, std::min(1.0f, dt * 12.0f));
	camera_->look_at_from_position(cam_pos_, cam_pos_ + look * 30.0f + Vector3(0, 0.0f, 0), Vector3(0, 1, 0));
	if (!camera_->is_current()) camera_->make_current();
}

void Vehicles::drive(Vehicle &v, float dt, ZamaGame &game, Player &player) {
	const VehicleSpec &s = vehicle_spec(v.kind);
	Input *in = Input::get_singleton();
	TouchState &touch = game.touch();
	float throttle = in->get_action_strength("move_forward") - in->get_action_strength("move_back") - touch.move.y;
	float steer = in->get_action_strength("move_right") - in->get_action_strength("move_left") +
			in->get_action_strength("turn_right") - in->get_action_strength("turn_left") + touch.move.x;
	throttle = std::clamp(throttle, -1.0f, 1.0f);
	steer = std::clamp(steer, -1.0f, 1.0f);
	bool brake = in->is_action_pressed("jump");

	float sign = v.speed >= 0 ? 1.0f : -1.0f;
	if (throttle > 0.05f) v.speed += (v.speed < -0.5f ? s.accel * 2.5f : s.accel) * throttle * dt;
	else if (throttle < -0.05f) v.speed += (v.speed > 0.5f ? s.accel * 2.5f : s.accel * 0.6f) * throttle * dt;
	else v.speed -= sign * std::min(std::abs(v.speed), 2.5f * dt);
	if (brake) v.speed -= sign * std::min(std::abs(v.speed), 16.0f * dt);
	v.speed -= v.speed * 0.12f * dt;
	// Gravity along the slope: uphill slows, downhill speeds up.
	Vector3 f = forward(v.heading);
	float grade = world_->ground(v.pos.x + f.x, v.pos.z + f.z).y - world_->ground(v.pos.x, v.pos.z).y;
	v.speed -= std::clamp(grade, -0.6f, 0.6f) * 9.8f * 0.7f * dt;
	v.speed = std::clamp(v.speed, -s.max_speed * 0.35f, s.max_speed);

	v.steer += (steer - v.steer) * std::min(1.0f, dt * 6.0f);
	float grip = 1.0f - 0.35f * std::min(1.0f, std::abs(v.speed) / s.max_speed);
	v.heading -= s.turn * v.steer * std::clamp(v.speed / 5.0f, -1.0f, 1.0f) * grip * dt;
	f = forward(v.heading);

	// Obstacles ahead (walls, trunks, rocks, other vehicles): stop, and take damage when fast.
	Vector3 step = f * v.speed * dt;
	Vector3 dir = v.speed >= 0 ? f : -f;
	Vector3 from = v.pos + v.up * 1.0f;
	Vector3 to = from + dir * (s.half_length + std::abs(v.speed) * dt + 0.3f);
	TypedArray<RID> exclude;
	exclude.push_back(v.body->get_rid());
	exclude.push_back(player.get_rid());
	PhysicsDirectSpaceState3D *space = v.body->get_world_3d()->get_direct_space_state();
	Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(from, to, LAYER_WORLD | LAYER_VEHICLE, exclude));
	bool blocked = false;
	if (!hit.is_empty()) {
		Vector3 n = hit["normal"];
		blocked = n.y < 0.65f;   // terrain rises gently; walls and trunks do not
	}
	Vector3 next = v.pos + step;
	const float edge = WORLD_SIZE * 0.5f - 8.0f;
	if (std::abs(next.x) > edge || std::abs(next.z) > edge) blocked = true;
	Vector3 probe = next + dir * s.half_length;
	if (world_->is_water(probe.x, probe.z) && world_->ground(probe.x, probe.z).y < WATER_LEVEL - 0.7f) {
		if (world_->in_lava(Vector3(probe.x, WATER_LEVEL, probe.z))) {
			v.pos = next;
			wreck(v, game, player);
			return;
		}
		blocked = true;
		if (std::abs(v.speed) > 3.0f) game.show_message("Too deep to drive", 1.5f);
	}
	for (const Tank &t : game.tanks().list()) {
		if (flat_dist(t.pos, next) < s.half_length + 2.5f && (t.pos - v.pos).dot(dir) > 0) blocked = true;
	}
	if (blocked) {
		float impact = std::abs(v.speed);
		if (impact > 7.0f) {
			v.health -= (impact - 7.0f) * 9.0f * (1.0f - armour_);
			sound().impact(1);
			player.damage((impact - 7.0f) * 1.2f * s.share, v.pos + dir * 3.0f);
			if (v.health <= 0) { wreck(v, game, player); return; }
		}
		v.speed = -v.speed * 0.25f;
	} else {
		v.pos = next;
	}

	// Running enemies and people down.
	if (std::abs(v.speed) > 3.5f) {
		float reach = s.half_width + 0.6f;
		for (Robot *r : game.ai_mut().robots()) {
			if (!r->alive()) continue;
			Vector3 d = r->get_global_position() - v.pos;
			float along = d.x * f.x + d.z * f.z, side = std::abs(d.x * f.z - d.z * f.x);
			if (std::abs(along) > s.half_length + r->body_radius() || side > reach + r->body_radius()) continue;
			float dmg = std::abs(v.speed) * (v.kind == VehicleKind::Truck ? 22.0f : 14.0f);
			bool killed = r->take_hit(1.0f * r->scale, dmg);
			game.ai_mut().on_robot_hit(r, player.eye_position(), killed);
			sound().impact(1);
			if (killed) {
				r->drop_gun();
				game.on_kill(r, KILL_VEHICLE, false, 0.0f);
			} else {
				v.speed = -v.speed * 0.3f;   // too heavy to run over: it bounces off
				v.health -= 20.0f * (1.0f - armour_);
			}
		}
		for (Civilian *c : game.ai_mut().civilians()) {
			if (!c->alive()) continue;
			Vector3 d = c->get_global_position() - v.pos;
			float along = d.x * f.x + d.z * f.z, side = std::abs(d.x * f.z - d.z * f.x);
			if (std::abs(along) > s.half_length + 0.3f || side > reach) continue;
			c->kill();
			game.on_civilian_hit(c, c->is_dog() ? U("You ran over a family's dog!") : U("You ran over a civilian!"));
		}
	}

	// Gun.
	v.fire_cd -= dt;
	v.heat = std::max(0.0f, v.heat - dt * 0.32f);
	if (v.overheated && v.heat < 0.35f) v.overheated = false;
	bool firing = (in->is_action_pressed("fire") || touch.fire) && v.gun && !v.overheated && !player.is_dead() && !game.paused();
	touch.fire = false;
	if (v.gun && camera_) {
		Transform3D ct = camera_->get_global_transform();
		Vector3 aim = ct.origin - ct.basis.get_column(2) * 200.0f;
		Vector3 gp = v.gun->get_global_position();
		if (gp.distance_to(aim) > 1.0f) v.gun->look_at(aim, Vector3(0, 1, 0));
	}
	if (firing && v.fire_cd <= 0) {
		v.fire_cd = 0.085f;
		v.heat += 0.04f;
		if (v.heat >= 1.0f) {
			v.overheated = true;
			game.show_message(U("GUN OVERHEATED · let it cool"), 1.5f);
		}
		fire_gun(v, game, player);
	}
	v.flash_time -= dt;
	if (v.flash) v.flash->set_visible(v.flash_time > 0);
}

void Vehicles::step(float dt, ZamaGame &game, Player &player) {
	if (list_.empty()) return;
	enter_cd_ = std::max(0.0f, enter_cd_ - dt);
	Input *in = Input::get_singleton();
	TouchState &touch = game.touch();
	bool interact = (in->is_action_just_pressed("interact") || touch.interact) && enter_cd_ <= 0 && !game.paused();
	touch.interact = false;

	if (current_ >= 0) {
		Vehicle &v = list_[current_];
		if (player.is_dead()) {
			exit(game, player, false);
		} else if (interact) {
			exit(game, player, false);
		} else {
			drive(v, dt, game, player);
			if (current_ >= 0) {
				place(list_[current_]);
				player.set_global_position(list_[current_].pos + list_[current_].up * vehicle_spec(list_[current_].kind).seat_height);
				update_camera(list_[current_], dt, player);
			}
		}
	}
	nearby_ = -1;
	if (current_ < 0 && !player.is_dead()) {
		float best = 1e9f;
		Vector3 feet = player.get_global_position();
		for (size_t i = 0; i < list_.size(); i++) {
			const Vehicle &v = list_[i];
			if (v.dead) continue;
			float d = flat_dist(v.pos, feet);
			if (d < vehicle_spec(v.kind).half_length + 2.2f && d < best && std::abs(feet.y - v.pos.y) < 2.5f) {
				best = d;
				nearby_ = int(i);
			}
		}
		if (nearby_ >= 0 && interact) enter(nearby_, game, player);
	}
	// Wheels and wrecks.
	for (Vehicle &v : list_) {
		const VehicleSpec &s = vehicle_spec(v.kind);
		if (v.dead) {
			v.death_time += dt;
			continue;
		}
		float radius = v.kind == VehicleKind::Truck ? 0.58f : (v.kind == VehicleKind::Bike ? 0.34f : 0.45f);
		v.wheel_spin += v.speed * dt / radius;
		for (Node3D *w : v.wheels) {
			if (w->get_child_count() > 0) {
				if (Node3D *spin = Object::cast_to<Node3D>(w->get_child(0))) spin->set_rotation(Vector3(v.wheel_spin, 0, 0));
			}
		}
		for (Node3D *w : v.front_wheels) w->set_rotation(Vector3(0, -v.steer * 0.45f, 0));
		(void)s;
	}
}

} // namespace zama
