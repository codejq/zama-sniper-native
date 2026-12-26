#include "vehicles.h"
#include "props.h"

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
#include <godot_cpp/classes/cpu_particles3d.hpp>
#include <godot_cpp/classes/curve.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/gradient_texture2d.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>
#include <godot_cpp/classes/spot_light3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/torus_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/os.hpp>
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

// Gearbox: number of gears, idle and redline revs. Reverse drives in first.
const int GEARS[3] = { 4, 5, 6 };
const float IDLE_RPM = 850.0f;
const float REDLINE[3] = { 5200.0f, 8800.0f, 3600.0f };
// How fast the tyres kill a sideways slide (1/s): high = grippy, low = drifts.
const float GRIP[3] = { 7.0f, 9.0f, 4.5f };

Vector3 forward(float h) { return Vector3(std::sin(h), 0, std::cos(h)); }

// Worn olive drab with scratches and rust (Poly Haven "green_metal_rust"), mapped
// on the jeep's own axes so every panel of the box-built body gets the same scale.
Ref<Material> jeep_paint() { return Materials::pbr_local("olive_paint", 0.45f, Color(1.0f, 1.0f, 0.95f), 0.7f, 0.25f); }

// Top speed of a gear (the last gear reaches a little over the spec's top speed).
float gear_top(VehicleKind k, int gear) {
	const int i = std::clamp(int(k), 0, 2);
	float share = float(gear) / float(GEARS[i]);
	return vehicle_spec(k).max_speed * 1.05f * share * (0.7f + 0.3f * share);
}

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

// A wheel: the Poly Haven tyre (when its files are there) round a painted steel rim
// with a hub and wheel nuts; a plain cylinder otherwise.
Node3D *wheel(Node3D *parent, float radius, float width, const Vector3 &at, const Ref<Material> &tyre, const Ref<Material> &hub) {
	Node3D *pivot = memnew(Node3D);
	pivot->set_position(at);
	parent->add_child(pivot);
	Node3D *spin = memnew(Node3D);
	pivot->add_child(spin);
	if (Node3D *t = props::make(Prop::Tyre)) {
		// The model's axle is Z, radius 0.3 m, 0.165 m wide.
		t->set_scale(Vector3(radius / 0.3f, radius / 0.3f, width / 0.165f));
		t->set_rotation(Vector3(0, 1.5708f, 0));
		spin->add_child(t);
		Ref<CylinderMesh> rim;
		rim.instantiate();
		rim->set_top_radius(radius * 0.6f);
		rim->set_bottom_radius(radius * 0.6f);
		rim->set_height(width * 0.78f);
		rim->set_radial_segments(16);
		rim->set_rings(1);
		MeshInstance3D *r = memnew(MeshInstance3D);
		r->set_mesh(rim);
		r->set_material_override(hub);
		r->set_rotation(Vector3(0, 0, 1.5708f));
		spin->add_child(r);
		// Hub and five nuts on each face, so the spin can be seen.
		Ref<CylinderMesh> cap;
		cap.instantiate();
		cap->set_top_radius(radius * 0.2f);
		cap->set_bottom_radius(radius * 0.24f);
		cap->set_height(width * 0.9f);
		cap->set_radial_segments(10);
		cap->set_rings(1);
		Ref<Material> dark = Materials::metal(Color(0.12f, 0.12f, 0.12f));
		MeshInstance3D *c = memnew(MeshInstance3D);
		c->set_mesh(cap);
		c->set_material_override(dark);
		c->set_rotation(Vector3(0, 0, 1.5708f));
		spin->add_child(c);
		Ref<BoxMesh> nut;
		nut.instantiate();
		nut->set_size(Vector3(width * 0.86f, radius * 0.07f, radius * 0.07f));
		for (int i = 0; i < 5; i++) {
			float a = float(i) * 1.2566f;
			MeshInstance3D *n = memnew(MeshInstance3D);
			n->set_mesh(nut);
			n->set_material_override(dark);
			n->set_position(Vector3(0, std::sin(a) * radius * 0.36f, std::cos(a) * radius * 0.36f));
			spin->add_child(n);
		}
		return pivot;
	}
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

// A cylinder lying along Z (exhausts, pipes) or standing (stacks).
MeshInstance3D *cyl(Node3D *parent, float radius, float length, const Vector3 &at, const Ref<Material> &mat, bool along_z) {
	Ref<CylinderMesh> m;
	m.instantiate();
	m->set_top_radius(radius);
	m->set_bottom_radius(radius);
	m->set_height(length);
	m->set_radial_segments(10);
	m->set_rings(1);
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(m);
	mi->set_material_override(mat);
	mi->set_position(at);
	if (along_z) mi->set_rotation(Vector3(1.5708f, 0, 0));
	parent->add_child(mi);
	return mi;
}

void cast_shadows(Node *n, bool on) {
	if (GeometryInstance3D *g = Object::cast_to<GeometryInstance3D>(n))
		g->set_cast_shadows_setting(on ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	for (int i = 0; i < n->get_child_count(); i++) cast_shadows(n->get_child(i), on);
}

// Soft round puffs (dust, spray, exhaust smoke) that stay in the world as the
// vehicle drives off. CPU particles: cheap on every renderer.
CPUParticles3D *puffs(Node3D *parent, int amount, float life, float size, const Color &col) {
	Ref<Gradient> g;
	g.instantiate();
	g->set_color(0, Color(1, 1, 1, 1));
	g->set_color(1, Color(1, 1, 1, 0));
	Ref<GradientTexture2D> dot;
	dot.instantiate();
	dot->set_gradient(g);
	dot->set_width(32);
	dot->set_height(32);
	dot->set_fill(GradientTexture2D::FILL_RADIAL);
	dot->set_fill_from(Vector2(0.5f, 0.5f));
	dot->set_fill_to(Vector2(0.5f, 0.0f));
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_billboard_mode(BaseMaterial3D::BILLBOARD_PARTICLES);
	mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, dot);
	Ref<QuadMesh> quad;
	quad.instantiate();
	quad->set_size(Vector2(size, size));
	quad->set_material(mat);
	// Fade in quickly, thin out as the puff grows.
	Ref<Gradient> ramp;
	ramp.instantiate();
	ramp->set_color(0, Color(col.r, col.g, col.b, 0.0f));
	ramp->add_point(0.12f, col);
	ramp->set_color(ramp->get_point_count() - 1, Color(col.r, col.g, col.b, 0.0f));
	Ref<Curve> grow;
	grow.instantiate();
	grow->add_point(Vector2(0, 0.35f));
	grow->add_point(Vector2(1, 1.0f));
	CPUParticles3D *p = memnew(CPUParticles3D);
	p->set_mesh(quad);
	p->set_amount(amount);
	p->set_lifetime(life);
	p->set_use_local_coordinates(false);
	p->set_emitting(false);
	p->set_color_ramp(ramp);
	p->set_param_curve(CPUParticles3D::PARAM_SCALE, grow);
	p->set_param_min(CPUParticles3D::PARAM_SCALE, 0.7f);
	p->set_param_max(CPUParticles3D::PARAM_SCALE, 1.3f);
	p->set_param_min(CPUParticles3D::PARAM_DAMPING, 2.0f);
	p->set_param_max(CPUParticles3D::PARAM_DAMPING, 3.0f);
	p->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	parent->add_child(p);
	return p;
}

void burn(Node *n, const Ref<Material> &burnt) {
	if (MeshInstance3D *m = Object::cast_to<MeshInstance3D>(n)) m->set_material_override(burnt);
	for (int i = 0; i < n->get_child_count(); i++) burn(n->get_child(i), burnt);
}

} // namespace

