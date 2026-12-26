#include "flyers.h"

#include "audio.h"
#include "effects.h"
#include "game.h"
#include "materials.h"
#include "player.h"
#include "world.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

//                                 name             drone  health speed span  radius points damage aggro
const FlyerSpec SPECS[FLYER_KINDS] = {
	{ "RED BIRD",                    false, 40.0f,  11.0f, 1.5f, 1.1f,  150,  0.0f,  0.0f },
	{ "CROW",                        false, 40.0f,  12.0f, 1.6f, 1.1f,  50,   6.0f,  45.0f },
	{ "HAWK",                        false, 50.0f,  17.0f, 2.1f, 1.25f, 80,   12.0f, 60.0f },
	{ "EAGLE",                       false, 120.0f, 15.0f, 2.9f, 1.5f,  110,  18.0f, 65.0f },
	{ "VULTURE",                     false, 160.0f, 8.0f,  3.1f, 1.6f,  90,   10.0f, 40.0f },
	{ "SCOUT DRONE",                 true,  60.0f,  9.0f,  0.9f, 0.8f,  60,   4.0f,  90.0f },
	{ "GUN DRONE",                   true,  120.0f, 10.0f, 1.2f, 0.9f,  100,  6.0f,  90.0f },
	{ "KAMIKAZE DRONE",              true,  50.0f,  22.0f, 1.0f, 0.8f,  90,   55.0f, 80.0f },
	{ "BOMBER DRONE",                true,  150.0f, 8.0f,  1.6f, 1.1f,  120,  0.0f,  70.0f },
	{ "HEAVY DRONE",                 true,  260.0f, 6.0f,  2.0f, 1.3f,  200,  0.0f,  110.0f },
};

constexpr float EDGE = WORLD_SIZE * 0.5f - 20.0f;

MeshInstance3D *part(Node3D *parent, const Ref<Mesh> &mesh, const Ref<Material> &mat, const Vector3 &pos, const Vector3 &scale = Vector3(1, 1, 1)) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(mesh);
	mi->set_material_override(mat);
	mi->set_position(pos);
	mi->set_scale(scale);
	mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	mi->set_visibility_range_end(380.0f);
	parent->add_child(mi);
	return mi;
}

Ref<Mesh> make_ball() {
	Ref<SphereMesh> m;
	m.instantiate();
	m->set_radius(0.5f);
	m->set_height(1.0f);
	m->set_radial_segments(10);
	m->set_rings(6);
	return m;
}

Ref<Mesh> make_box() {
	Ref<BoxMesh> m;
	m.instantiate();
	m->set_size(Vector3(1, 1, 1));
	return m;
}

Ref<Mesh> make_cone() {
	Ref<CylinderMesh> m;
	m.instantiate();
	m->set_top_radius(0.0f);
	m->set_bottom_radius(0.5f);
	m->set_height(1.0f);
	m->set_radial_segments(8);
	m->set_rings(1);
	return m;
}

// A flat panel in the XZ plane facing up: corners a b c d (leading root, leading tip,
// trailing tip, trailing root) with their places on the feather card.
Ref<Mesh> make_panel(const Vector3 &a, const Vector3 &b, const Vector3 &c, const Vector3 &d,
		const Vector2 &ua, const Vector2 &ub, const Vector2 &uc, const Vector2 &ud) {
	PackedVector3Array v, n;
	PackedVector2Array uv;
	PackedFloat32Array t;
	PackedInt32Array idx;
	const Vector3 p[4] = { a, b, c, d };
	const Vector2 q[4] = { ua, ub, uc, ud };
	for (int i = 0; i < 4; i++) {
		v.push_back(p[i]);
		n.push_back(Vector3(0, 1, 0));
		uv.push_back(q[i]);
		t.push_back(1);
		t.push_back(0);
		t.push_back(0);
		t.push_back(1);
	}
	// One side; the feather material draws both (culling off).
	const int tri[6] = { 0, 2, 1, 0, 3, 2 };
	for (int i : tri) idx.push_back(i);
	Array arr;
	arr.resize(Mesh::ARRAY_MAX);
	arr[Mesh::ARRAY_VERTEX] = v;
	arr[Mesh::ARRAY_NORMAL] = n;
	arr[Mesh::ARRAY_TANGENT] = t;
	arr[Mesh::ARRAY_TEX_UV] = uv;
	arr[Mesh::ARRAY_INDEX] = idx;
	Ref<ArrayMesh> m;
	m.instantiate();
	m->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arr);
	return m;
}

// Feathers from the card (tools/fetch_assets.py), tinted for the kind of bird.
Ref<Material> feather_material(const Color &tint, float glow) {
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, Materials::texture("res://assets/foliage/feathers_card.png"));
	m->set_albedo(tint);
	m->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
	m->set_alpha_scissor_threshold(0.5f);
	m->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	m->set_roughness(0.85f);
	m->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC);
	if (glow > 0) {
		m->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
		m->set_emission(tint * 0.5f);
		m->set_emission_energy_multiplier(glow);
	}
	return m;
}

