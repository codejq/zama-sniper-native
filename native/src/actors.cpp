#include "actors.h"
#include "props.h"

#include "humans.h"
#include "materials.h"
#include "player.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/capsule_mesh.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

namespace {

// Meshes shared by every robot / civilian (one GPU buffer each).
struct MeshCache {
	Ref<BoxMesh> plate_chest, plate_back, plate_pelvis, plate_shoulder, plate_thigh, plate_shin, visor, gun, gun_mag;
	Ref<SphereMesh> helmet, core;
	Ref<CylinderMesh> antenna;
	Ref<CapsuleMesh> civ_body;   // fallback when the models are missing
	Ref<SphereMesh> civ_head;
	Ref<CapsuleShape3D> robot_shape, soldier_shape, civ_shape, dog_shape, robot_crouch, soldier_crouch;
	Ref<CapsuleMesh> dog_body, dog_leg, dog_tail;
	Ref<BoxMesh> dog_head, dog_snout, dog_ear;
	Ref<SphereMesh> dog_nose;
	// Built once, each merged into one mesh (a surface per material): the soldiers'
	// helmet, plate carrier, belt and rucksack, and the carbine everyone carries.
	Ref<Mesh> soldier_helmet, soldier_vest, soldier_belt, soldier_pack, carbine;
	bool ready = false;
};

Ref<BoxMesh> box(const Vector3 &size) {
	Ref<BoxMesh> b;
	b.instantiate();
	b->set_size(size);
	return b;
}

MeshCache &meshes() {
	static MeshCache m;
	if (m.ready) return m;
	m.plate_chest = box(Vector3(0.44f, 0.32f, 0.12f));
	m.plate_back = box(Vector3(0.38f, 0.42f, 0.2f));
	m.plate_pelvis = box(Vector3(0.38f, 0.16f, 0.28f));
	m.plate_shoulder = box(Vector3(0.18f, 0.09f, 0.2f));
	m.plate_thigh = box(Vector3(0.16f, 0.3f, 0.18f));
	m.plate_shin = box(Vector3(0.13f, 0.3f, 0.14f));
	m.visor = box(Vector3(0.2f, 0.055f, 0.04f));
	m.gun = box(Vector3(0.62f, 0.09f, 0.07f));
	m.gun_mag = box(Vector3(0.07f, 0.14f, 0.05f));
	m.helmet.instantiate();
	m.helmet->set_radius(0.155f);
	m.helmet->set_height(0.34f);
	m.helmet->set_radial_segments(16);
	m.helmet->set_rings(8);
	m.core.instantiate();
	m.core->set_radius(0.035f);
	m.core->set_height(0.07f);
	m.antenna.instantiate();
	m.antenna->set_top_radius(0.006f);
	m.antenna->set_bottom_radius(0.01f);
	m.antenna->set_height(0.5f);
	m.antenna->set_radial_segments(5);
	m.civ_body.instantiate();
	m.civ_body->set_radius(0.26f);
	m.civ_body->set_height(1.35f);
	m.civ_head.instantiate();
	m.civ_head->set_radius(0.13f);
	m.civ_head->set_height(0.26f);
	m.robot_shape.instantiate();
	m.robot_shape->set_radius(0.65f);
	m.robot_shape->set_height(3.2f);
	m.dog_shape.instantiate();
	m.dog_shape->set_radius(0.22f);
	m.dog_shape->set_height(0.64f);
	m.dog_body.instantiate();
	m.dog_body->set_radius(0.145f);
	m.dog_body->set_height(0.74f);
	m.dog_leg.instantiate();
	m.dog_leg->set_radius(0.042f);
	m.dog_leg->set_height(0.36f);
	m.dog_tail.instantiate();
	m.dog_tail->set_radius(0.028f);
	m.dog_tail->set_height(0.26f);
	m.dog_head = box(Vector3(0.17f, 0.16f, 0.18f));
	m.dog_snout = box(Vector3(0.1f, 0.085f, 0.15f));
	m.dog_ear = box(Vector3(0.03f, 0.11f, 0.07f));
	m.dog_nose.instantiate();
	m.dog_nose->set_radius(0.022f);
	m.dog_nose->set_height(0.044f);
	m.soldier_shape.instantiate();
	m.soldier_shape->set_radius(0.35f);
	m.soldier_shape->set_height(1.8f);
	m.soldier_crouch.instantiate();
	m.soldier_crouch->set_radius(0.35f);
	m.soldier_crouch->set_height(1.2f);
	m.robot_crouch.instantiate();
	m.robot_crouch->set_radius(0.65f);
	m.robot_crouch->set_height(2.15f);
	m.civ_shape.instantiate();
	m.civ_shape->set_radius(0.28f);
	m.civ_shape->set_height(1.7f);
	m.ready = true;
	return m;
}

// Kit for the soldiers and the enemy carbine, built from simple shapes in body space
// around the bone they hang on, then merged. Cloth parts use the Poly Haven weave.
MeshInstance3D *kit_part(Node3D *root, const Ref<Mesh> &mesh, const Ref<Material> &mat, const Vector3 &pos, const Vector3 &scale = Vector3(1, 1, 1), const Vector3 &rot = Vector3()) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(mesh);
	mi->set_material_override(mat);
	mi->set_position(pos);
	mi->set_rotation(rot);
	mi->set_scale(scale);
	root->add_child(mi);
	return mi;
}