const VehicleSpec &vehicle_spec(VehicleKind k) { return SPECS[std::clamp(int(k), 0, 2)]; }
int vehicle_gears(VehicleKind k) { return GEARS[std::clamp(int(k), 0, 2)]; }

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
	v.chassis = memnew(Node3D);
	v.model->add_child(v.chassis);
	Node3D *m = v.chassis, *wm = v.model;
	switch (v.kind) {
		case VehicleKind::Jeep: {
			Ref<Material> paint = jeep_paint();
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
			if (Node3D *spare = props::make(Prop::Tyre, 1.15f)) {                           // spare wheel
				spare->set_position(Vector3(0, 1.08f, -2.18f));
				m->add_child(spare);
			} else {
				part(m, Vector3(0.7f, 0.7f, 0.25f), Vector3(0, 1.05f, -2.15f), dark);
			}
			float z[2] = { 1.35f, -1.35f };
			for (int i = 0; i < 2; i++) {
				for (int sx = -1; sx <= 1; sx += 2) {
					Node3D *w = wheel(wm, 0.45f, 0.32f, Vector3(sx * 0.95f, 0.45f, z[i]), tyre, hub);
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
					Node3D *w = wheel(wm, 0.34f, 0.3f, Vector3(sx * 0.6f, 0.34f, z[i]), tyre, hub);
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
					Node3D *w = wheel(wm, 0.58f, 0.4f, Vector3(sx * 1.25f, 0.58f, z[i]), tyre, hub);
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
	detail(v);
	cast_shadows(v.model, true);
	if (v.dust) v.dust->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	if (v.exhaust) v.exhaust->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
}

// The small things that make a box read as a vehicle: wheel arches, a grille,
// mirrors, a steering wheel, tail and brake lights, an exhaust, jerry cans; and
// the dust, exhaust smoke and (at night) headlights.
void Vehicles::detail(Vehicle &v) {
	const VehicleSpec &s = vehicle_spec(v.kind);
	Node3D *m = v.chassis;
	Ref<Material> dark = Materials::metal(Color(0.1f, 0.1f, 0.11f));
	Ref<Material> chrome = Materials::metal(Color(0.55f, 0.55f, 0.53f));
	Ref<Material> rubber = Materials::solid(Color(0.06f, 0.06f, 0.06f), 0.95f);
	Ref<Material> mirror = Materials::solid(Color(0.5f, 0.58f, 0.66f), 0.05f);
	v.tail_dim = Materials::glow(Color(0.75f, 0.06f, 0.04f), 0.8f);
	v.tail_bright = Materials::glow(Color(1.0f, 0.1f, 0.06f), 5.0f);
	Vector3 exhaust_at;
	float front = s.half_length;
	switch (v.kind) {
		case VehicleKind::Jeep: {
			Ref<Material> paint = jeep_paint();
			Ref<Material> can = Materials::solid(Color(0.2f, 0.25f, 0.14f), 0.6f);
			for (int sx = -1; sx <= 1; sx += 2) {
				for (int fz = -1; fz <= 1; fz += 2) {
					part(m, Vector3(0.42f, 0.07f, 1.05f), Vector3(sx * 0.97f, 0.97f, fz * 1.35f), paint);    // wheel arch
					part(m, Vector3(0.42f, 0.25f, 0.07f), Vector3(sx * 0.97f, 0.85f, fz * 1.35f + fz * 0.52f), paint);
				}
				part(m, Vector3(0.28f, 0.05f, 1.2f), Vector3(sx * 1.02f, 0.58f, 0), dark);                  // side step
				part(m, Vector3(0.05f, 0.05f, 0.32f), Vector3(sx * 0.95f, 1.5f, 0.78f), dark);              // mirror arm
				part(m, Vector3(0.2f, 0.14f, 0.04f), Vector3(sx * 1.06f, 1.55f, 0.66f), mirror);           // mirror
				part(m, Vector3(0.18f, 0.12f, 0.04f), Vector3(sx * 0.72f, 0.98f, -2.07f), v.tail_dim);     // tail light
				if (Node3D *jc = props::make(Prop::Jerrycan, 0.9f)) {                                       // jerry can
					jc->set_position(Vector3(sx * 0.62f, 0.93f, -2.24f));
					jc->set_rotation(Vector3(0, 1.5708f, 0));
					m->add_child(jc);
				} else {
					part(m, Vector3(0.2f, 0.42f, 0.32f), Vector3(sx * 0.62f, 1.14f, -2.24f), can);
				}
				part(m, Vector3(0.06f, 0.6f, 0.06f), Vector3(sx * 0.87f, 1.6f, 0.65f), dark);              // windscreen frame
			}
			part(m, Vector3(1.16f, 0.36f, 0.04f), Vector3(0, 1.2f, 2.04f), dark);                          // grille
			for (int i = -3; i <= 3; i++) part(m, Vector3(0.05f, 0.34f, 0.05f), Vector3(i * 0.15f, 1.2f, 2.07f), paint);
			part(m, Vector3(0.9f, 0.05f, 0.05f), Vector3(0, 1.43f, 2.0f), chrome);                         // bonnet catch strip
			// Steering wheel in front of the left seat, tilted to the driver.
			Ref<TorusMesh> tm;
			tm.instantiate();
			tm->set_inner_radius(0.15f);
			tm->set_outer_radius(0.19f);
			tm->set_rings(14);
			tm->set_ring_segments(6);
			MeshInstance3D *wheel_ring = memnew(MeshInstance3D);
			wheel_ring->set_mesh(tm);
			wheel_ring->set_material_override(rubber);
			wheel_ring->set_position(Vector3(0.45f, 1.52f, 0.38f));
			wheel_ring->set_rotation(Vector3(1.05f, 0, 0));
			m->add_child(wheel_ring);
			part(m, Vector3(0.05f, 0.05f, 0.4f), Vector3(0.45f, 1.42f, 0.55f), dark)->set_rotation(Vector3(-0.5f, 0, 0));
			exhaust_at = Vector3(-0.62f, 0.6f, -2.12f);
			cyl(m, 0.05f, 0.35f, exhaust_at, dark, true);
			// Ammunition for the mounted gun, on the floor behind the seats.
			for (int i = 0; i < 2; i++) {
				if (Node3D *ab = props::make(Prop::AmmoBox, 1.3f)) {
					ab->set_position(Vector3(0.55f - i * 0.15f, 1.12f, -1.05f - i * 0.02f));
					ab->set_rotation(Vector3(0, 0.1f * float(i), 0));
					m->add_child(ab);
				}
			}
			break;
		}
		case VehicleKind::Bike: {
			Ref<Material> paint = Materials::solid(Color(0.7f, 0.18f, 0.1f), 0.5f);
			for (int sx = -1; sx <= 1; sx += 2) {
				part(m, Vector3(0.36f, 0.05f, 0.62f), Vector3(sx * 0.6f, 0.76f, 0.75f), paint);   // fenders
				part(m, Vector3(0.36f, 0.05f, 0.62f), Vector3(sx * 0.6f, 0.76f, -0.7f), paint);
				part(m, Vector3(0.1f, 0.07f, 0.07f), Vector3(sx * 0.43f, 1.4f, 0.55f), rubber);   // grips
				part(m, Vector3(0.12f, 0.08f, 0.03f), Vector3(sx * 0.28f, 0.98f, -1.08f), v.tail_dim);
			}
			part(m, Vector3(0.5f, 0.22f, 0.45f), Vector3(0, 1.02f, 0.25f), paint);                    // tank
			part(m, Vector3(0.3f, 0.18f, 0.02f), Vector3(0, 0.82f, -0.97f), Materials::solid(Color(0.9f, 0.88f, 0.8f)));   // plate
			part(m, Vector3(0.12f, 0.1f, 0.03f), Vector3(0, 1.48f, 0.5f), dark);                      // speedo
			exhaust_at = Vector3(0.32f, 0.68f, -1.02f);
			cyl(m, 0.045f, 0.45f, exhaust_at + Vector3(0, 0, 0.18f), chrome, true);
			break;
		}
		case VehicleKind::Truck: {
			Ref<Material> paint = Materials::pbr("metal", 2.0f, Color(0.34f, 0.37f, 0.3f), 0.6f, 0.5f);
			for (int sx = -1; sx <= 1; sx += 2) {
				part(m, Vector3(0.52f, 0.08f, 1.35f), Vector3(sx * 1.25f, 1.27f, 2.1f), paint);   // front arch
				part(m, Vector3(0.52f, 0.08f, 2.75f), Vector3(sx * 1.25f, 1.27f, -1.5f), paint);  // rear arches
				part(m, Vector3(0.06f, 0.06f, 0.4f), Vector3(sx * 1.3f, 2.0f, 2.75f), dark);      // mirror arm
				part(m, Vector3(0.06f, 0.32f, 0.2f), Vector3(sx * 1.36f, 2.0f, 2.6f), mirror);
				part(m, Vector3(0.24f, 0.14f, 0.04f), Vector3(sx * 1.0f, 1.15f, -3.02f), v.tail_dim);
				part(m, Vector3(0.05f, 0.9f, 0.05f), Vector3(sx * 0.4f, 1.9f, -3.03f), chrome);  // door handles / rails
			}
			part(m, Vector3(1.4f, 0.55f, 0.04f), Vector3(0, 1.35f, 2.99f), dark);                    // grille
			for (int i = -4; i <= 4; i++) part(m, Vector3(0.05f, 0.5f, 0.05f), Vector3(i * 0.15f, 1.35f, 3.02f), paint);
			part(m, Vector3(0.9f, 0.14f, 0.9f), Vector3(0, 2.57f, -1.7f), paint);                    // hatch
			part(m, Vector3(0.5f, 0.12f, 0.5f), Vector3(0, 2.66f, -1.7f), dark);
			if (Node3D *spare = props::make(Prop::Tyre, 1.65f)) {                                    // spare wheel
				spare->set_position(Vector3(0, 1.85f, -3.2f));
				m->add_child(spare);
			} else {
				cyl(m, 0.5f, 0.32f, Vector3(0, 1.85f, -3.18f), rubber, true);
			}
			// Jerry cans on the flanks and ammunition boxes on the roof.
			for (int sx = -1; sx <= 1; sx += 2) {
				for (int i = 0; i < 2; i++) {
					if (Node3D *jc = props::make(Prop::Jerrycan)) {
						jc->set_position(Vector3(sx * 1.34f, 1.05f, -2.3f + i * 0.42f));
						jc->set_rotation(Vector3(0, 1.5708f, 0));
						m->add_child(jc);
					}
				}
				if (Node3D *ab = props::make(Prop::AmmoBox, 1.4f)) {
					ab->set_position(Vector3(sx * 0.75f, 2.5f, -2.2f));
					m->add_child(ab);
				}
			}
			cyl(m, 0.08f, 1.5f, Vector3(1.2f, 2.35f, 1.15f), dark, false);                           // exhaust stack
			exhaust_at = Vector3(1.2f, 3.1f, 1.15f);
			break;
		}
	}
	// Tail lights: dim while driving, bright on the brakes (swapped each frame).
	for (int i = 0; i < m->get_child_count(); i++) {
		if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(m->get_child(i))) {
			if (mi->get_material_override() == v.tail_dim) v.tail_lights.push_back(mi);
		}
	}
	// Dust (or snow, or mud spray) thrown up by the rear wheels.
	const WorldStyle &ws = Levels::style();
	Color dust = ws.ground_color.lerp(Color(0.78f, 0.7f, 0.56f), 0.45f);
	if (ws.snow > 0.3f) dust = Color(0.95f, 0.96f, 1.0f);
	if (ws.weather == Weather::Rain) dust = ws.ground_color.lerp(Color(0.25f, 0.2f, 0.15f), 0.5f);
	dust.a = ws.weather == Weather::Rain ? 0.4f : 0.6f;
	float size = v.kind == VehicleKind::Truck ? 2.4f : (v.kind == VehicleKind::Bike ? 1.4f : 1.9f);
	v.dust = puffs(m, 36, 1.8f, size, dust);
	v.dust->set_position(Vector3(0, 0.3f, -s.half_length * 0.85f));
	v.dust->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_BOX);
	v.dust->set_emission_box_extents(Vector3(s.half_width, 0.1f, 0.3f));
	v.dust->set_direction(Vector3(0, 0.5f, -1));
	v.dust->set_spread(25.0f);
	v.dust->set_gravity(Vector3(0, 0.35f, 0));
	v.dust->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 1.0f);
	v.dust->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 3.0f);
	v.exhaust = puffs(m, 14, 1.1f, v.kind == VehicleKind::Truck ? 0.7f : 0.45f, Color(0.32f, 0.31f, 0.3f, 0.45f));
	v.exhaust->set_position(exhaust_at);
	v.exhaust->set_direction(v.kind == VehicleKind::Truck ? Vector3(0, 1, 0) : Vector3(0, 0.2f, -1));
	v.exhaust->set_spread(12.0f);
	v.exhaust->set_gravity(Vector3(0, 0.6f, 0));
	v.exhaust->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 0.6f);
	v.exhaust->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 1.4f);
	// Headlights on night missions, lit only on the vehicle the sniper drives.
	if (ws.lit_windows) {
		v.headlight = memnew(SpotLight3D);
		v.headlight->set_param(Light3D::PARAM_ENERGY, 12.0f);
		v.headlight->set_param(Light3D::PARAM_RANGE, 48.0f);
		v.headlight->set_param(Light3D::PARAM_SPOT_ANGLE, 32.0f);
		v.headlight->set_param(Light3D::PARAM_SPOT_ATTENUATION, 0.8f);
		v.headlight->set_color(Color(1.0f, 0.93f, 0.78f));
		v.headlight->set_shadow(false);
		v.headlight->set_position(Vector3(0, 1.2f, front + 0.2f));
		v.headlight->set_rotation(Vector3(-0.08f, 3.14159f, 0));
		v.headlight->set_visible(false);
		m->add_child(v.headlight);
	}
}