Ref<Mesh> make_disc() {
	Ref<CylinderMesh> m;
	m.instantiate();
	m->set_top_radius(0.5f);
	m->set_bottom_radius(0.5f);
	m->set_height(1.0f);
	m->set_radial_segments(12);
	m->set_rings(1);
	return m;
}

} // namespace

const FlyerSpec &flyer_spec(FlyerKind k) { return SPECS[std::clamp(int(k), 0, FLYER_KINDS - 1)]; }

void Flyers::spawn(Node3D *parent, const World &world, int count, uint64_t seed) {
	parent_ = parent;
	world_ = &world;
	// One mesh of each shape, shared by every flyer (owned here, freed with the scene).
	ball_ = make_ball();
	box_ = make_box();
	disc_ = make_disc();
	cone_ = make_cone();
	// Unit panels; a bird scales them by its span. The card: inner wing u 0..0.5,
	// primaries u 0.5..0.92 v 0..0.5, tail u 0.5..1 v 0.5..1 (leading edges at v = 0).
	wing_in_ = make_panel(Vector3(0, 0, -0.1f), Vector3(0.46f, 0, -0.09f), Vector3(0.46f, 0, 0.13f), Vector3(0, 0, 0.17f),
			Vector2(0.01f, 0.0f), Vector2(0.49f, 0.0f), Vector2(0.49f, 0.92f), Vector2(0.01f, 0.92f));
	wing_out_ = make_panel(Vector3(0, 0, -0.09f), Vector3(0.5f, 0, -0.02f), Vector3(0.5f, 0, 0.19f), Vector3(0, 0, 0.14f),
			Vector2(0.505f, 0.03f), Vector2(0.93f, 0.03f), Vector2(0.93f, 0.52f), Vector2(0.505f, 0.52f));
	tail_ = make_panel(Vector3(-0.15f, 0, 0.2f), Vector3(0.15f, 0, 0.2f), Vector3(0.15f, 0, 0.5f), Vector3(-0.15f, 0, 0.5f),
			Vector2(0.64f, 0.51f), Vector2(0.86f, 0.51f), Vector2(0.86f, 0.99f), Vector2(0.64f, 0.99f));
	rng_ = Rng(seed * 7919u + 17u);
	list_.resize(std::max(0, count));
	for (size_t i = 0; i < list_.size(); i++) {
		// At least two red birds about at the start; the rest a mix of every kind.
		FlyerKind k = i < 2 ? FlyerKind::RedBird : (i - 2 < size_t(FLYER_KINDS - 1) ? FlyerKind(int(i - 2) % (FLYER_KINDS - 1) + 1) : pick_kind());
		Vector3 near(rng_.range(-EDGE, EDGE), 0, rng_.range(-EDGE, EDGE));
		make(list_[i], k, near);
	}
}

FlyerKind Flyers::pick_kind() {
	// A red bird one time in four; the other nine kinds share the rest.
	if (rng_.chance(0.25f)) return FlyerKind::RedBird;
	return FlyerKind(rng_.range_i(1, FLYER_KINDS - 1));
}

void Flyers::make(Flyer &f, FlyerKind kind, const Vector3 &near) {
	if (f.node) {
		f.node->queue_free();
		f.node = nullptr;
	}
	f.rotors.clear();
	f.wing_l = f.wing_r = nullptr;
	f.hand_l = f.hand_r = nullptr;
	const FlyerSpec &s = flyer_spec(kind);
	f.kind = kind;
	f.health = s.health;
	f.home = Vector3(std::clamp(near.x, -EDGE, EDGE), 0, std::clamp(near.z, -EDGE, EDGE));
	// Birds fly low and in tight circles, so they are close enough to see well.
	f.altitude = s.drone ? rng_.range(16.0f, 26.0f) : rng_.range(9.0f, 20.0f);
	if (kind == FlyerKind::Vulture || kind == FlyerKind::Eagle) f.altitude += 6.0f;
	if (kind == FlyerKind::RedBird) f.altitude = rng_.range(6.0f, 13.0f);
	f.orbit = s.drone ? rng_.range(18.0f, 45.0f) : rng_.range(10.0f, 24.0f);
	f.angle = rng_.range(0.0f, 6.283f);
	f.phase = rng_.range(0.0f, 6.283f);
	f.cooldown = rng_.range(3.0f, 8.0f);
	f.timer = 0;
	f.spin = 0;
	float ground = world_->ground(f.home.x, f.home.z).y;
	f.pos = f.home + Vector3(std::cos(f.angle) * f.orbit, ground + f.altitude, std::sin(f.angle) * f.orbit);
	f.vel = Vector3(-std::sin(f.angle), 0, std::cos(f.angle)) * s.speed;
	f.state = CRUISE;
	build_mesh(f);
}