Ref<Mesh> merged(Node3D *root) {
	Ref<Mesh> m = props::merge(root);
	memdelete(root);
	return m;
}

Ref<Material> canvas() { return Materials::pbr_local("cloth", 9.0f, Color(0.4f, 0.38f, 0.27f), 0.95f); }

Ref<Mesh> build_helmet() {
	// A combat helmet with a cloth cover: dome, flared rim, side rails and a front mount.
	Node3D *r = memnew(Node3D);
	Ref<Material> cover = Materials::pbr_local("cloth", 11.0f, Color(0.36f, 0.4f, 0.26f), 0.92f);
	Ref<Material> dark = Materials::metal(Color(0.08f, 0.08f, 0.08f));
	Ref<SphereMesh> dome;
	dome.instantiate();
	dome->set_radius(0.158f);
	dome->set_height(0.316f);
	dome->set_is_hemisphere(true);
	dome->set_radial_segments(20);
	dome->set_rings(8);
	kit_part(r, dome, cover, Vector3(0, 0, 0), Vector3(1.0f, 0.84f, 1.1f));
	Ref<CylinderMesh> rim;
	rim.instantiate();
	rim->set_top_radius(0.157f);
	rim->set_bottom_radius(0.17f);
	rim->set_height(0.026f);
	rim->set_radial_segments(20);
	rim->set_rings(1);
	kit_part(r, rim, cover, Vector3(0, -0.006f, 0), Vector3(1.0f, 1.0f, 1.1f));
	Ref<BoxMesh> rail = box(Vector3(0.014f, 0.028f, 0.13f));
	kit_part(r, rail, dark, Vector3(0.158f, 0.035f, 0));
	kit_part(r, rail, dark, Vector3(-0.158f, 0.035f, 0));
	kit_part(r, box(Vector3(0.05f, 0.05f, 0.02f)), dark, Vector3(0, 0.085f, 0.16f), Vector3(1, 1, 1), Vector3(-0.45f, 0, 0));
	kit_part(r, box(Vector3(0.24f, 0.012f, 0.012f)), dark, Vector3(0, 0.025f, -0.17f));   // band at the back
	return merged(r);
}

Ref<Mesh> build_vest() {
	// Plate carrier: front and back plates, cummerbund, shoulder straps, three magazine
	// pouches, a pouch and radio on the sides with a whip antenna.
	Node3D *r = memnew(Node3D);
	Ref<Material> cloth = canvas();
	Ref<Material> dark = Materials::metal(Color(0.07f, 0.07f, 0.07f));
	kit_part(r, box(Vector3(0.36f, 0.3f, 0.055f)), cloth, Vector3(0, 1.3f, 0.145f));
	kit_part(r, box(Vector3(0.34f, 0.34f, 0.055f)), cloth, Vector3(0, 1.3f, -0.145f));
	for (int sx = -1; sx <= 1; sx += 2) {
		kit_part(r, box(Vector3(0.05f, 0.17f, 0.26f)), cloth, Vector3(sx * 0.18f, 1.22f, 0));
		kit_part(r, box(Vector3(0.075f, 0.035f, 0.32f)), cloth, Vector3(sx * 0.11f, 1.475f, 0));
	}
	Ref<BoxMesh> pouch = box(Vector3(0.078f, 0.12f, 0.05f));
	for (int i = -1; i <= 1; i++) {
		kit_part(r, pouch, cloth, Vector3(i * 0.095f, 1.22f, 0.195f));
		kit_part(r, box(Vector3(0.082f, 0.02f, 0.056f)), cloth, Vector3(i * 0.095f, 1.285f, 0.195f));   // flap
	}
	kit_part(r, box(Vector3(0.22f, 0.07f, 0.03f)), cloth, Vector3(0, 1.39f, 0.185f));   // admin pouch
	kit_part(r, box(Vector3(0.07f, 0.13f, 0.08f)), cloth, Vector3(0.215f, 1.22f, -0.06f));
	kit_part(r, box(Vector3(0.06f, 0.15f, 0.05f)), dark, Vector3(-0.21f, 1.25f, -0.1f));  // radio
	Ref<CylinderMesh> whip;
	whip.instantiate();
	whip->set_top_radius(0.003f);
	whip->set_bottom_radius(0.006f);
	whip->set_height(0.42f);
	whip->set_radial_segments(4);
	whip->set_rings(1);
	kit_part(r, whip, dark, Vector3(-0.22f, 1.52f, -0.11f), Vector3(1, 1, 1), Vector3(0.12f, 0, 0));
	return merged(r);
}