void Vehicles::spawn(Node3D *parent, const World &world, const LevelDef &def, uint64_t seed, float armour_upgrade) {
	world_ = &world;
	parent_ = parent;
	armour_ = armour_upgrade;
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a.begins_with("--vehicle=")) debug_vehicle_ = int(a.get_slice("=", 1).to_int());
		if (a == "--drive-test") drive_test_ = true;
	}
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
	v.gear = 1;
	v.rpm = IDLE_RPM;
	v.lateral = 0;
	sound().door();
	sound().starter();
	const VehicleSpec &s = vehicle_spec(v.kind);
	if (game.touch().active)
		game.show_message(vformat(U("%s · the stick drives and steers · drag to look%s · BRAKE slides · EXIT gets out"), s.name, s.gun ? String(U(" · FIRE shoots the gun")) : String()), 4.0f);
	else
		game.show_message(vformat(U("%s · W/S drive · A/D steer · mouse looks%s · Space handbrake (slide) · E gets out"), s.name, s.gun ? String(U(" · click fires the gun")) : String()), 4.0f);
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
	v.lateral = 0;
	v.slip = 0;
	if (!thrown) sound().door();
	if (v.flash) v.flash->set_visible(false);
	player.set_driving(false);
	player.set_global_position(spot + Vector3(0, 0.3f, 0));
	player.face(spot + f * 20.0f + Vector3(0, 1.6f, 0));
	enter_cd_ = 0.5f;
}