void Flyers::build_mesh(Flyer &f) {
	const FlyerSpec &s = flyer_spec(f.kind);
	const float k = s.span;
	f.node = memnew(Node3D);
	parent_->add_child(f.node);
	f.node->set_global_position(f.pos);
	Node3D *n = f.node;
	if (!s.drone) {
		// A bird, facing -Z: a tapered body, neck and head with eyes and a beak, a
		// feathered tail fan and two feathered wings, each on a shoulder pivot with the
		// outer half on a wrist pivot, so the tips curl as it flaps.
		Color body, wing, head, beak(0.95f, 0.6f, 0.15f), belly;
		float chord = 1.0f, glow = 0.0f;
		switch (f.kind) {
			case FlyerKind::RedBird: body = Color(0.92f, 0.08f, 0.06f); wing = Color(1.0f, 0.12f, 0.08f); head = Color(0.95f, 0.12f, 0.08f); belly = Color(1.0f, 0.3f, 0.2f); glow = 0.8f; break;
			case FlyerKind::Crow: body = Color(0.06f, 0.06f, 0.07f); wing = Color(0.1f, 0.1f, 0.12f); head = body; belly = body; beak = Color(0.1f, 0.1f, 0.1f); break;
			case FlyerKind::Hawk: body = Color(0.45f, 0.29f, 0.16f); wing = Color(0.72f, 0.5f, 0.3f); head = Color(0.5f, 0.35f, 0.2f); belly = Color(0.85f, 0.78f, 0.62f); chord = 1.1f; break;
			case FlyerKind::Eagle: body = Color(0.24f, 0.16f, 0.1f); wing = Color(0.4f, 0.27f, 0.17f); head = Color(0.95f, 0.95f, 0.92f); belly = body; chord = 1.25f; break;
			default: body = Color(0.22f, 0.19f, 0.17f); wing = Color(0.3f, 0.26f, 0.23f); head = Color(0.85f, 0.55f, 0.5f); belly = body; beak = Color(0.75f, 0.7f, 0.55f); chord = 1.35f; break;
		}
		Ref<Material> mb = Materials::solid(body, 0.85f), mh = Materials::solid(head, 0.8f), mf = feather_material(wing, glow);
		// The red bird glows a little, so it is easy to tell from the others at a distance.
		if (f.kind == FlyerKind::RedBird) mb = Materials::glow(body, 0.9f);
		part(n, ball_, mb, Vector3(0, 0, -0.04f) * k, Vector3(0.16f, 0.15f, 0.34f) * k);                  // chest
		part(n, ball_, mb, Vector3(0, 0.01f, 0.13f) * k, Vector3(0.11f, 0.09f, 0.3f) * k);                 // back and rump
		part(n, ball_, Materials::solid(belly, 0.9f), Vector3(0, -0.035f, -0.05f) * k, Vector3(0.13f, 0.1f, 0.26f) * k);
		part(n, ball_, mh, Vector3(0, 0.035f, -0.2f) * k, Vector3(0.09f, 0.09f, 0.1f) * k);                // neck
		part(n, ball_, mh, Vector3(0, 0.06f, -0.27f) * k, Vector3(0.1f, 0.1f, 0.115f) * k);                // head
		MeshInstance3D *bk = part(n, cone_, Materials::solid(beak, 0.5f), Vector3(0, 0.05f, -0.345f) * k, Vector3(0.035f, 0.07f, 0.035f) * k);
		bk->set_rotation(Vector3(-1.6f, 0, 0));
		for (int side = -1; side <= 1; side += 2)
			part(n, ball_, Materials::solid(Color(0.02f, 0.02f, 0.02f), 0.15f), Vector3(side * 0.04f, 0.075f, -0.3f) * k, Vector3(0.018f, 0.018f, 0.018f) * k);
		part(n, tail_, mf, Vector3(0, 0.0f, 0.02f) * k, Vector3(k, k, k));
		for (int side = -1; side <= 1; side += 2) {
			Node3D *pivot = memnew(Node3D);
			pivot->set_position(Vector3(side * 0.05f, 0.04f, -0.06f) * k);
			n->add_child(pivot);
			part(pivot, wing_in_, mf, Vector3(), Vector3(side * k, k, k * chord));
			Node3D *hand = memnew(Node3D);
			hand->set_position(Vector3(side * 0.46f * k, 0, 0));
			pivot->add_child(hand);
			part(hand, wing_out_, mf, Vector3(), Vector3(side * k, k, k * chord));
			(side < 0 ? f.wing_l : f.wing_r) = pivot;
			(side < 0 ? f.hand_l : f.hand_r) = hand;
		}
		return;
	}
	// Drones: worn olive or grey bodies (Poly Haven paint and metal textures), a camera
	// on a gimbal under the nose, red and green lights on the arms and a faint blur
	// disc over each spinning rotor.
	const bool olive = f.kind == FlyerKind::GunDrone || f.kind == FlyerKind::BomberDrone || f.kind == FlyerKind::HeavyDrone;
	Ref<Material> dark = olive ? Ref<Material>(Materials::pbr_local("olive_paint", 3.0f, Color(0.8f, 0.85f, 0.75f), 0.6f, 0.3f))
							   : Ref<Material>(Materials::pbr_local("metal", 4.0f, Color(0.3f, 0.31f, 0.33f), 0.45f, 0.8f));
	Ref<Material> grey = Materials::pbr_local("metal", 6.0f, Color(0.55f, 0.57f, 0.6f), 0.5f, 0.7f);
	Ref<Material> rotor = Materials::solid(Color(0.08f, 0.08f, 0.08f), 0.5f);
	Ref<Material> eye = Materials::glow(Color(1.0f, 0.15f, 0.1f), 3.0f);
	Ref<StandardMaterial3D> blur;
	blur.instantiate();
	blur->set_albedo(Color(0.1f, 0.1f, 0.1f, 0.22f));
	blur->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	blur->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	auto rotors = [&](int count, float arm, float size) {
		for (int i = 0; i < count; i++) {
			float a = (float(i) + 0.5f) * 6.2832f / float(count);
			Vector3 tip(std::sin(a) * arm, 0.06f * k, std::cos(a) * arm);
			MeshInstance3D *bar = part(n, box_, dark, tip * 0.5f, Vector3(0.05f * k, 0.04f * k, arm));
			bar->set_rotation(Vector3(0, a, 0));
			part(n, disc_, grey, tip, Vector3(0.08f, 0.06f, 0.08f) * k);
			Node3D *r = memnew(Node3D);
			r->set_position(tip + Vector3(0, 0.05f * k, 0));
			n->add_child(r);
			part(r, box_, rotor, Vector3(), Vector3(size, 0.01f * k, 0.05f * k));
			f.rotors.push_back(r);
			part(n, disc_, blur, tip + Vector3(0, 0.05f * k, 0), Vector3(size, 0.004f * k, size));
			part(n, ball_, Materials::glow(std::sin(a) > 0 ? Color(1.0f, 0.1f, 0.05f) : Color(0.1f, 1.0f, 0.2f), 4.0f), tip + Vector3(0, -0.02f * k, 0), Vector3(0.035f, 0.035f, 0.035f) * k);
		}
	};
	auto gimbal = [&](float z, float y) {
		part(n, ball_, grey, Vector3(0, y, z) * k, Vector3(0.11f, 0.1f, 0.11f) * k);
		part(n, ball_, Materials::solid(Color(0.05f, 0.08f, 0.12f), 0.05f), Vector3(0, y, z - 0.045f) * k, Vector3(0.05f, 0.05f, 0.03f) * k);
	};
	switch (f.kind) {
		case FlyerKind::KamikazeDrone: {
			// A small fixed-wing drone with a warhead nose.
			MeshInstance3D *body = part(n, disc_, dark, Vector3(), Vector3(0.16f, 0.9f, 0.16f) * k);
			body->set_rotation(Vector3(1.5708f, 0, 0));
			part(n, ball_, Materials::glow(Color(1.0f, 0.3f, 0.1f), 2.5f), Vector3(0, 0, -0.46f) * k, Vector3(0.17f, 0.17f, 0.22f) * k);
			part(n, box_, grey, Vector3(0, 0, 0.05f) * k, Vector3(1.0f, 0.03f, 0.2f) * k);
			part(n, box_, grey, Vector3(0, 0.1f, 0.4f) * k, Vector3(0.03f, 0.22f, 0.14f) * k);
			Node3D *prop = memnew(Node3D);
			prop->set_position(Vector3(0, 0, 0.47f) * k);
			n->add_child(prop);
			MeshInstance3D *blade = part(prop, box_, rotor, Vector3(), Vector3(0.36f, 0.04f, 0.01f) * k);
			(void)blade;
			f.rotors.push_back(prop);
			break;
		}
		case FlyerKind::HeavyDrone:
			part(n, box_, dark, Vector3(), Vector3(0.6f, 0.22f, 0.7f) * k);
			part(n, box_, grey, Vector3(0, -0.16f, 0) * k, Vector3(0.4f, 0.1f, 0.4f) * k);
			for (int side = -1; side <= 1; side += 2) {
				MeshInstance3D *pod = part(n, disc_, grey, Vector3(side * 0.36f, -0.12f, -0.05f) * k, Vector3(0.1f, 0.5f, 0.1f) * k);
				pod->set_rotation(Vector3(1.5708f, 0, 0));
			}
			part(n, ball_, eye, Vector3(0, -0.02f, -0.36f) * k, Vector3(0.12f, 0.08f, 0.04f) * k);
			rotors(6, 0.75f * k, 0.5f * k);
			gimbal(-0.3f, -0.15f);
			break;
		case FlyerKind::BomberDrone:
			part(n, box_, dark, Vector3(), Vector3(0.5f, 0.18f, 0.5f) * k);
			part(n, ball_, Materials::solid(Color(0.32f, 0.35f, 0.22f)), Vector3(0, -0.2f, 0) * k, Vector3(0.18f, 0.18f, 0.34f) * k);
			part(n, ball_, eye, Vector3(0, 0, -0.26f) * k, Vector3(0.08f, 0.06f, 0.03f) * k);
			rotors(4, 0.62f * k, 0.46f * k);
			gimbal(-0.24f, -0.12f);
			break;
		case FlyerKind::GunDrone:
			part(n, box_, dark, Vector3(), Vector3(0.42f, 0.16f, 0.48f) * k);
			part(n, box_, grey, Vector3(0, -0.12f, -0.18f) * k, Vector3(0.05f, 0.05f, 0.45f) * k);
			part(n, ball_, eye, Vector3(0, 0.02f, -0.25f) * k, Vector3(0.08f, 0.06f, 0.03f) * k);
			rotors(4, 0.55f * k, 0.42f * k);
			gimbal(-0.2f, -0.11f);
			for (int sx = -1; sx <= 1; sx += 2) part(n, box_, grey, Vector3(sx * 0.16f, -0.16f, 0) * k, Vector3(0.02f, 0.02f, 0.42f) * k);   // skids
			break;
		default:   // scout
			part(n, ball_, Materials::solid(Color(0.85f, 0.86f, 0.88f), 0.5f), Vector3(), Vector3(0.34f, 0.14f, 0.4f) * k);
			part(n, ball_, Materials::glow(Color(0.2f, 0.7f, 1.0f), 3.0f), Vector3(0, -0.05f, -0.18f) * k, Vector3(0.1f, 0.1f, 0.06f) * k);
			rotors(4, 0.48f * k, 0.36f * k);
			gimbal(-0.14f, -0.08f);
			break;
	}
}