Ref<Mesh> build_belt() {
	Node3D *r = memnew(Node3D);
	Ref<Material> cloth = canvas();
	kit_part(r, box(Vector3(0.39f, 0.065f, 0.29f)), cloth, Vector3(0, 0.98f, 0));
	kit_part(r, box(Vector3(0.08f, 0.1f, 0.06f)), cloth, Vector3(0.19f, 0.93f, 0.06f));
	kit_part(r, box(Vector3(0.08f, 0.1f, 0.06f)), cloth, Vector3(-0.19f, 0.93f, 0.06f));
	kit_part(r, box(Vector3(0.14f, 0.09f, 0.06f)), cloth, Vector3(0, 0.95f, -0.16f));   // dump pouch
	return merged(r);
}

Ref<Mesh> build_carbine() {
	Node3D *g = build_gun_mesh(Gun::Carbine, false);
	Ref<Mesh> m = props::merge(g);
	memdelete(g);
	return m;
}

MeshInstance3D *mesh(const Ref<Mesh> &mesh, const Ref<Material> &mat) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(mesh);
	mi->set_material_override(mat);
	return mi;
}

Ref<Material> mood_material(RobotState s) {
	switch (s) {
		case RobotState::Patrol: return Materials::glow(Color(0.2f, 0.87f, 1.0f), 6.0f);
		case RobotState::Suspicious:
		case RobotState::Search: return Materials::glow(Color(1.0f, 0.69f, 0.13f), 6.0f);
		case RobotState::Engage: return Materials::glow(Color(1.0f, 0.16f, 0.1f), 7.0f);
		default: return Materials::solid(Color(0.05f, 0.05f, 0.05f));
	}
}

void play(AnimationPlayer *ap, StringName &current, const char *name, float speed_scale, float delta) {
	StringName n(name);
	if (n != current) {
		if (ap->has_animation(n)) ap->play(n, 0.25);
		current = n;
	}
	ap->set_speed_scale(speed_scale);
	ap->advance(delta);
}

// Civilians wear everyday clothes (the browser game's palettes: bright shirts,
// jeans and chinos, trainers) and their faces uncovered, with hair. Some women wear
// long skirts; children often wear shorts.
Color hex(uint32_t v) { return Color(((v >> 16) & 255) / 255.0f, ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f); }

Outfit civilian_outfit(Rng &rng, bool female, bool child) {
	static const uint32_t SHIRTS[] = { 0xe8504a, 0xf2a93b, 0x4fb3e8, 0x6cc26a, 0xf4e04d, 0xd66fc8, 0x49c9b8, 0xffffff, 0xf08a5d, 0x8a7ff0, 0x3b5f9a, 0x9a3b3b };
	static const uint32_t PANTS[] = { 0x2f4a78, 0x3b3b3b, 0x6b5a45, 0x8a9bb0, 0x5a6b3a, 0xb8a27a };
	static const uint32_t SKIRTS[] = { 0x2f4a78, 0x7a2f4a, 0x3b3b3b, 0x4a6b8a, 0x8a6b3a };
	static const uint32_t SHOES[] = { 0x2b2b2b, 0xe8e8e8, 0x6b3a22, 0x3a4a8a };
	static const uint32_t HAIR[] = { 0x1a1410, 0x2e1f14, 0x4a3020, 0x6b4a2a, 0x8a6a3a, 0xb08a50, 0x3a3a3a };
	auto pick = [&](const uint32_t *list, int n) { return hex(list[rng.range_i(0, n - 1)]); };
	Outfit o;
	o.skin = rng.range(0.8f, 1.25f);
	o.shirt = pick(SHIRTS, 12) * 0.85f;
	o.pants = pick(PANTS, 6);
	o.shoes = pick(SHOES, 4);
	o.head_cover = false;
	o.hair = pick(HAIR, 7) * 0.8f;
	o.long_hair = female;
	o.long_sleeves = rng.chance(child ? 0.3f : 0.5f);   // t-shirt or long-sleeved shirt
	o.long_pants = !(child && rng.chance(0.5f));        // children: shorts half the time
	if (female && !child && rng.chance(0.35f)) {
		o.pants = pick(SKIRTS, 5);                       // a long skirt
		o.robe = true;
	}
	return o;
}

} // namespace