void Vehicles::enter_first(ZamaGame &game, Player &player) {
	if (!list_.empty()) enter(std::clamp(debug_vehicle_, 0, int(list_.size()) - 1), game, player);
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
	sound().vehicle_gun();
	game.player_fired(muzzle, ct.origin, dir);
	Vector3 sky_end = hit.is_empty() ? end : Vector3(hit["position"]);
	if (game.bullet_vs_flyers(muzzle, sky_end, 34.0f)) {
		game.effects().tracer(muzzle, sky_end, false);
	} else if (!hit.is_empty()) {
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
	// Speed pulls the camera back and widens the view; bumps and crashes shake it.
	float frac = std::min(1.0f, std::abs(v.speed) / s.max_speed);
	float dist = s.half_length * 2.2f + 2.5f + frac * 1.6f;
	Vector3 want = pivot - look * dist + Vector3(0, 0.8f, 0);
	float floor = world_->ground(want.x, want.z).y + 0.8f;
	want.y = std::max(want.y, floor);
	if (!cam_init_) { cam_pos_ = want; cam_init_ = true; cam_fov_ = 70.0f; }
	cam_pos_ = cam_pos_.lerp(want, std::min(1.0f, dt * 12.0f));
	cam_fov_ += (70.0f + 14.0f * frac * frac - cam_fov_) * std::min(1.0f, dt * 3.0f);
	camera_->set_fov(cam_fov_);
	cam_time_ += dt;
	cam_shake_ = std::max(0.0f, cam_shake_ - dt * 2.5f);
	float rumble = 0.012f * frac + cam_shake_ * 0.12f;
	Vector3 shake(std::sin(cam_time_ * 37.0f) * rumble, std::sin(cam_time_ * 43.0f + 1.3f) * rumble, 0);
	camera_->look_at_from_position(cam_pos_ + shake, cam_pos_ + look * 30.0f + shake * 0.3f, Vector3(0, 1, 0));
	if (!camera_->is_current()) camera_->make_current();
}

// The body rides on springs: it squats under power, dives on the brakes, leans
// out of turns and shakes over rough ground.
void Vehicles::suspension(Vehicle &v, float dt) {
	if (!v.chassis) return;
	dt = std::min(dt, 0.05f);
	const VehicleSpec &s = vehicle_spec(v.kind);
	float accel = (v.speed - v.last_speed) / std::max(dt, 0.001f);
	v.last_speed = v.speed;
	v.accel += (accel - v.accel) * std::min(1.0f, dt * 10.0f);
	float soft = v.kind == VehicleKind::Truck ? 0.7f : (v.kind == VehicleKind::Bike ? 0.8f : 1.0f);
	float frac = std::min(1.0f, std::abs(v.speed) / s.max_speed);
	float yaw = s.turn * v.steer * std::clamp(v.speed / 5.0f, -1.0f, 1.0f) * (1.0f - 0.35f * frac);
	float pitch_t = std::clamp(-v.accel * 0.0075f * soft, -0.07f, 0.07f);
	float roll_t = std::clamp(-v.speed * yaw * 0.0045f * soft, -0.08f, 0.08f);
	v.odometer += std::abs(v.speed) * dt;
	float rough = std::min(1.0f, std::abs(v.speed) / 8.0f);
	float heave_t = (std::sin(v.odometer * 1.9f) * 0.6f + std::sin(v.odometer * 5.3f + 1.0f) * 0.4f) * 0.022f * rough;
	const float k = 95.0f, c = 11.0f;
	v.pitch_v += (k * (pitch_t - v.pitch) - c * v.pitch_v) * dt;
	v.roll_v += (k * (roll_t - v.roll) - c * v.roll_v) * dt;
	v.heave_v += (k * (heave_t - v.heave) - c * v.heave_v) * dt;
	v.pitch = std::clamp(v.pitch + v.pitch_v * dt, -0.12f, 0.12f);
	v.roll = std::clamp(v.roll + v.roll_v * dt, -0.12f, 0.12f);
	v.heave = std::clamp(v.heave + v.heave_v * dt, -0.12f, 0.12f);
	v.chassis->set_rotation(Vector3(v.pitch, 0, v.roll));
	v.chassis->set_position(Vector3(0, v.heave, 0));
}

void Vehicles::effects(Vehicle &v, bool driven) {
	float spd = std::abs(v.speed);
	if (v.dust) {
		bool on = !v.dead && (spd > 4.0f || v.slip > 2.5f) && !world_->is_water(v.pos.x, v.pos.z);
		if (v.dust->is_emitting() != on) v.dust->set_emitting(on);
		if (on) {
			float kick = std::min(1.0f, spd / 20.0f + v.slip / 10.0f);
			v.dust->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 1.0f + 2.0f * kick);
			v.dust->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 2.5f + 4.0f * kick);
		}
	}
	if (v.exhaust) {
		bool on = driven && !v.dead;
		if (v.exhaust->is_emitting() != on) v.exhaust->set_emitting(on);
		if (on) v.exhaust->set_speed_scale(0.8f + v.load * 1.4f);
	}
	if (v.headlight) v.headlight->set_visible(driven && !v.dead);
	const Ref<Material> &tail = (driven && v.braking) ? v.tail_bright : v.tail_dim;
	for (MeshInstance3D *t : v.tail_lights) {
		if (v.dead) break;
		if (t->get_material_override() != tail) t->set_material_override(tail);
	}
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
	bool handbrake = in->is_action_pressed("jump") || touch.brake;
	if (drive_test_) {
		drive_t_ += dt;
		throttle = 1.0f;
		steer = drive_t_ > 2.0f ? 0.6f : 0.0f;
		handbrake = drive_t_ > 3.0f && drive_t_ < 3.8f;
	}
	const int ki = std::clamp(int(v.kind), 0, 2);
	const int gears = GEARS[ki];

	// Engine and gearbox. Each gear pulls hard low in its range and fades toward its
	// top; a shift cuts the drive for a moment, the way a real gearbox does.
	float sign = v.speed >= 0 ? 1.0f : -1.0f;
	float frac = std::min(1.0f, std::abs(v.speed) / s.max_speed);
	v.shift_cut = std::max(0.0f, v.shift_cut - dt);
	float gear_pull = 1.3f - 0.55f * float(v.gear - 1) / float(std::max(1, gears - 1));
	float pull = s.accel * gear_pull * (1.0f - 0.5f * frac * frac) * (v.shift_cut > 0 ? 0.1f : 1.0f);
	v.braking = false;
	if (throttle > 0.05f) {
		if (v.speed < -0.5f) { v.speed += s.accel * 2.5f * throttle * dt; v.braking = true; }
		else v.speed += pull * throttle * dt;
	} else if (throttle < -0.05f) {
		if (v.speed > 0.5f) { v.speed += s.accel * 2.5f * throttle * dt; v.braking = true; }
		else v.speed += s.accel * 0.6f * throttle * dt;
	} else {
		v.speed -= sign * std::min(std::abs(v.speed), 2.5f * dt);   // engine braking and rolling
	}
	if (handbrake) {
		// Locks the rear: slows less than full brakes, but the grip goes (see below).
		v.speed -= sign * std::min(std::abs(v.speed), 7.0f * dt);
		v.braking = true;
	}
	v.speed -= v.speed * 0.12f * dt;
	// Gravity along the slope: uphill slows, downhill speeds up.
	Vector3 f = forward(v.heading);
	float grade = world_->ground(v.pos.x + f.x, v.pos.z + f.z).y - world_->ground(v.pos.x, v.pos.z).y;
	v.speed -= std::clamp(grade, -0.6f, 0.6f) * 9.8f * 0.7f * dt;
	v.speed = std::clamp(v.speed, -s.max_speed * 0.35f, s.max_speed);
	// Crests and dips kick the springs.
	float bump = grade - v.last_grade;
	v.last_grade = grade;
	v.pitch_v += std::clamp(bump * std::abs(v.speed) * 0.35f, -1.5f, 1.5f);
	v.heave_v += std::clamp(std::abs(bump) * std::abs(v.speed) * 0.12f, 0.0f, 0.6f);

	// Gear changes and revs.
	float spd = std::abs(v.speed);
	if (v.speed < -0.5f) v.gear = 1;
	else if (v.gear < gears && spd > gear_top(v.kind, v.gear) * 0.94f && throttle > 0.05f) {
		v.gear++;
		v.shift_cut = v.kind == VehicleKind::Truck ? 0.38f : (v.kind == VehicleKind::Bike ? 0.12f : 0.22f);
	} else if (v.gear > 1 && spd < gear_top(v.kind, v.gear - 1) * 0.62f) {
		v.gear--;
	}
	float in_gear = std::clamp(spd / gear_top(v.kind, v.gear), 0.0f, 1.0f);
	float target_rpm = IDLE_RPM + (REDLINE[ki] - IDLE_RPM) * in_gear;
	if (v.gear == 1 && throttle > 0.05f) target_rpm = std::max(target_rpm, IDLE_RPM + (REDLINE[ki] - IDLE_RPM) * 0.45f * throttle);   // slipping the clutch
	if (v.shift_cut > 0) target_rpm *= 0.8f;
	v.rpm += (target_rpm - v.rpm) * std::min(1.0f, dt * (v.shift_cut > 0 ? 14.0f : 7.0f));
	v.load = v.shift_cut > 0 ? 0.0f : std::abs(throttle);

	// Steering, and the slide. The car turns; its momentum does not turn at once, so
	// part of it ends up sideways and the tyres scrub it away. The handbrake lets the
	// rear go: the nose swings and the car drifts.
	v.steer += (steer - v.steer) * std::min(1.0f, dt * 6.0f);
	float grip = 1.0f - 0.35f * frac;
	float yaw = s.turn * v.steer * std::clamp(v.speed / 5.0f, -1.0f, 1.0f) * grip;
	if (handbrake && spd > 4.0f) yaw *= 1.7f;
	v.heading -= yaw * dt;
	f = forward(v.heading);
	Vector3 right(-f.z, 0, f.x);
	v.lateral -= v.speed * yaw * dt * 0.85f;
	float hold = GRIP[ki] * (handbrake ? 0.22f : 1.0f) * (world_->is_water(v.pos.x, v.pos.z) ? 0.6f : 1.0f);
	v.lateral *= std::exp(-hold * dt);
	v.lateral = std::clamp(v.lateral, -(0.8f * spd + 1.0f), 0.8f * spd + 1.0f);
	// Sliding scrubs speed.
	v.speed -= sign * std::min(std::abs(v.speed), std::abs(v.lateral) * 0.25f * dt);
	float spin = (v.gear == 1 && throttle > 0.7f && spd < 6.0f && v.kind != VehicleKind::Truck) ? (6.0f - spd) * 0.6f : 0.0f;
	v.slip = std::abs(v.lateral) + (handbrake && spd > 2.0f ? spd * 0.35f : 0.0f) + spin;

	// Obstacles ahead (walls, trunks, rocks, other vehicles): stop, and take damage when fast.
	Vector3 step = f * v.speed * dt + right * v.lateral * dt;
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
		if (impact > 2.5f) {
			sound().crash(std::clamp(impact / 20.0f, 0.15f, 1.0f));
			cam_shake_ = std::max(cam_shake_, std::clamp(impact / 18.0f, 0.1f, 1.0f));
			v.pitch_v += sign * std::min(impact * 0.12f, 2.0f);
		}
		v.lateral *= 0.3f;
		if (impact > 7.0f) {
			v.health -= (impact - 7.0f) * 9.0f * (1.0f - armour_);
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
			sound().impact(1, !r->is_soldier());
			cam_shake_ = std::max(cam_shake_, r->is_soldier() ? 0.15f : 0.45f);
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
	bool firing = (in->is_action_pressed("fire") || touch.fire || touch.fire_held) && v.gun && !v.overheated && !player.is_dead() && !game.paused();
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
			// The same press must not put him straight back in: he now stands next
			// to the vehicle, so the check below would find it and enter again.
			interact = false;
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
			// A little more reach on a touch screen, where the DRIVE button is the only way in.
			float reach = vehicle_spec(v.kind).half_length + (touch.active ? 3.5f : 2.2f);
			if (d < reach && d < best && std::abs(feet.y - v.pos.y) < 2.5f) {
				best = d;
				nearby_ = int(i);
			}
		}
		if (nearby_ >= 0 && interact) enter(nearby_, game, player);
		// Say how to get in when he walks up to one.
		if (nearby_ >= 0 && nearby_ != hinted_ && current_ < 0)
			game.show_message(vformat(touch.active ? U("%s · tap DRIVE to get in") : U("%s · press E to get in"), vehicle_spec(list_[nearby_].kind).name), 2.5f);
		hinted_ = nearby_;
	}
	if (!fx_scaled_) {
		// Fewer dust puffs on the light presets (the software renderer pays for overdraw).
		fx_scaled_ = true;
		float w = std::clamp(game.quality().weather * 2.0f, 0.3f, 1.3f);
		for (Vehicle &v : list_) {
			if (v.dust) v.dust->set_amount(std::max(8, int(36 * w)));
		}
	}
	if (current_ >= 0) {
		const Vehicle &v = list_[current_];
		sound().set_engine(true, Sound::EngineKind(int(v.kind)), v.rpm, v.load, v.speed, v.slip);
	} else {
		sound().set_engine(false, Sound::EngineKind::Jeep, 0, 0, 0, 0);
	}
	// Wheels, springs, lights, dust and wrecks.
	for (int i = 0; i < int(list_.size()); i++) {
		Vehicle &v = list_[i];
		const VehicleSpec &s = vehicle_spec(v.kind);
		if (v.dead) {
			v.death_time += dt;
			effects(v, false);
			continue;
		}
		suspension(v, dt);
		effects(v, i == current_);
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