void Flyers::steer(Flyer &f, const Vector3 &target, float speed, float dt, float turn) {
	Vector3 d = target - f.pos;
	float len = d.length();
	Vector3 want = len > 0.01f ? d / len * speed : Vector3();
	f.vel = f.vel.lerp(want, std::min(1.0f, dt * turn));
}

void Flyers::gather(const Vector3 &eye, const Vector3 &forward, bool attack) {
	Vector3 fwd(forward.x, 0, forward.z);
	fwd = fwd.length() > 0.01f ? fwd.normalized() : Vector3(0, 0, -1);
	Vector3 side(-fwd.z, 0, fwd.x);
	list_.resize(std::max<size_t>(list_.size(), FLYER_KINDS));
	for (int i = 0; i < int(list_.size()); i++) {
		FlyerKind k = FlyerKind(i % FLYER_KINDS);
		float x = (float(i % FLYER_KINDS) - 4.5f) * 4.0f;
		Vector3 p = eye + fwd * (26.0f + 3.0f * float(i / FLYER_KINDS)) + side * x + Vector3(0, 4.0f + (i % 2) * 2.5f, 0);
		make(list_[i], k, p);
		Flyer &f = list_[i];
		f.pos = p;
		f.home = Vector3(p.x, 0, p.z);
		f.orbit = 0.5f;
		f.altitude = p.y - world_->ground(p.x, p.z).y;
		f.cooldown = attack ? 2.0f + float(i) : 1e9f;   // for a picture they only hover
		f.vel = side * 0.5f;
		if (f.node) f.node->set_global_position(p);
	}
}