void attach_vest(Skeleton3D *sk, const Ref<Material> &cloth) {
	MeshCache &m = meshes();
	if (!sk) return;
	if (m.soldier_vest.is_null()) m.soldier_vest = build_vest();
	if (m.soldier_belt.is_null()) m.soldier_belt = build_belt();
	MeshInstance3D *vest = mesh(m.soldier_vest, cloth);
	humans::attach(sk, "spine_03", vest, Transform3D());
	MeshInstance3D *belt = mesh(m.soldier_belt, cloth);
	humans::attach(sk, "pelvis", belt, Transform3D());
}

void actors_clear_cache() {
	MeshCache &m = meshes();
	m = MeshCache();
	humans::clear();
	props::clear();
}

// ---------------------------------------------------------------------------
// Robot: the animated human frame in plate metal, scaled to 1.8x, wearing armour
// plates, a helmet with a glowing visor, a backpack with an antenna, and a carbine.
// Armour rides on the skeleton's bones, so it moves with the animation.
// ---------------------------------------------------------------------------
void Robot::setup(int p_squad, const Vector3 &p_spawn, uint64_t seed, EnemyKind p_kind) {
	MeshCache &m = meshes();
	squad = p_squad;
	spawn = p_spawn;
	target = p_spawn;
	kind = p_kind;
	scale = kind == EnemyKind::Soldier ? 1.0f : ROBOT_SCALE;
	rng = Rng(seed);
	think_timer = rng.range(0.0f, 1.0f); // spread thinking across frames
	fire_timer = rng.range(0.5f, 1.5f);
	flanker = rng.chance(0.35f);
	side = rng.chance(0.5f) ? 1.0f : -1.0f;
	set_collision_layer(LAYER_ROBOT);
	set_collision_mask(LAYER_WORLD);
	set_floor_max_angle(0.9f);

	shape_ = memnew(CollisionShape3D);
	shape_->set_shape(is_soldier() ? m.soldier_shape : m.robot_shape);
	shape_->set_position(Vector3(0, is_soldier() ? 0.9f : 1.6f, 0));
	add_child(shape_);

	visual_ = memnew(Node3D);
	visual_->set_scale(Vector3(scale, scale, scale));
	add_child(visual_);

	Ref<Material> dark = Materials::metal(Color(0.09f, 0.09f, 0.1f));
	Node3D *body = nullptr;
	Ref<Material> plate;
	if (is_soldier()) {
		// Fatigues, gloves, boots, and a balaclava: soldiers' faces are covered too.
		Outfit o;
		o.camo = true;
		// Woodland camouflage: olive, brown and near-black blotches.
		o.camo_a = Color(0.3f, 0.32f, 0.2f);
		o.camo_b = Color(0.3f, 0.25f, 0.17f);
		o.camo_c = Color(0.1f, 0.1f, 0.08f);
		o.shirt = Color(0.3f, 0.32f, 0.22f);
		o.pants = Color(0.3f, 0.32f, 0.22f);
		o.shoes = Color(0.12f, 0.1f, 0.08f);
		o.gloves = Color(0.1f, 0.1f, 0.09f);
		o.gloves_on = true;
		o.wrap_a = Color(0.12f, 0.13f, 0.1f);
		body = humans::create(false, o);
		plate = Materials::solid(Color(0.26f, 0.28f, 0.19f), 0.85f);
	} else {
		Ref<Material> frame = Materials::pbr("metal", 4.0f, Color(0.32f, 0.34f, 0.36f), 0.4f, 0.9f);
		plate = Materials::pbr("metal", 2.0f, Color(0.42f, 0.45f, 0.36f), 0.5f, 0.6f);
		body = humans::create(false, Outfit(), false, frame);
	}
	Ref<Material> mood = mood_material(RobotState::Patrol);

	if (!body) {
		// Fallback without the model files: a plain armoured block.
		MeshInstance3D *mi = mesh(m.plate_back, plate);
		mi->set_scale(Vector3(1.4f, 4.0f, 1.6f));
		mi->set_position(Vector3(0, 0.9f, 0));
		visual_->add_child(mi);
		return;
	}
	body->set_rotation(Vector3(0, 3.14159265f, 0)); // the model faces +Z
	visual_->add_child(body);
	Skeleton3D *sk = humans::skeleton(body);
	if (!is_soldier()) {
		for (int i = 0; i < sk->get_child_count(); i++) {
			if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(sk->get_child(i))) {
				if (mi->get_name() == StringName("Eyes")) mi->set_visible(false); // behind the visor
			}
		}
	}
	auto at = [&](const char *bone, const Ref<Mesh> &mm, const Ref<Material> &mat, const Vector3 &pos, const Basis &b = Basis(), bool glow = false) {
		MeshInstance3D *mi = mesh(mm, mat);
		humans::attach(sk, bone, mi, Transform3D(b, pos));
		if (glow) {
			mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			glow_parts_.push_back(mi);
		}
		return mi;
	};
	if (is_soldier()) {
		// Helmet, plate carrier, a pouch belt and a rucksack.
		if (m.soldier_helmet.is_null()) {
			m.soldier_helmet = build_helmet();
			m.soldier_vest = build_vest();
			m.soldier_belt = build_belt();
			m.soldier_pack = props::rucksack();
		}
		auto kit = [&](const char *bone, const Ref<Mesh> &mm, const Transform3D &xf, const Ref<Material> &mat = Ref<Material>()) {
			MeshInstance3D *mi = memnew(MeshInstance3D);
			mi->set_mesh(mm);
			if (mat.is_valid()) mi->set_material_override(mat);
			humans::attach(sk, bone, mi, xf);
			return mi;
		};
		kit("Head", m.soldier_helmet, Transform3D(Basis().scaled(Vector3(0.95f, 0.95f, 0.95f)), Vector3(0, 1.64f, -0.012f)));
		kit("spine_03", m.soldier_vest, Transform3D());
		kit("pelvis", m.soldier_belt, Transform3D());
		if (m.soldier_pack.is_valid()) {
			// The MakeHuman rucksack: back panel at its origin, straps towards +Z.
			MeshInstance3D *pack = kit("spine_03", m.soldier_pack, Transform3D(Basis().scaled(Vector3(0.82f, 0.8f, 0.82f)), Vector3(0, 1.27f, -0.38f)),
					Materials::pbr_local("cloth", 9.0f, Color(0.3f, 0.32f, 0.22f), 0.95f));
			pack->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
		}
	} else {
		// Head: armoured helmet and visor.
		at("Head", m.helmet, plate, Vector3(0, 1.69f, 0.0f), Basis().scaled(Vector3(1.0f, 1.0f, 1.12f)));
		at("Head", m.visor, mood, Vector3(0, 1.705f, 0.168f), Basis(), true);
		// Torso: chest plate with a glowing core, backpack power unit with an antenna.
		at("spine_03", m.plate_chest, plate, Vector3(0, 1.33f, 0.11f));
		at("spine_03", m.core, mood, Vector3(0.11f, 1.38f, 0.18f), Basis(), true);
		at("spine_03", m.plate_back, dark, Vector3(0, 1.3f, -0.2f));
		at("spine_03", m.antenna, dark, Vector3(0.12f, 1.72f, -0.24f));
		at("spine_03", m.core, mood, Vector3(0.12f, 1.98f, -0.24f), Basis().scaled(Vector3(0.4f, 0.4f, 0.4f)), true);
		at("pelvis", m.plate_pelvis, dark, Vector3(0, 0.98f, 0));
		// Shoulders and legs (the body's left side is +X, it faces +Z).
		at("upperarm_l", m.plate_shoulder, plate, Vector3(0.26f, 1.5f, 0));
		at("upperarm_r", m.plate_shoulder, plate, Vector3(-0.26f, 1.5f, 0));
		at("thigh_l", m.plate_thigh, plate, Vector3(0.1f, 0.68f, 0.04f));
		at("thigh_r", m.plate_thigh, plate, Vector3(-0.1f, 0.68f, 0.04f));
		at("calf_l", m.plate_shin, plate, Vector3(0.11f, 0.3f, 0.06f));
		at("calf_r", m.plate_shin, plate, Vector3(-0.11f, 0.3f, 0.06f));
	}
	// Carbine in the right hand, along the arm (forward once the arms come up to aim):
	// the same model the sniper picks up, its muzzle (-Z) turned out along the arm (-X).
	if (m.carbine.is_null()) m.carbine = build_carbine();
	if (m.carbine.is_valid() && m.carbine->get_surface_count() > 0) {
		MeshInstance3D *gun = memnew(MeshInstance3D);
		gun->set_mesh(m.carbine);
		humans::attach(sk, "hand_r", gun, Transform3D(Basis(Vector3(0, 1, 0), 1.5708f).scaled(Vector3(0.74f, 0.74f, 0.74f)), Vector3(-0.8f, 1.4f, 0.0f)));
		gun_parts_.push_back(gun);
	} else {
		gun_parts_.push_back(at("hand_r", m.gun, dark, Vector3(-0.86f, 1.40f, 0.0f)));
		gun_parts_.push_back(at("hand_r", m.gun_mag, dark, Vector3(-0.8f, 1.31f, 0.0f)));
	}

	anim_ = humans::add_animator(body);
	apply_mood();
}

void Robot::make_commander() {
	commander = true;
	health = 260.0f;
	// A gold crest over the helmet and a thin gold beam, so it can be picked out at range.
	Ref<CylinderMesh> crest;
	crest.instantiate();
	crest->set_top_radius(0.0f);
	crest->set_bottom_radius(0.16f);
	crest->set_height(0.32f);
	crest->set_radial_segments(4);
	MeshInstance3D *c = memnew(MeshInstance3D);
	c->set_mesh(crest);
	c->set_material_override(Materials::glow(Color(1.0f, 0.78f, 0.2f), 2.4f));
	c->set_position(Vector3(0, 2.15f * scale, 0));
	c->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(c);
	Ref<CylinderMesh> beam;
	beam.instantiate();
	beam->set_top_radius(0.02f);
	beam->set_bottom_radius(0.05f);
	beam->set_height(14.0f);
	beam->set_radial_segments(5);
	MeshInstance3D *b = memnew(MeshInstance3D);
	b->set_mesh(beam);
	b->set_material_override(Materials::glow(Color(1.0f, 0.75f, 0.2f), 1.2f));
	b->set_position(Vector3(0, 2.3f * scale + 7.0f, 0));
	b->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(b);
	beacon_ = b;
}

void Robot::make_boss(float size, float hp) {
	boss = true;
	health = hp;
	scale = size;
	if (visual_) visual_->set_scale(Vector3(size, size, size));
	Ref<CapsuleShape3D> cap;
	cap.instantiate();
	cap->set_radius(0.36f * size);
	cap->set_height(1.8f * size);
	if (shape_) {
		shape_->set_shape(cap);
		shape_->set_position(Vector3(0, 0.9f * size, 0));
	}
	// A red crown light: the Warlord is seen coming.
	MeshInstance3D *c = memnew(MeshInstance3D);
	Ref<CylinderMesh> crest;
	crest.instantiate();
	crest->set_top_radius(0.0f);
	crest->set_bottom_radius(0.4f);
	crest->set_height(0.7f);
	crest->set_radial_segments(6);
	c->set_mesh(crest);
	c->set_material_override(Materials::glow(Color(1.0f, 0.2f, 0.1f), 3.0f));
	c->set_position(Vector3(0, 2.0f * size, 0));
	c->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(c);
}