void Flyers::debug_attacker(const Vector3 &eye, const Vector3 &forward) {
	Vector3 fwd(forward.x, 0, forward.z);
	fwd = fwd.length() > 0.01f ? fwd.normalized() : Vector3(0, 0, -1);
	Vector3 side(-fwd.z, 0, fwd.x);
	// Well off the crosshair (about 60 degrees right), so auto-aim has to turn onto it.
	Vector3 p = eye + fwd * 14.0f + side * 24.0f + Vector3(0, 9.0f, 0);
	for (Flyer &f : list_) {
		if (f.node) f.node->set_visible(false);
		f.state = GONE;
		f.respawn = 1e9f;
	}
	Flyer &f = list_[0];
	make(f, FlyerKind::GunDrone, p);
	f.pos = p;
	f.altitude = p.y - world_->ground(p.x, p.z).y;
	f.state = ATTACK;
	f.timer = 0;
	f.cooldown = 1.5f;
	if (f.node) f.node->set_global_position(p);
}

bool Flyers::nearest(const Vector3 &from, Vector3 &out) const {
	float best = 1e9f;
	for (const Flyer &f : list_) {
		if (f.state == FALLING || f.state == GONE) continue;
		float d = f.pos.distance_to(from);
		if (d < best) {
			best = d;
			out = f.pos;
		}
	}
	return best < 1e8f;
}

bool Flyers::attacking_drone(int index, Vector3 &pos, const char **name) const {
	if (index < 0 || index >= int(list_.size())) return false;
	const Flyer &f = list_[index];
	const FlyerSpec &s = flyer_spec(f.kind);
	if (!s.drone || f.state != ATTACK || !f.node) return false;
	pos = f.pos;
	if (name) *name = s.name;
	return true;
}

int Flyers::alive() const {
	int n = 0;
	for (const Flyer &f : list_) n += (f.state != FALLING && f.state != GONE) ? 1 : 0;
	return n;
}

int Flyers::ray_hit(const Vector3 &a, const Vector3 &b, Vector3 &at) const {
	Vector3 ab = b - a;
	float len2 = ab.length_squared();
	if (len2 < 1e-6f) return -1;
	int best = -1;
	float best_t = 2.0f;
	for (int i = 0; i < int(list_.size()); i++) {
		const Flyer &f = list_[i];
		if (f.state == FALLING || f.state == GONE) continue;
		float t = std::clamp((f.pos - a).dot(ab) / len2, 0.0f, 1.0f);
		Vector3 p = a + ab * t;
		float r = flyer_spec(f.kind).radius;
		if (p.distance_squared_to(f.pos) < r * r && t < best_t) {
			best_t = t;
			best = i;
			at = p;
		}
	}
	return best;
}