void Robot::drop_gun() {
	for (Node3D *g : gun_parts_) g->set_visible(false);
}

Vector3 Robot::gun() const {
	return get_global_transform().xform(Vector3(-0.2f, 1.3f, -0.5f) * scale);
}

void Robot::set_state(RobotState s) {
	state = s;
	apply_mood();
}

void Robot::apply_mood() {
	if (shown_mood_ == state) return;
	shown_mood_ = state;
	Ref<Material> m = mood_material(state);
	for (GeometryInstance3D *g : glow_parts_) g->set_material_override(m);
}

bool Robot::take_hit(float height_on_body, float damage) {
	if (!alive()) return false;
	health -= damage;
	if (health <= 0) {
		if (beacon_) beacon_->set_visible(false);
		set_state(RobotState::Dead);
		set_collision_layer(0);
		set_collision_mask(LAYER_WORLD);
		return true;
	}
	return false;
}

// Crouched (in cover) the hitbox shrinks to the crouching body, so cover really hides it.
void Robot::set_crouched(bool c) {
	if (c == crouched_ || !shape_ || boss) return;
	crouched_ = c;
	MeshCache &m = meshes();
	if (is_soldier()) {
		shape_->set_shape(c ? m.soldier_crouch : m.soldier_shape);
		shape_->set_position(Vector3(0, c ? 0.6f : 0.9f, 0));
	} else {
		shape_->set_shape(c ? m.robot_crouch : m.robot_shape);
		shape_->set_position(Vector3(0, c ? 1.075f : 1.6f, 0));
	}
}

void Robot::animate(float delta, float speed) {
	if (!visual_) return;
	if (anim_) {
		if (state == RobotState::Dead) {
			dead_time += delta;
			play(anim_, anim_name_, "Death01", 0.8f, delta);
			return;
		}
		// Gait from the speed in body lengths, so robots and soldiers stride alike.
		float s = speed / scale;
		set_crouched(hunkered && s <= 4.0f);
		if (s > 4.0f) play(anim_, anim_name_, "Sprint", s / 5.5f, delta);
		else if (s > 1.9f) play(anim_, anim_name_, hunkered ? "Crouch_Fwd" : "Jog_Fwd", s / 2.2f, delta);
		else if (s > 0.3f) play(anim_, anim_name_, hunkered ? "Crouch_Fwd" : "Walk", s / 1.1f, delta);
		else if (hunkered) play(anim_, anim_name_, "Crouch_Idle", 1.0f, delta);
		else play(anim_, anim_name_, state == RobotState::Engage ? "Pistol_Aim_Neutral" : "Idle", 1.0f, delta);
		return;
	}
	if (state == RobotState::Dead) {
		dead_time += delta;
		float t = std::min(1.0f, dead_time / 0.5f);
		visual_->set_rotation(Vector3(-1.45f * t * t, 0, 0));
		return;
	}
	walk_phase_ += speed * delta * 3.2f;
	visual_->set_position(Vector3(0, std::abs(std::sin(walk_phase_)) * 0.06f * std::min(1.0f, speed / 3.0f), 0));
}