void Flyers::damage(int index, float amount, ZamaGame &game, Player &player) {
	if (index < 0 || index >= int(list_.size())) return;
	Flyer &f = list_[index];
	if (f.state == FALLING || f.state == GONE) return;
	const FlyerSpec &s = flyer_spec(f.kind);
	game.effects().spark(f.pos, !s.drone);
	if (s.drone) sound().armour_hit(f.pos);
	f.health -= amount;
	if (f.health <= 0) {
		kill(f, game, player, true);
	} else if (f.state == CRUISE && s.aggro > 0) {
		// Hit but not down: it comes for him.
		f.state = ATTACK;
		f.timer = 0;
	}
}

void Flyers::blast(const Vector3 &at, float radius, float damage_amount, bool by_player, ZamaGame &game, Player &player) {
	for (Flyer &f : list_) {
		if (f.state == FALLING || f.state == GONE) continue;
		float d = f.pos.distance_to(at);
		if (d > radius + flyer_spec(f.kind).radius) continue;
		f.health -= damage_amount * std::clamp(1.0f - d / (radius + 1.0f), 0.3f, 1.0f);
		if (f.health <= 0) kill(f, game, player, by_player);
	}
}

void Flyers::kill(Flyer &f, ZamaGame &game, Player &player, bool by_player) {
	const FlyerSpec &s = flyer_spec(f.kind);
	f.state = FALLING;
	f.timer = 0;
	f.vel = f.vel * 0.4f + Vector3(0, s.drone ? -2.0f : 1.0f, 0);
	if (s.drone) {
		sound().explosion(f.pos);
		game.effects().spark(f.pos, false);
	} else {
		sound().tone(1500.0f, 0.12f, 0.12f, Sound::Wave::Triangle, 700.0f);
	}
	if (!by_player) return;
	if (s.drone) drones_down_++;
	if (f.kind == FlyerKind::RedBird) {
		// The friendly red bird: bonus points and health.
		game.add_score(s.points, f.pos, Color(1.0f, 0.35f, 0.3f));
		player.heal(40.0f);
		sound().pickup(true);
		game.show_message(vformat(U("RED BIRD · +%d POINTS · +40 HEALTH"), s.points), 2.0f);
	} else {
		game.add_score(s.points, f.pos, Color(1.0f, 0.82f, 0.3f));
		game.show_message(vformat(U("%s DOWN · +%d"), s.name, s.points), 1.5f);
	}
}