// ---------------------------------------------------------------------------
// Civilian
// ---------------------------------------------------------------------------
void Civilian::setup(int p_home, const Vector3 &p_spawn, uint64_t seed, CivKind p_kind) {
	MeshCache &m = meshes();
	home = p_home;
	target = p_spawn;
	kind = p_kind;
	rng = Rng(seed);
	think_timer = rng.range(0.0f, 1.0f);
	talker = kind == CivKind::Adult && rng.chance(0.35f);
	scale = kind == CivKind::Child ? rng.range(0.55f, 0.72f) : 1.0f;
	set_collision_layer(LAYER_CIVILIAN);
	set_collision_mask(LAYER_WORLD);

	CollisionShape3D *cs = memnew(CollisionShape3D);
	if (kind == CivKind::Dog) {
		cs->set_shape(m.dog_shape);
		cs->set_position(Vector3(0, 0.32f, 0));
	} else {
		cs->set_shape(m.civ_shape);
		cs->set_position(Vector3(0, 0.85f * scale, 0));
		cs->set_scale(Vector3(scale, scale, scale));
	}
	add_child(cs);

	visual_ = memnew(Node3D);
	add_child(visual_);
	if (kind == CivKind::Dog) {
		build_dog();
		return;
	}
	visual_->set_scale(Vector3(scale, scale, scale));
	bool female = rng.chance(0.5f);
	Node3D *body = humans::create(female, civilian_outfit(rng, female, kind == CivKind::Child));
	if (body) {
		body->set_rotation(Vector3(0, 3.14159265f, 0)); // the models face +Z
		visual_->add_child(body);
		anim_ = humans::add_animator(body);
		if (anim_) anim_->seek(rng.range(0.0f, 2.0f), true); // not everyone in step
		return;
	}
	MeshInstance3D *b = mesh(m.civ_body, Materials::solid(Color(0.75f, 0.7f, 0.6f)));
	b->set_position(Vector3(0, 0.75f, 0));
	visual_->add_child(b);
	MeshInstance3D *h = mesh(m.civ_head, Materials::solid(Color(0.9f, 0.9f, 0.88f)));
	h->set_position(Vector3(0, 1.55f, 0));
	visual_->add_child(h);
}

// A medium-sized dog from simple shapes (about 0.55 m at the shoulder): body, chest,
// head with a snout and ears, a tail, and four legs swinging from hip pivots.
// Faces -Z like every other actor.
void Civilian::build_dog() {
	MeshCache &m = meshes();
	static const uint32_t COATS[] = { 0x8a5a2e, 0xd9b27a, 0x2a2420, 0xf0e6d6, 0x6b4a33 };
	Color coat = hex(COATS[rng.range_i(0, 4)]);
	Color patch = rng.chance(0.5f) ? coat : hex(COATS[rng.range_i(0, 4)]);
	Ref<Material> fur = Materials::solid(coat, 0.95f);
	Ref<Material> fur2 = Materials::solid(patch, 0.95f);
	Ref<Material> dark = Materials::solid(Color(0.06f, 0.05f, 0.05f), 0.6f);
	float size = rng.range(0.85f, 1.15f);
	visual_->set_scale(Vector3(size, size, size));
	auto part = [&](Node3D *parent, const Ref<Mesh> &mm, const Ref<Material> &mat, const Vector3 &pos, const Vector3 &rot = Vector3(), const Vector3 &sc = Vector3(1, 1, 1)) {
		MeshInstance3D *mi = mesh(mm, mat);
		mi->set_position(pos);
		mi->set_rotation(rot);
		mi->set_scale(sc);
		parent->add_child(mi);
		return mi;
	};
	part(visual_, m.dog_body, fur, Vector3(0, 0.42f, 0.04f), Vector3(1.5708f, 0, 0));                // body along Z
	part(visual_, m.dog_body, fur2, Vector3(0, 0.45f, -0.2f), Vector3(1.5708f, 0, 0), Vector3(1.08f, 0.45f, 1.12f)); // chest
	part(visual_, m.dog_leg, fur, Vector3(0, 0.53f, -0.3f), Vector3(-0.75f, 0, 0), Vector3(2.2f, 0.55f, 2.2f)); // neck
	dog_head_ = memnew(Node3D);
	dog_head_->set_position(Vector3(0, 0.6f, -0.4f));
	visual_->add_child(dog_head_);
	part(dog_head_, m.dog_head, fur, Vector3(0, 0.04f, 0));
	part(dog_head_, m.dog_snout, fur2, Vector3(0, -0.025f, -0.14f));
	part(dog_head_, m.dog_nose, dark, Vector3(0, 0.0f, -0.215f));
	part(dog_head_, m.dog_ear, fur2, Vector3(-0.095f, 0.05f, 0.03f), Vector3(0, 0, -0.25f)); // floppy ears
	part(dog_head_, m.dog_ear, fur2, Vector3(0.095f, 0.05f, 0.03f), Vector3(0, 0, 0.25f));
	part(dog_head_, m.dog_nose, dark, Vector3(-0.045f, 0.065f, -0.09f), Vector3(), Vector3(0.5f, 0.5f, 0.5f)); // eyes
	part(dog_head_, m.dog_nose, dark, Vector3(0.045f, 0.065f, -0.09f), Vector3(), Vector3(0.5f, 0.5f, 0.5f));
	dog_tail_ = memnew(Node3D);
	dog_tail_->set_position(Vector3(0, 0.48f, 0.38f));
	visual_->add_child(dog_tail_);
	part(dog_tail_, m.dog_tail, fur, Vector3(0, 0.1f, 0.06f), Vector3(-0.6f, 0, 0));
	const Vector3 hips[4] = { Vector3(-0.085f, 0.36f, -0.22f), Vector3(0.085f, 0.36f, -0.22f), Vector3(-0.085f, 0.36f, 0.26f), Vector3(0.085f, 0.36f, 0.26f) };
	for (const Vector3 &h : hips) {
		Node3D *pivot = memnew(Node3D);
		pivot->set_position(h);
		visual_->add_child(pivot);
		part(pivot, m.dog_leg, fur, Vector3(0, -0.17f, 0));
		part(pivot, m.dog_nose, dark, Vector3(0, -0.345f, -0.025f), Vector3(), Vector3(1.9f, 0.7f, 2.4f)); // paw
		dog_legs_.push_back(pivot);
	}
}