void Flyers::step(float dt, ZamaGame &game, Player &player) {
	if (list_.empty() || !world_) return;
	const Vector3 me = player.get_global_position();
	const Vector3 eye = player.eye_position();
	const bool alive_player = !player.is_dead();
	if (hint_ > 0) {
		hint_ -= dt;
		if (hint_ <= 0) game.show_message(U("Red birds give points and health · other birds and drones attack you · shooting them is optional"), 5.0f);
	}
	PhysicsDirectSpaceState3D *space = parent_->get_world_3d()->get_direct_space_state();
	auto clear_to = [&](const Vector3 &from, const Vector3 &to) {
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from, to, LAYER_WORLD);
		return space->intersect_ray(q).is_empty();
	};
	if (!birds_placed_) {
		// The birds start round the sniper (30 to 80 m off), not all over the map.
		birds_placed_ = true;
		for (Flyer &f : list_) {
			if (flyer_spec(f.kind).drone || f.state != CRUISE || f.orbit < 1.0f) continue;
			float a = rng_.range(0.0f, 6.283f), r = rng_.range(30.0f, 80.0f);
			make(f, f.kind, me + Vector3(std::cos(a) * r, 0, std::sin(a) * r));
		}
	}
	for (Flyer &f : list_) {
		const FlyerSpec &s = flyer_spec(f.kind);
		if (f.state == GONE) {
			f.respawn -= dt;
			if (f.respawn <= 0) {
				// A new one comes in from out of sight; birds from nearer than drones.
				FlyerKind k = pick_kind();
				float a = rng_.range(0.0f, 6.283f), r = flyer_spec(k).drone ? rng_.range(110.0f, 190.0f) : rng_.range(45.0f, 85.0f);
				make(f, k, me + Vector3(std::cos(a) * r, 0, std::sin(a) * r));
			}
			continue;
		}
		f.phase += dt;
		f.cooldown -= dt;
		f.timer += dt;
		float ground = world_->ground(f.pos.x, f.pos.z).y;
		if (f.state == FALLING) {
			f.vel.y -= GRAVITY * dt;
			f.spin += dt * 9.0f;
			f.pos += f.vel * dt;
			if (f.pos.y <= ground + 0.2f || f.timer > 8.0f) {
				f.state = GONE;
				f.respawn = rng_.range(10.0f, 18.0f);
				if (f.node) f.node->set_visible(false);
				if (s.drone) game.effects().spark(Vector3(f.pos.x, ground + 0.3f, f.pos.z), false);
				continue;
			}
		} else {
			const float dist = f.pos.distance_to(eye);
			const bool can_attack = alive_player && s.aggro > 0 && dist < s.aggro;
			if (f.state == CRUISE) {
				// Circles its home, which drifts slowly; drones drift towards the sniper.
				f.angle += dt * s.speed / std::max(8.0f, f.orbit) * (f.kind == FlyerKind::RedBird ? 1.4f : 1.0f);
				if (s.drone && alive_player && dist < s.aggro * 1.8f) f.home = f.home.lerp(Vector3(me.x, 0, me.z), std::min(1.0f, dt * 0.08f));
				// Birds keep near him as he moves: a home more than 45 m off drifts back in.
				if (!s.drone && flat_dist(f.home, me) > 45.0f) f.home = f.home.lerp(Vector3(me.x, 0, me.z), std::min(1.0f, dt * 0.05f));
				Vector3 target = f.home + Vector3(std::cos(f.angle) * f.orbit, ground + f.altitude, std::sin(f.angle) * f.orbit);
				target.y = world_->ground(target.x, target.z).y + f.altitude;
				if (f.kind == FlyerKind::RedBird) target += Vector3(std::sin(f.phase * 2.3f) * 4.0f, std::sin(f.phase * 3.1f) * 2.0f, std::cos(f.phase * 1.7f) * 4.0f);
				steer(f, target, s.speed, dt, 1.5f);
				if (can_attack && f.cooldown <= 0) {
					if (clear_to(f.pos, eye)) {
						f.state = ATTACK;
						f.timer = 0;
						if (!s.drone) sound().tone(f.kind == FlyerKind::Crow ? 520.0f : 1900.0f, 0.35f, 0.1f, Sound::Wave::Saw, f.kind == FlyerKind::Crow ? 380.0f : 1200.0f);
					} else {
						f.cooldown = 2.0f;
					}
				}
			} else if (f.state == ATTACK) {
				if (!can_attack && f.timer > 1.0f) {
					f.state = RETREAT;
					f.timer = 0;
				} else if (!s.drone || f.kind == FlyerKind::KamikazeDrone) {
					// Birds and the kamikaze drone dive straight at him.
					Vector3 aim = eye + Vector3(0, -0.2f, 0);
					steer(f, aim, s.speed * 1.45f, dt, 3.0f);
					if (f.pos.distance_to(aim) < 1.7f) {
						if (f.kind == FlyerKind::KamikazeDrone) {
							f.health = 0;
							f.state = FALLING;
							f.timer = 0;
							game.explosion(f.pos, 4.5f, s.damage, false, KILL_EXPLOSION);
							f.state = GONE;
							f.respawn = rng_.range(12.0f, 20.0f);
							if (f.node) f.node->set_visible(false);
							continue;
						}
						player.damage(s.damage, f.pos);
						sound().tone(900.0f, 0.15f, 0.12f, Sound::Wave::Square, 500.0f);
						f.state = RETREAT;
						f.timer = 0;
						f.cooldown = rng_.range(6.0f, 11.0f);
					} else if (f.timer > 9.0f) {
						f.state = RETREAT;
						f.timer = 0;
						f.cooldown = 4.0f;
					}
				} else {
					// Drones hold off at a distance and height, and shoot or bomb.
					Vector3 from_me = f.pos - me;
					from_me.y = 0;
					float standoff = f.kind == FlyerKind::HeavyDrone ? 45.0f : (f.kind == FlyerKind::BomberDrone ? 3.0f : 28.0f);
					Vector3 flat = from_me.length() > 0.5f ? from_me.normalized() : Vector3(1, 0, 0);
					Vector3 spot = me + flat * standoff;
					spot.y = world_->ground(spot.x, spot.z).y + f.altitude;
					// Slide round him a little so it is not a sitting duck.
					spot += Vector3(-flat.z, 0, flat.x) * std::sin(f.phase * 0.5f) * 8.0f;
					steer(f, spot, s.speed, dt, 1.2f);
					if (f.cooldown <= 0 && dist < s.aggro && clear_to(f.pos, eye)) {
						switch (f.kind) {
							case FlyerKind::BomberDrone:
								if (flat_dist(f.pos, me) < 10.0f) {
									Vector3 drop = me + Vector3(rng_.range(-3.0f, 3.0f), 0, rng_.range(-3.0f, 3.0f));
									game.enemy_rocket(f.pos + Vector3(0, -0.4f, 0), world_->ground(drop.x, drop.z));
									f.cooldown = rng_.range(5.0f, 7.0f);
								}
								break;
							case FlyerKind::HeavyDrone:
								game.enemy_rocket(f.pos + Vector3(0, -0.3f, 0), player.chest_position());
								f.cooldown = rng_.range(6.0f, 9.0f);
								break;
							default: {
								// Scout: single shots; gun drone: short bursts (one hit roll each).
								int shots = f.kind == FlyerKind::GunDrone ? 3 : 1;
								float hit = std::clamp(1.0f - dist / 120.0f, 0.2f, 0.75f) * (player.is_moving() ? 0.7f : 1.0f) * (player.is_crouched() ? 0.8f : 1.0f);
								for (int i = 0; i < shots; i++) {
									Vector3 to = player.chest_position();
									bool hits = rng_.chance(hit);
									if (!hits) to += Vector3(rng_.range(-2.0f, 2.0f), rng_.range(-0.5f, 1.5f), rng_.range(-2.0f, 2.0f));
									game.effects().tracer(f.pos, to, true);
									if (hits) player.damage(s.damage, f.pos);
								}
								sound().enemy_shot(f.pos);
								f.cooldown = f.kind == FlyerKind::GunDrone ? rng_.range(2.5f, 3.5f) : rng_.range(3.5f, 5.0f);
								break;
							}
						}
					}
				}
			} else if (f.state == RETREAT) {
				Vector3 away = f.pos - me;
				away.y = 0;
				away = away.length() > 0.5f ? away.normalized() : Vector3(0, 0, 1);
				Vector3 target = f.pos + away * 20.0f;
				target.y = world_->ground(target.x, target.z).y + f.altitude + 6.0f;
				steer(f, target, s.speed, dt, 2.0f);
				if (f.timer > 4.0f) {
					f.state = CRUISE;
					f.home = Vector3(f.pos.x, 0, f.pos.z) - Vector3(std::cos(f.angle) * f.orbit, 0, std::sin(f.angle) * f.orbit);
				}
			}
			f.pos += f.vel * dt;
			// Keep above the ground and inside the world.
			float floor = world_->ground(f.pos.x, f.pos.z).y + (f.state == ATTACK ? 1.0f : 6.0f);
			if (f.pos.y < floor) {
				f.pos.y = floor;
				f.vel.y = std::max(0.0f, f.vel.y);
			}
			f.pos.x = std::clamp(f.pos.x, -EDGE, EDGE);
			f.pos.z = std::clamp(f.pos.z, -EDGE, EDGE);
			f.home.x = std::clamp(f.home.x, -EDGE + f.orbit, EDGE - f.orbit);
			f.home.z = std::clamp(f.home.z, -EDGE + f.orbit, EDGE - f.orbit);
			// Now and then a red bird chirps when he is near.
			if (f.kind == FlyerKind::RedBird && dist < 45.0f && std::fmod(f.phase, 4.0f) < dt)
				sound().tone(2600.0f, 0.08f, 0.05f * (1.0f - dist / 45.0f), Sound::Wave::Sine, 3400.0f);
		}
		if (!f.node) continue;
		// Pose: face where it flies; birds bank into turns and flap, drones tilt.
		Vector3 v = f.vel;
		if (v.length() > 0.2f) {
			Vector3 fwd = v.normalized();
			Vector3 up(0, 1, 0);
			if (std::abs(fwd.dot(up)) > 0.98f) up = Vector3(0, 0, 1);
			Basis b = Basis::looking_at(fwd, up);
			if (s.drone && f.kind != FlyerKind::KamikazeDrone) {
				// Multirotors stay level and lean a little into the way they move.
				Vector3 flat(fwd.x, 0, fwd.z);
				b = flat.length() > 0.1f ? Basis::looking_at(flat.normalized(), Vector3(0, 1, 0)) : f.node->get_global_basis();
				b = b * Basis(Vector3(1, 0, 0), -std::min(0.35f, v.length() * 0.02f));
			}
			if (f.state == FALLING) b = b * Basis(Vector3(0, 0, 1), f.spin) * Basis(Vector3(1, 0, 0), f.spin * 0.4f);
			f.node->set_global_transform(Transform3D(b, f.pos));
		} else {
			f.node->set_global_position(f.pos);
		}
		if (f.wing_l && f.wing_r) {
			// Big birds glide with slow beats; small ones flap fast.
			float rate = f.kind == FlyerKind::Vulture || f.kind == FlyerKind::Eagle ? 4.0f : (f.kind == FlyerKind::RedBird ? 16.0f : 10.0f);
			float amp = f.state == FALLING ? 0.2f : (f.state == ATTACK ? 0.25f : 0.6f);
			float glide = (f.kind == FlyerKind::Vulture || f.kind == FlyerKind::Eagle) && std::sin(f.phase * 0.7f) > 0.2f ? 0.15f : 1.0f;
			float a = std::sin(f.phase * rate) * amp * glide;
			f.wing_l->set_rotation(Vector3(0, 0, -a));
			f.wing_r->set_rotation(Vector3(0, 0, a));
			// The wing tips lag the beat a little, so the wing bends like a real one.
			float c = std::sin(f.phase * rate - 0.7f) * amp * glide * 0.6f;
			if (f.hand_l) f.hand_l->set_rotation(Vector3(0, 0, -c));
			if (f.hand_r) f.hand_r->set_rotation(Vector3(0, 0, c));
		}
		for (Node3D *r : f.rotors) {
			if (f.kind == FlyerKind::KamikazeDrone) r->set_rotation(Vector3(0, 0, f.phase * 60.0f));
			else r->set_rotation(Vector3(0, f.phase * 55.0f, 0));
		}
	}
}

} // namespace zama