void Civilian::animate_dog(float delta, float speed) {
	if (state == CivilianState::Dead) {
		dead_time += delta;
		float t = std::min(1.0f, dead_time / 0.4f);
		visual_->set_rotation(Vector3(0, 0, 1.45f * t)); // falls on its side
		return;
	}
	walk_phase_ += delta * (speed > 0.2f ? 3.0f + speed * 2.6f : 0.0f);
	float swing = std::min(0.75f, speed * 0.3f);
	// Diagonal pairs move together (trot).
	const float phase[4] = { 0.0f, 3.14159f, 3.14159f, 0.0f };
	for (size_t i = 0; i < dog_legs_.size(); i++) dog_legs_[i]->set_rotation(Vector3(std::sin(walk_phase_ + phase[i]) * swing, 0, 0));
	time_ += delta;
	if (dog_tail_) dog_tail_->set_rotation(Vector3(0, std::sin(time_ * (state == CivilianState::Wander ? 9.0f : 3.0f)) * 0.6f, 0));
	if (dog_head_) dog_head_->set_rotation(Vector3(speed > 0.2f ? 0.1f : std::sin(time_ * 0.7f) * 0.15f, std::sin(time_ * 0.4f) * 0.3f, 0));
	visual_->set_position(Vector3(0, std::abs(std::sin(walk_phase_)) * 0.03f * std::min(1.0f, speed / 2.0f), 0));
	// Hiding: lie down low.
	if (state == CivilianState::Hide) {
		for (Node3D *l : dog_legs_) l->set_rotation(Vector3(1.2f * (l->get_position().z < 0 ? -1.0f : 1.0f), 0, 0));
		visual_->set_position(Vector3(0, -0.22f, 0));
	}
}

void Civilian::kill() {
	if (!alive()) return;
	state = CivilianState::Dead;
	set_collision_layer(0);
}

void Civilian::animate(float delta, float speed) {
	if (!visual_) return;
	if (kind == CivKind::Dog) {
		animate_dog(delta, speed);
		return;
	}
	speed /= scale; // children take shorter strides
	if (anim_) {
		if (state == CivilianState::Dead) {
			dead_time += delta;
			play(anim_, anim_name_, "Death01", 1.0f, delta);
		} else if (state == CivilianState::Hide) play(anim_, anim_name_, "Crouch_Idle", 1.0f, delta);
		else if (speed > 3.0f) play(anim_, anim_name_, "Sprint", speed / 5.6f, delta);
		else if (speed > 0.3f) play(anim_, anim_name_, "Walk", speed / 1.35f, delta);
		else play(anim_, anim_name_, talker ? "Idle_Talking" : "Idle", 1.0f, delta);
		return;
	}
	if (state == CivilianState::Dead) {
		dead_time += delta;
		float t = std::min(1.0f, dead_time / 0.4f);
		visual_->set_rotation(Vector3(1.5f * t, 0, 0));
		return;
	}
	walk_phase_ += speed * delta * 4.0f;
	visual_->set_position(Vector3(0, std::abs(std::sin(walk_phase_)) * 0.05f * std::min(1.0f, speed / 2.0f), 0));
}

} // namespace zama
