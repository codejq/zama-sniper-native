#include "player.h"

#include "actors.h"
#include "game.h"
#include "humans.h"
#include "materials.h"
#include "audio.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_joypad_button.hpp>
#include <godot_cpp/classes/input_event_joypad_motion.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

namespace {
// Movement, from the browser game (world/src/player/body.ts).
struct StanceSpec { float height, eye, walk, run; };
constexpr StanceSpec STANCES[3] = {
	{ 1.8f, 1.64f, 3.3f, 8.6f },   // stand
	{ 1.2f, 1.08f, 1.9f, 1.9f },   // crouch
	{ 0.55f, 0.36f, 0.85f, 0.85f } // prone
};
constexpr float BODY_GRAVITY = 19.0f, JUMP_SPEED = 5.2f;
constexpr float STAMINA_DRAIN = 16.0f, STAMINA_REGEN = 11.0f;
// Looking (world/src/core/controls.ts, game.ts).
constexpr float BASE_FOV = 72.0f;
constexpr float MOUSE_SENS = 0.0022f, TOUCH_SENS = 0.0045f;
constexpr float KEY_TURN_SPEED = 2.1f, KEY_LOOK_SPEED = 1.3f;   // radians per second
constexpr float PAD_TURN_SPEED = 3.0f, PAD_LOOK_SPEED = 2.0f;
// Ballistics (world/src/player/ballistics.ts).
constexpr float MUZZLE_VELOCITY = 820.0f, BULLET_GRAVITY = 9.81f, ZERO_RANGE = 100.0f, MAX_FLIGHT = 2.2f;
constexpr float ZOOMS[3] = { 4.0f, 8.0f, 12.0f };
// Resupply: a round every 4 s while the rifle holds fewer than 10 in all; health back after 60 s.
constexpr float RESUPPLY_EVERY = 4.0f, HEALTH_DELAY = 8.0f, HEALTH_RATE = 5.0f;
constexpr int RESUPPLY_FLOOR = 10;

float hashf(float x) { return std::fmod(std::sin(x * 127.1f) * 43758.5453f, 1.0f); }
float value_noise(float t, float seed) {
	float i = std::floor(t), f = t - i;
	float a = std::abs(hashf(i + seed * 17.0f)), b = std::abs(hashf(i + 1.0f + seed * 17.0f));
	f = f * f * (3.0f - 2.0f * f);
	return a + (b - a) * f;
}

// ---- Bone helpers for posing the first-person arms (skeleton space) ----
void set_bone_global_basis(Skeleton3D *sk, int bone, const Basis &b) {
	int parent = sk->get_bone_parent(bone);
	Basis pb = parent >= 0 ? sk->get_bone_global_pose(parent).basis : Basis();
	Basis local = pb.inverse() * b;
	sk->set_bone_pose_rotation(bone, local.get_rotation_quaternion());
}
void rotate_bone(Skeleton3D *sk, int bone, const Basis &rotation) {
	set_bone_global_basis(sk, bone, rotation * sk->get_bone_global_pose(bone).basis);
}
void aim_bone(Skeleton3D *sk, int bone, const Vector3 &from_dir, const Vector3 &to_dir) {
	if (from_dir.length_squared() < 1e-8f || to_dir.length_squared() < 1e-8f) return;
	rotate_bone(sk, bone, Basis(Quaternion(from_dir.normalized(), to_dir.normalized())));
}
Basis frame(const Vector3 &f, const Vector3 &s) {
	Vector3 x = f.normalized();
	Vector3 z = x.cross(s).normalized();
	Vector3 y = z.cross(x);
	return Basis(x, y, z); // columns
}

// Two-bone IK: bends the arm so the wrist reaches `target`, the elbow towards
// `pole`, then turns the hand so its fingers point along `fingers` with the index
// side towards `index_side`, and curls the fingers round the grip.
void pose_arm(Skeleton3D *sk, const char *side, const Vector3 &target, const Vector3 &pole,
		const Vector3 &fingers, const Vector3 &index_side, float curl) {
	String sfx = String("_") + side;
	int upper = sk->find_bone("upperarm" + sfx), lower = sk->find_bone("lowerarm" + sfx), hand = sk->find_bone("hand" + sfx);
	if (upper < 0 || lower < 0 || hand < 0) return;
	Vector3 S = sk->get_bone_global_pose(upper).origin;
	Vector3 E = sk->get_bone_global_pose(lower).origin;
	Vector3 H = sk->get_bone_global_pose(hand).origin;
	float a = (E - S).length(), b = (H - E).length();
	Vector3 d = target - S;
	float dl = std::clamp(d.length(), 0.05f, (a + b) * 0.995f);
	Vector3 dn = d.normalized();
	float cos_a = std::clamp((a * a + dl * dl - b * b) / (2.0f * a * dl), -1.0f, 1.0f);
	Vector3 p = (pole - dn * pole.dot(dn)).normalized();
	Vector3 elbow = S + (dn * cos_a + p * std::sqrt(1.0f - cos_a * cos_a)) * a;
	Vector3 wrist = S + dn * dl;
	aim_bone(sk, upper, E - S, elbow - S);
	Vector3 E2 = sk->get_bone_global_pose(lower).origin;
	aim_bone(sk, lower, sk->get_bone_global_pose(hand).origin - E2, wrist - E2);

	// Hand: measure its current finger and knuckle directions, then turn it onto the target frame.
	auto origin = [&](const char *name) {
		int i = sk->find_bone(String(name) + sfx);
		return i >= 0 ? sk->get_bone_global_pose(i).origin : sk->get_bone_global_pose(hand).origin;
	};
	Vector3 hp = sk->get_bone_global_pose(hand).origin;
	Vector3 f0 = origin("middle_01") - hp;
	Vector3 s0 = origin("index_01") - origin("pinky_01");
	Basis from = frame(f0, s0), to = frame(fingers, index_side);
	rotate_bone(sk, hand, to * from.transposed());

	// Curl: rotate each finger joint about the knuckle line, towards the palm.
	Vector3 knuckles = (origin("index_01") - origin("pinky_01")).normalized();
	Vector3 palm_dir = (origin("middle_01") - hp).normalized();
	const char *fingers_names[] = { "index", "middle", "ring", "pinky" };
	const float sign = String(side) == "r" ? 1.0f : -1.0f;
	for (const char *fname : fingers_names) {
		const float bend[3] = { curl * 0.9f, curl * 1.1f, curl * 0.7f };
		for (int j = 0; j < 3; j++) {
			int bi = sk->find_bone(vformat("%s_0%d%s", fname, j + 1, sfx));
			if (bi < 0) continue;
			rotate_bone(sk, bi, Basis(knuckles * sign, bend[j]));
		}
	}
	int thumb = sk->find_bone("thumb_01" + sfx);
	if (thumb >= 0) rotate_bone(sk, thumb, Basis(palm_dir, curl * 0.35f * sign));
}
// The scanned rifle, put into `holder` pointing along -Z, `length` metres long, its
// middle `ahead` metres in front of the holder. Returns false if the model is missing.
bool add_rifle_model(Node3D *holder, float length, float ahead, bool shadows) {
	Ref<PackedScene> model = ResourceLoader::get_singleton()->load("res://assets/models/sniper-rifle.glb");
	if (!model.is_valid()) return false;
	// The scanned rifle lies along +X (top +Y): turn it to point forward (-Z).
	Node3D *pivot = memnew(Node3D);
	pivot->set_rotation(Vector3(0, 1.5708f, 0));
	holder->add_child(pivot);
	Node *inst = model->instantiate();
	pivot->add_child(inst);
	AABB box;
	bool first = true;
	std::vector<Node *> stack = { inst };
	Transform3D to_holder = holder->get_global_transform().affine_inverse();
	while (!stack.empty()) {
		Node *n = stack.back();
		stack.pop_back();
		for (int i = 0; i < n->get_child_count(); i++) stack.push_back(n->get_child(i));
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n);
		if (!mi) continue;
		mi->set_cast_shadows_setting(shadows ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		AABB b = (to_holder * mi->get_global_transform()).xform(mi->get_aabb());
		box = first ? b : box.merge(b);
		first = false;
	}
	if (!first && box.size.z > 0.01f) {
		float s = length / box.size.z;
		pivot->set_scale(Vector3(s, s, s));
		Vector3 c = box.get_center() * s;
		pivot->set_position(Vector3(-c.x, -c.y, -c.z - ahead));
	}
	return true;
}

constexpr float AUTO_AIM_RANGE = 15.0f;

// Auto-aim: where to put the round on an enemy. Robots and soldiers: chest or head
// (lower when crouched); tanks: the turret ring.
Vector3 robot_point(const Robot *r, bool head) {
	float h = head ? (r->is_crouched() ? 1.08f : 1.6f) : (r->is_crouched() ? 0.75f : 1.2f);
	return r->get_global_position() + Vector3(0, h * r->scale, 0);
}
Vector3 tank_point(const Tank &t) { return t.pos + Vector3(0, 1.6f, 0); }
} // namespace

float RifleState::zoom() const {
	return ZOOMS[std::min(zoom_index, zoom_levels - 1)];
}

void Player::setup(ZamaGame *game, TouchState *touch, float view_distance) {
	game_ = game;
	touch_ = touch;
	set_collision_layer(LAYER_PLAYER);
	set_collision_mask(LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN | LAYER_VEHICLE);
	set_floor_max_angle(0.85f);
	set_floor_snap_length(0.4f);

	shape_.instantiate();
	shape_->set_radius(0.32f);
	shape_->set_height(STANCES[0].height);
	shape_node_ = memnew(CollisionShape3D);
	shape_node_->set_shape(shape_);
	shape_node_->set_position(Vector3(0, STANCES[0].height * 0.5f, 0));
	add_child(shape_node_);

	head_ = memnew(Node3D);
	head_->set_position(Vector3(0, eye_height_, 0));
	add_child(head_);
	camera_ = memnew(Camera3D);
	camera_->set_fov(BASE_FOV);
	camera_->set_near(0.05f);
	camera_->set_far(view_distance);
	head_->add_child(camera_);
	camera_->make_current();

	build_view_model();
	build_body();
	// Every gun is carried from the start (with a magazine and a spare load), so the
	// sniper can switch at once; guns taken from enemies add their rounds.
	for (int i = 0; i < GUN_COUNT; i++) {
		CarbineState &g = guns_[i];
		g.type = Gun(i);
		g.owned = true;
		g.magazine = g.spec().mag;
		g.reserve = g.spec().pickup_rounds;
	}
	PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	if (args.has("--prone")) set_stance(Stance::Prone);
	if (args.has("--crouch")) set_stance(Stance::Crouch);
	if (args.has("--fp")) third_person_ = false;
}

// The rifle and the arms holding it. Units are metres in camera space, -Z forward.
// The sniper: a white snow suit with pale grey camouflage, white gloves and light
// boots, fair skin, and his face uncovered (short dark hair) for the face view.
static Outfit sniper_outfit() {
	Outfit o;
	o.shirt = Color(0.9f, 0.91f, 0.92f);
	o.pants = Color(0.86f, 0.87f, 0.88f);
	o.shoes = Color(0.72f, 0.73f, 0.74f);
	o.gloves = Color(0.88f, 0.88f, 0.89f);
	o.gloves_on = true;
	o.camo = true;
	o.camo_a = Color(0.92f, 0.93f, 0.94f);
	o.camo_b = Color(0.8f, 0.82f, 0.84f);
	o.camo_c = Color(0.66f, 0.68f, 0.7f);
	o.head_cover = false;
	o.hair = Color(0.1f, 0.07f, 0.05f);
	o.skin_tint = Color(1.45f, 1.58f, 1.8f);   // fair skin
	return o;
}

void Player::build_view_model() {
	view_model_ = memnew(Node3D);
	camera_->add_child(view_model_);

	rifle_ = memnew(Node3D);
	rifle_->set_position(Vector3(0.14f, -0.2f, -0.3f));
	view_model_->add_child(rifle_);
	if (!add_rifle_model(rifle_, 1.0f, 0.12f, false)) {
		auto part = [&](const Vector3 &size, const Vector3 &pos, const Ref<Material> &mat) {
			Ref<BoxMesh> b;
			b.instantiate();
			b->set_size(size);
			MeshInstance3D *mi = memnew(MeshInstance3D);
			mi->set_mesh(b);
			mi->set_material_override(mat);
			mi->set_position(pos);
			mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			rifle_->add_child(mi);
		};
		part(Vector3(0.06f, 0.1f, 0.55f), Vector3(0, -0.03f, 0.1f), Materials::solid(Color(0.32f, 0.2f, 0.11f), 0.7f));
		part(Vector3(0.03f, 0.03f, 0.65f), Vector3(0, 0, -0.45f), Materials::metal(Color(0.12f, 0.12f, 0.13f)));
	}

	Ref<SphereMesh> ball;
	ball.instantiate();
	ball->set_radius(0.06f);
	ball->set_height(0.12f);
	flash_ = memnew(MeshInstance3D);
	flash_->set_mesh(ball);
	flash_->set_material_override(Materials::glow(Color(1.0f, 0.8f, 0.4f), 6.0f));
	flash_->set_position(Vector3(0, 0.0f, -0.64f));
	flash_->set_scale(Vector3(1, 1, 2.5f));
	flash_->set_visible(false);
	flash_->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	rifle_->add_child(flash_);
	build_carbine_model();

	// Arms: the human body in a camouflage jacket and gloves, only the arms drawn,
	// posed once so the right hand holds the grip and the left the fore-end.
	Outfit o = sniper_outfit();
	Node3D *arms = humans::create(false, o, true);
	if (!arms) return;
	const float s = 1.12f;
	arms->set_scale(Vector3(s, s, s));
	arms->set_rotation(Vector3(0, 3.14159265f, 0));          // face -Z
	arms->set_position(Vector3(0.0f, -1.6f * s, 0.12f * s - 0.16f)); // shoulders just behind the eyes, as when cheeked on the stock
	view_model_->add_child(arms);
	Skeleton3D *sk = humans::skeleton(arms);
	if (!sk) return;
	for (int i = 0; i < sk->get_child_count(); i++) {
		if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(sk->get_child(i))) {
			mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			mi->set_extra_cull_margin(2.0f);
		}
	}
	// View-model space -> skeleton space.
	Transform3D to_sk = sk->get_global_transform().affine_inverse() * view_model_->get_global_transform();
	auto P = [&](const Vector3 &v) { return to_sk.xform(v); };
	auto D = [&](const Vector3 &v) { return to_sk.basis.xform(v).normalized(); };
	// Shoulders roll forward when shouldering a rifle, the left (support) one most.
	auto protract = [&](const char *bone, float angle) {
		int i = sk->find_bone(bone);
		if (i >= 0) rotate_bone(sk, i, Basis(D(Vector3(0, 1, 0)), angle));
	};
	protract("clavicle_l", -0.38f);
	protract("clavicle_r", 0.12f);
	// Right hand round the wrist of the stock: palm on its right side, fingers under
	// it, elbow out to the side.
	pose_arm(sk, "r", P(Vector3(0.178f, -0.195f, -0.06f)), D(Vector3(1.0f, -0.35f, 0.3f)),
			D(Vector3(-0.12f, -0.34f, -0.93f)), D(Vector3(0.0f, 0.94f, -0.34f)), 1.0f);
	// Left hand under the fore-end, palm up, fingers wrapping its right side.
	pose_arm(sk, "l", P(Vector3(0.09f, -0.25f, -0.40f)), D(Vector3(-0.4f, -0.9f, 0.1f)),
			D(Vector3(0.45f, 0.15f, -0.88f)), D(Vector3(-0.85f, 0.1f, -0.4f)), 0.9f);
	if (OS::get_singleton()->get_cmdline_user_args().has("--vm-debug")) {
		Transform3D back = to_sk.affine_inverse();
		const char *names[] = { "clavicle", "upperarm", "lowerarm", "hand", "middle_01", "middle_03", "index_01", "pinky_01", "thumb_03" };
		for (const char *side : { "r", "l" }) {
			for (const char *n : names) {
				int i = sk->find_bone(String(n) + "_" + side);
				if (i >= 0) UtilityFunctions::print(String(n) + "_" + side, " ", back.xform(sk->get_bone_global_pose(i).origin));
			}
		}
	}
}

namespace {
const GunSpec GUN_SPECS[GUN_COUNT] = {
	//  name       mag  fire   reload dmg   head  speed  spread  hip    zoom pel auto   pickup kick
	{ "CARBINE",   24, 0.11f, 2.1f, 34.0f, 100.0f, 700.0f, 0.004f, 0.02f, 1.6f, 1, true, 48, 0.006f },
	{ "SMG",       32, 0.07f, 1.8f, 22.0f, 70.0f, 420.0f, 0.008f, 0.028f, 1.4f, 1, true, 64, 0.004f },
	{ "SHOTGUN",    6, 0.75f, 2.6f, 20.0f, 40.0f, 380.0f, 0.045f, 0.06f, 1.3f, 9, false, 12, 0.035f },
	{ "DMR",       12, 0.28f, 2.3f, 75.0f, 150.0f, 850.0f, 0.0015f, 0.025f, 3.0f, 1, false, 24, 0.016f },
};
} // namespace

const GunSpec &gun_spec(Gun g) { return GUN_SPECS[std::clamp(int(g), 0, GUN_COUNT - 1)]; }

// Guns built from boxes so their pistol grip and fore-end sit where the arms already
// hold the rifle: the right wrist behind the grip, the left hand under the fore-end.
Node3D *build_gun_mesh(Gun g, bool shadows, MeshInstance3D **flash_out) {
	Node3D *root = memnew(Node3D);
	// Blued steel with machining marks, a matt textured polymer and oiled walnut
	// (the Poly Haven metal plate, cloth weave and wood textures, mapped on the gun).
	Ref<Material> metal = Materials::pbr_local("metal", 9.0f, Color(0.2f, 0.2f, 0.22f), 0.38f, 0.85f);
	Ref<Material> polymer = Materials::pbr_local("cloth", 14.0f, Color(0.2f, 0.21f, 0.17f), 0.75f, 0.0f);
	Ref<Material> wood = Materials::pbr_local("wood_planks", 4.0f, Color(0.62f, 0.38f, 0.2f), 0.45f, 0.0f);
	auto add = [&](const Ref<Mesh> &mesh, const Vector3 &pos, const Ref<Material> &mat, const Vector3 &rot) {
		MeshInstance3D *mi = memnew(MeshInstance3D);
		mi->set_mesh(mesh);
		mi->set_material_override(mat);
		mi->set_position(pos);
		mi->set_rotation(rot);
		mi->set_cast_shadows_setting(shadows ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		root->add_child(mi);
	};
	auto part = [&](const Vector3 &size, const Vector3 &pos, const Ref<Material> &mat, const Vector3 &rot = Vector3()) {
		Ref<BoxMesh> b;
		b.instantiate();
		b->set_size(size);
		add(b, pos, mat, rot);
	};
	// Round parts (barrels, muzzles, tubes, scopes) lie along Z: `size` is the box
	// they used to be, the cylinder fills its cross-section.
	auto tube = [&](const Vector3 &size, const Vector3 &pos, const Ref<Material> &mat) {
		Ref<CylinderMesh> c;
		c.instantiate();
		c->set_top_radius(std::min(size.x, size.y) * 0.5f);
		c->set_bottom_radius(std::min(size.x, size.y) * 0.5f);
		c->set_height(size.z);
		c->set_radial_segments(12);
		c->set_rings(1);
		add(c, pos, mat, Vector3(1.5708f, 0, 0));
	};
	float muzzle = -0.68f;
	switch (g) {
		case Gun::Carbine:
			part(Vector3(0.05f, 0.075f, 0.34f), Vector3(0, 0, 0.03f), metal);                          // receiver
			part(Vector3(0.056f, 0.06f, 0.28f), Vector3(0, -0.01f, -0.27f), polymer);                  // handguard
			tube(Vector3(0.022f, 0.022f, 0.2f), Vector3(0, 0.005f, -0.5f), metal);                     // barrel
			tube(Vector3(0.04f, 0.04f, 0.06f), Vector3(0, 0.005f, -0.62f), metal);                     // muzzle brake
			part(Vector3(0.038f, 0.11f, 0.045f), Vector3(0, -0.075f, 0.13f), polymer, Vector3(0.35f, 0, 0)); // pistol grip
			part(Vector3(0.036f, 0.16f, 0.07f), Vector3(0, -0.105f, -0.04f), metal, Vector3(-0.2f, 0, 0));   // magazine
			part(Vector3(0.045f, 0.07f, 0.26f), Vector3(0, -0.02f, 0.33f), polymer);                   // stock
			part(Vector3(0.05f, 0.11f, 0.03f), Vector3(0, -0.03f, 0.47f), polymer);                    // butt pad
			part(Vector3(0.02f, 0.012f, 0.3f), Vector3(0, 0.044f, -0.02f), metal);                     // top rail
			part(Vector3(0.005f, 0.028f, 0.016f), Vector3(-0.013f, 0.062f, 0.14f), metal);            // rear sight ears
			part(Vector3(0.005f, 0.028f, 0.016f), Vector3(0.013f, 0.062f, 0.14f), metal);
			part(Vector3(0.006f, 0.06f, 0.01f), Vector3(0, 0.05f, -0.38f), metal);                     // front post
			part(Vector3(0.03f, 0.012f, 0.012f), Vector3(0, 0.024f, -0.38f), metal);                   // its base
			for (int i = 0; i < 4; i++) part(Vector3(0.058f, 0.012f, 0.03f), Vector3(0, 0.012f, -0.2f - i * 0.045f), metal);   // handguard vents
			part(Vector3(0.012f, 0.03f, 0.012f), Vector3(0, -0.045f, -0.36f), metal);                  // sling swivel
			break;
		case Gun::Smg:
			part(Vector3(0.05f, 0.075f, 0.28f), Vector3(0, 0, 0.0f), metal);                           // receiver
			part(Vector3(0.05f, 0.055f, 0.18f), Vector3(0, -0.01f, -0.22f), polymer);                  // handguard
			tube(Vector3(0.02f, 0.02f, 0.12f), Vector3(0, 0.005f, -0.36f), metal);                     // barrel
			tube(Vector3(0.034f, 0.034f, 0.08f), Vector3(0, 0.005f, -0.45f), metal);                   // muzzle
			part(Vector3(0.038f, 0.11f, 0.045f), Vector3(0, -0.075f, 0.12f), polymer, Vector3(0.35f, 0, 0)); // grip
			part(Vector3(0.03f, 0.22f, 0.045f), Vector3(0, -0.14f, -0.06f), metal);                    // long straight magazine
			tube(Vector3(0.012f, 0.018f, 0.3f), Vector3(0.022f, -0.01f, 0.29f), metal);               // wire stock
			tube(Vector3(0.012f, 0.018f, 0.3f), Vector3(-0.022f, -0.01f, 0.29f), metal);
			part(Vector3(0.056f, 0.09f, 0.02f), Vector3(0, -0.02f, 0.44f), metal);                     // butt plate
			part(Vector3(0.018f, 0.03f, 0.03f), Vector3(0, 0.05f, 0.1f), metal);                       // sights
			part(Vector3(0.006f, 0.04f, 0.01f), Vector3(0, 0.045f, -0.3f), metal);
			muzzle = -0.5f;
			break;
		case Gun::Shotgun:
			part(Vector3(0.055f, 0.08f, 0.3f), Vector3(0, 0, 0.0f), metal);                            // receiver
			tube(Vector3(0.028f, 0.028f, 0.62f), Vector3(0, 0.014f, -0.45f), metal);                   // barrel
			tube(Vector3(0.024f, 0.024f, 0.5f), Vector3(0, -0.022f, -0.39f), metal);                   // magazine tube
			part(Vector3(0.052f, 0.05f, 0.2f), Vector3(0, -0.022f, -0.38f), wood);                     // pump
			part(Vector3(0.04f, 0.1f, 0.045f), Vector3(0, -0.07f, 0.14f), wood, Vector3(0.35f, 0, 0)); // grip
			part(Vector3(0.046f, 0.085f, 0.3f), Vector3(0, -0.03f, 0.32f), wood);                      // stock
			part(Vector3(0.05f, 0.11f, 0.03f), Vector3(0, -0.04f, 0.47f), polymer);                    // butt pad
			part(Vector3(0.008f, 0.012f, 0.012f), Vector3(0, 0.034f, -0.74f), metal);                  // front bead
			muzzle = -0.78f;
			break;
		case Gun::Marksman:
			part(Vector3(0.05f, 0.08f, 0.36f), Vector3(0, 0, 0.02f), metal);                           // receiver
			part(Vector3(0.054f, 0.058f, 0.34f), Vector3(0, -0.01f, -0.32f), polymer);                 // handguard
			tube(Vector3(0.022f, 0.022f, 0.34f), Vector3(0, 0.005f, -0.64f), metal);                   // barrel
			tube(Vector3(0.04f, 0.04f, 0.07f), Vector3(0, 0.005f, -0.83f), metal);                     // muzzle brake
			part(Vector3(0.038f, 0.11f, 0.045f), Vector3(0, -0.075f, 0.14f), polymer, Vector3(0.35f, 0, 0)); // grip
			part(Vector3(0.036f, 0.12f, 0.08f), Vector3(0, -0.09f, -0.04f), metal, Vector3(-0.15f, 0, 0));   // magazine
			part(Vector3(0.045f, 0.08f, 0.28f), Vector3(0, -0.02f, 0.34f), polymer);                   // stock
			part(Vector3(0.05f, 0.12f, 0.03f), Vector3(0, -0.03f, 0.49f), polymer);                    // butt pad
			tube(Vector3(0.036f, 0.036f, 0.3f), Vector3(0, 0.08f, 0.0f), metal);                       // scope
			tube(Vector3(0.046f, 0.046f, 0.04f), Vector3(0, 0.08f, -0.15f), metal);                    // objective bell
			part(Vector3(0.016f, 0.035f, 0.02f), Vector3(0, 0.055f, -0.07f), metal);                   // rings
			part(Vector3(0.016f, 0.035f, 0.02f), Vector3(0, 0.055f, 0.08f), metal);
			tube(Vector3(0.03f, 0.03f, 0.004f), Vector3(0, 0.08f, -0.172f), Materials::solid(Color(0.12f, 0.2f, 0.3f), 0.05f));   // lens
			part(Vector3(0.012f, 0.024f, 0.06f), Vector3(0, -0.04f, -0.42f), metal);                   // bipod lug
			muzzle = -0.88f;
			break;
	}
	if (flash_out) {
		Ref<SphereMesh> ball;
		ball.instantiate();
		ball->set_radius(g == Gun::Shotgun ? 0.07f : 0.045f);
		ball->set_height(g == Gun::Shotgun ? 0.14f : 0.09f);
		MeshInstance3D *f = memnew(MeshInstance3D);
		f->set_mesh(ball);
		f->set_material_override(Materials::glow(Color(1.0f, 0.75f, 0.35f), 6.0f));
		f->set_position(Vector3(0, 0.005f, muzzle));
		f->set_scale(Vector3(1, 1, 2.0f));
		f->set_visible(false);
		f->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		root->add_child(f);
		*flash_out = f;
	}
	return root;
}

// First-person models of every gun; only the one in hand is shown.
void Player::build_carbine_model() {
	for (int i = 0; i < GUN_COUNT; i++) {
		guns_[i].type = Gun(i);
		gun_models_[i] = build_gun_mesh(Gun(i), false, &gun_flashes_[i]);
		gun_models_[i]->set_position(Vector3(0.14f, -0.2f, -0.3f));
		gun_models_[i]->set_visible(false);
		view_model_->add_child(gun_models_[i]);
	}
	carbine_ = gun_models_[0];
	carbine_flash_ = gun_flashes_[0];
}

void Player::switch_to(Weapon w) {
	if (w == Weapon::Carbine && !guns_[gun_].owned) {
		for (int i = 0; i < GUN_COUNT; i++) {
			if (guns_[i].owned) { gun_ = i; break; }
		}
		if (!guns_[gun_].owned) {
			game_->show_message(U("NO GUN YET · TAKE ONE FROM A FALLEN ROBOT OR SOLDIER"), 2.0f);
			return;
		}
	}
	if (w == weapon_ || switch_timer_ > 0) return;
	weapon_ = w;
	switch_timer_ = 0.45f;
	scope_toggled_ = false;
	rifle_state_.aim = 0;
	for (CarbineState &g : guns_) g.aim = 0;
}

void Player::select_gun(int g) {
	if (g < 0 || g >= GUN_COUNT) return;
	if (!guns_[g].owned) {
		game_->show_message(vformat(U("NO %s YET · TAKE ONE FROM A FALLEN SOLDIER"), gun_spec(Gun(g)).name), 2.0f);
		return;
	}
	if (switch_timer_ > 0 || (weapon_ == Weapon::Carbine && gun_ == g)) return;
	gun_ = g;
	weapon_ = Weapon::Carbine;
	switch_timer_ = 0.45f;
	scope_toggled_ = false;
	rifle_state_.aim = 0;
	for (CarbineState &s : guns_) s.aim = 0;
}

// Q, Y and the wheel: rifle, then each gun carried, round and round.
void Player::cycle_weapon(int dir) {
	int slots[GUN_COUNT + 1], n = 0;
	slots[n++] = -1;
	for (int i = 0; i < GUN_COUNT; i++) if (guns_[i].owned) slots[n++] = i;
	if (n == 1) {
		game_->show_message(U("NO GUN YET · TAKE ONE FROM A FALLEN ROBOT OR SOLDIER"), 2.0f);
		return;
	}
	int cur = weapon_ == Weapon::Rifle ? -1 : gun_, at = 0;
	for (int k = 0; k < n; k++) if (slots[k] == cur) at = k;
	int next = slots[(at + dir + n) % n];
	if (next < 0) switch_to(Weapon::Rifle);
	else select_gun(next);
}

// Takes a gun off a fallen enemy: the first of a kind unlocks it, later ones give its
// rounds; each comes with armour plates.
String Player::take_gun(Gun type) {
	int g = int(type);
	CarbineState &cs = guns_[g];
	cs.type = type;
	const GunSpec &sp = cs.spec();
	float before = armor_;
	armor_ = std::min(MAX_ARMOR, armor_ + ARMOR_PER_PICKUP);
	int gained = int(std::round(armor_ - before));
	String armor = gained > 0 ? vformat(U(" · +%d ARMOR"), gained) : String();
	if (!cs.owned) {
		cs.owned = true;
		cs.magazine = sp.mag;
		cs.reserve += std::max(0, sp.pickup_rounds - sp.mag);
		return vformat(U("%s · PRESS %d OR Q TO SWITCH"), sp.name, g + 2) + armor;
	}
	cs.reserve += sp.pickup_rounds;
	return vformat(U("%s ROUNDS · +%d"), sp.name, sp.pickup_rounds) + armor;
}

// The sniper's eye (the head), not the camera: in third person the camera is behind.
Vector3 Player::eye_position() const {
	return head_ ? head_->get_global_position() : get_global_position() + Vector3(0, 1.6f, 0);
}

Vector3 Player::chest_position() const {
	const float h[3] = { 1.3f, 0.8f, 0.25f };
	return get_global_position() + Vector3(0, h[int(stance_)], 0);
}

void Player::look(float dx, float dy) {
	// Slower when zoomed, so the reticle stays controllable.
	float scale = camera_->get_fov() / BASE_FOV;
	yaw_ -= dx * scale;
	pitch_ = std::clamp(pitch_ - dy * scale, -1.45f, 1.45f);
}

void Player::set_stance(Stance s) {
	stance_ = s;
	const StanceSpec &spec = STANCES[int(s)];
	shape_->set_radius(s == Stance::Prone ? 0.25f : 0.32f);
	shape_->set_height(std::max(spec.height, shape_->get_radius() * 2.0f + 0.01f));
	shape_node_->set_position(Vector3(0, shape_->get_height() * 0.5f, 0));
}

void Player::_unhandled_input(const Ref<InputEvent> &event) {
	Input *in = Input::get_singleton();
	Ref<InputEventMouseMotion> mm = event;
	if (mm.is_valid() && in->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED) {
		Vector2 r = mm->get_screen_relative();
		look(r.x * MOUSE_SENS, r.y * MOUSE_SENS);
		if (r.length() > 2.5f) manual_look_ = 0.5f;   // the player is aiming by hand: auto-aim lets go
		using_pad_ = false;
	}
	Ref<InputEventMouseButton> mb = event;
	if (mb.is_valid() && mb->is_pressed()) {
		using_pad_ = false;
		if (in->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED && !touch_->active) {
			in->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
			return;
		}
		if (mb->get_button_index() == MOUSE_BUTTON_WHEEL_UP) wheel_--;
		if (mb->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) wheel_++;
	}
	Ref<InputEventKey> k = event;
	if (k.is_valid()) {
		using_pad_ = false;
		// Right Shift: tapped on its own it toggles the scope; held while moving it sprints.
		if (k->get_physical_keycode() == KEY_SHIFT && k->get_location() == KEY_LOCATION_RIGHT && !k->is_echo()) {
			if (k->is_pressed()) {
				rshift_down_at_ = time_;
				rshift_moved_ = false;
			} else if (rshift_down_at_ >= 0) {
				if (!rshift_moved_ && time_ - rshift_down_at_ < 0.4f) scope_toggled_ = !scope_toggled_;
				rshift_down_at_ = -1.0f;
			}
		}
	}
	Ref<InputEventJoypadButton> jb = event;
	Ref<InputEventJoypadMotion> jm = event;
	if (jb.is_valid() || (jm.is_valid() && std::abs(jm->get_axis_value()) > 0.4f)) using_pad_ = true;
}

Vector2 Player::sway(float t) const {
	const RifleState &rs = rifle_state_;
	float base = stance_ == Stance::Prone ? 0.0012f : (stance_ == Stance::Crouch ? 0.0028f : 0.0048f);
	// Gentler than the browser game: out of breath after a run the sight drifts a
	// little more, but no longer shakes.
	float movement = is_moving() ? 1.8f : 1.0f;
	float fatigue = 1.0f + (100.0f - stamina_) / 250.0f;
	float breath = rs.holding_breath ? 0.15f : 1.0f;
	float amp = base * movement * fatigue * breath * rs.aim;
	return Vector2(
			(value_noise(t * 0.7f, 3.1f) - 0.5f) * 2.0f * amp + std::sin(t * 0.9f) * amp * 0.5f,
			(value_noise(t * 0.6f, 7.7f) - 0.5f) * 2.0f * amp + std::sin(t * 1.6f) * amp * 0.35f);
}

void Player::step(double delta_d) {
	const float delta = float(delta_d);
	time_ += delta;
	Input *in = Input::get_singleton();
	step_bullets(delta);
	for (float &b : boosts_) b = std::max(0.0f, b - delta);
	if (trap_time_ >= 0.0f) {
		// Sliding over the edge and dropping onto the stakes.
		trap_time_ += delta;
		set_velocity(Vector3());
		float t = std::min(1.0f, trap_time_ / 0.55f);
		Vector3 p = trap_from_.lerp(Vector3(trap_pit_.x, trap_from_.y, trap_pit_.z), std::min(1.0f, t * 2.0f));
		p.y = trap_from_.y - 1.25f * t * t;   // waist deep: the camera stays above the rim
		set_global_position(p);
		pitch_ = std::max(pitch_ - delta * 3.0f, -1.1f);   // looking down onto the stakes
		step_camera();
		if (trap_time_ > 0.6f && health_ > 0.0f) {
			health_ = 0.0f;
			armor_ = 0.0f;
			hurt_flash_ = 1.0f;
			sound().hurt();
		}
		if (view_model_) view_model_->set_visible(false);
		return;
	}
	if (is_dead()) {
		set_velocity(Vector3());
		view_model_->set_visible(false);
		return;
	}
	RifleState &rs = rifle_state_;
	const bool captured = in->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED;
	if (driving_) {
		// In a vehicle: the vehicle moves him and fires its own gun; health still mends.
		touch_->missile = touch_->view_next = false;
		set_velocity(Vector3());
		view_model_->set_visible(false);
		if (body_) body_->set_visible(false);
		since_hurt_ += delta;
		hurt_flash_ = std::max(0.0f, hurt_flash_ - delta * 2.0f);
		if (since_hurt_ > HEALTH_DELAY && health_ < max_health_) health_ = std::min(max_health_, health_ + HEALTH_RATE * delta);
		// Look round from the seat: gamepad right stick and the arrow-key look keys.
		float lx = in->get_action_strength("pad_look_right") - in->get_action_strength("pad_look_left");
		float ly = in->get_action_strength("pad_look_down") - in->get_action_strength("pad_look_up") +
				in->get_action_strength("look_down") - in->get_action_strength("look_up");
		if (lx != 0.0f || ly != 0.0f) look(lx * 2.6f * delta, ly * 1.6f * delta);
		pitch_ = std::clamp(pitch_, -0.7f, 0.5f);
		return;
	}

	// ---- Look: mouse (in _unhandled_input), touch, arrow keys, gamepad stick ----
	manual_look_ = std::max(0.0f, manual_look_ - delta);
	if (touch_->look_delta.length() > 2.5f) manual_look_ = 0.5f;
	if (touch_->look_delta != Vector2()) {
		look(touch_->look_delta.x * TOUCH_SENS, touch_->look_delta.y * TOUCH_SENS);
		touch_->look_delta = Vector2();
	}
	float fov_scale = camera_->get_fov() / BASE_FOV;
	float turn_keys = in->get_action_strength("turn_right") - in->get_action_strength("turn_left");
	float look_keys = in->get_action_strength("look_up") - in->get_action_strength("look_down");
	yaw_ -= turn_keys * KEY_TURN_SPEED * fov_scale * delta;
	pitch_ = std::clamp(pitch_ + look_keys * KEY_LOOK_SPEED * fov_scale * delta, -1.45f, 1.45f);
	Vector2 pad = in->get_vector("pad_look_left", "pad_look_right", "pad_look_up", "pad_look_down", 0.15f);
	if (pad != Vector2()) {
		// Squared response: fine aim near the centre, fast turns at full tilt.
		Vector2 curve(pad.x * std::abs(pad.x), pad.y * std::abs(pad.y));
		yaw_ -= curve.x * PAD_TURN_SPEED * fov_scale * delta;
		pitch_ = std::clamp(pitch_ - curve.y * PAD_LOOK_SPEED * fov_scale * delta, -1.45f, 1.45f);
	}
	if (turn_keys != 0 || look_keys != 0 || pad.length() > 0.35f) manual_look_ = 0.5f;
	if (autopilot) {
		autopilot_time_ += delta;
		yaw_ += 0.25f * delta;
		pitch_ = std::sin(autopilot_time_ * 0.4f) * 0.15f;
	}
	// ---- Auto-aim: lay the sight on the most dangerous enemy in view ----
	// V (or VIEW on a phone): behind him, facing him, then through his eyes.
	if (in->is_action_just_pressed("view") || touch_->view_next) {
		if (third_person_ && !face_view_) {
			face_view_ = true;
			game_->show_message("FACE VIEW", 1.2f);
		} else if (face_view_) {
			face_view_ = false;
			third_person_ = false;
			game_->show_message("FIRST PERSON", 1.2f);
		} else {
			third_person_ = true;
			game_->show_message("THIRD PERSON", 1.2f);
		}
	}
	touch_->view_next = false;
	if (in->is_action_just_pressed("auto_aim")) {
		auto_aim_ = !auto_aim_;
		game_->show_message(auto_aim_ ? "AUTO-AIM ON (T)" : "AUTO-AIM OFF (T)", 1.5f);
	}
	locked_ = false;
	// Walking or running: no auto-aim, so the view (and the way he walks) stays his own.
	if (!auto_aim_ || autopilot || is_moving()) {
		target_robot_ = target_tank_ = target_flyer_ = -1;
	} else {
		bool next = in->is_action_just_pressed("next_target");
		if (!target_alive()) {
			target_robot_ = target_tank_ = target_flyer_ = -1;
			scan_timer_ = 0;
		}
		scan_timer_ -= delta;
		if (scan_timer_ <= 0 || next) {
			scan_timer_ = 0.15f;
			scan_targets(next);
		}
		Vector3 dir;
		if (refresh_target(delta) && aim_solution(dir)) {
			float want_yaw = std::atan2(-dir.x, -dir.z);
			float want_pitch = std::asin(std::clamp(dir.y, -1.0f, 1.0f));
			float dy = std::remainder(want_yaw - yaw_, 6.2831853f), dp = want_pitch - pitch_;
			if (manual_look_ <= 0) {
				float k = 1.0f - std::exp(-delta * 16.0f);
				yaw_ += dy * k;
				pitch_ = std::clamp(pitch_ + dp * k, -1.45f, 1.45f);
				recoil_ = 0;
				dy *= 1.0f - k;
				dp *= 1.0f - k;
			}
			locked_ = std::abs(dy) + std::abs(dp) < 0.06f;
		}
	}

	// The muzzle kicks up at once, then most of the climb settles back.
	float settle = std::min(recoil_, delta * 0.08f);
	pitch_ -= settle;
	recoil_ -= settle;

	// ---- Stance ----
	if (in->is_action_just_pressed("crouch") || touch_->crouch_toggle) set_stance(stance_ == Stance::Crouch ? Stance::Stand : Stance::Crouch);
	if (in->is_action_just_pressed("prone")) set_stance(stance_ == Stance::Prone ? Stance::Crouch : Stance::Prone);
	touch_->crouch_toggle = false;
	const StanceSpec &spec = STANCES[int(stance_)];
	eye_height_ += (spec.eye - eye_height_) * std::min(1.0f, delta * 9.0f);

	// ---- Move ----
	Vector2 input = in->get_vector("move_left", "move_right", "move_forward", "move_back", 0.2f);
	if (touch_->move.length() > 0.05f) input = touch_->move;
	if (autopilot) input = Vector2(0, -1);
	// Debug: --run-for=SECONDS sprints forward that long, then stops and logs the view.
	static float run_for = []() {
		for (const String &a : OS::get_singleton()->get_cmdline_user_args()) if (a.begins_with("--run-for=")) return float(a.get_slice("=", 1).to_float());
		return 0.0f;
	}();
	bool debug_run = run_for > 0 && time_ > 1.0f && time_ < 1.0f + run_for;
	if (debug_run) input = Vector2(0, -1);
	if (rshift_down_at_ >= 0 && input != Vector2()) rshift_moved_ = true;
	bool run = in->is_action_pressed("sprint") || (touch_->active && input.length() > 0.95f) || debug_run;
	if (run_for > 0 && time_ > 1.0f && time_ < 4.0f + run_for)
		UtilityFunctions::print(vformat("T %.2f yaw %.4f pitch %.4f cam %s head %s vel %.2f moving %d target %d locked %d manual %.2f stamina %.0f",
				time_, yaw_, pitch_, camera_->get_global_position(), head_->get_global_position(), Vector2(get_velocity().x, get_velocity().z).length(), int(is_moving()), int(has_target()), int(locked_), manual_look_, stamina_));
	CarbineState &cs = guns_[gun_];
	const bool rifle = weapon_ == Weapon::Rifle;
	float &aim = rifle ? rs.aim : cs.aim;
	// Sprint for as long as Shift is held: stamina only makes the scope drift a little
	// more after a long run, it never stops the run.
	sprinting_ = run && stance_ == Stance::Stand && input.y < -0.2f && aim < 0.3f;
	stamina_ = std::clamp(stamina_ + (sprinting_ ? -STAMINA_DRAIN : STAMINA_REGEN) * delta, 0.0f, 100.0f);
	float speed = sprinting_ ? spec.run : spec.walk;
	if (boosts_[BOOST_SPEED] > 0) speed *= 1.35f;   // Swift Boots gift
	speed *= 1.0f - aim * 0.45f;

	Vector3 wish = get_global_transform().basis.xform(Vector3(input.x, 0, input.y));
	wish.y = 0;
	if (wish.length() > 1.0f) wish = wish.normalized();
	Vector3 v = get_velocity();
	float accel = is_on_floor() ? 12.0f : 2.0f;
	Vector3 horiz(v.x, 0, v.z);
	horiz = horiz.lerp(wish * speed, std::min(1.0f, accel * delta));
	v.x = horiz.x;
	v.z = horiz.z;
	if (is_on_floor()) {
		if (in->is_action_just_pressed("jump") || touch_->jump) {
			if (stance_ != Stance::Stand) set_stance(Stance::Stand);
			else v.y = JUMP_SPEED;
		}
	} else {
		v.y -= BODY_GRAVITY * delta;
	}
	touch_->jump = false;
	float fall_speed = -v.y;
	set_velocity(v);
	move_and_slide();
	// Footsteps on the grass (louder running, softer crouched), and the landing thump.
	if (is_on_floor()) {
		if (!was_on_floor_ && fall_speed > 3.0f) sound().jump_land();
		step_dist_ += Vector2(get_velocity().x, get_velocity().z).length() * delta;
		float stride = sprinting_ ? 1.5f : (stance_ == Stance::Stand ? 0.8f : 0.6f);
		if (step_dist_ > stride) {
			step_dist_ = 0;
			sound().footstep(sprinting_ ? 1.4f : (stance_ == Stance::Stand ? 1.0f : (stance_ == Stance::Crouch ? 0.5f : 0.35f)));
		}
	}
	was_on_floor_ = is_on_floor();
	// The valley ends a little inside the hills at its edge: an invisible fence there,
	// so a long run can never carry the sniper over the rim and off the world.
	{
		const float limit = WORLD_SIZE * 0.5f - 14.0f;
		Vector3 gp = get_global_position();
		Vector3 cv = get_velocity();
		bool fenced = false;
		if (std::abs(gp.x) > limit) { gp.x = std::clamp(gp.x, -limit, limit); cv.x = 0; fenced = true; }
		if (std::abs(gp.z) > limit) { gp.z = std::clamp(gp.z, -limit, limit); cv.z = 0; fenced = true; }
		// Never under the ground (a fall through it puts him back on top).
		float floor_y = game_->world().ground(gp.x, gp.z).y;
		if (gp.y < floor_y - 2.0f) { gp.y = floor_y + 0.3f; cv.y = 0; fenced = true; }
		if (fenced) {
			set_global_position(gp);
			set_velocity(cv);
			if (edge_message_ <= 0 && std::abs(gp.y - floor_y) < 5.0f) {
				game_->show_message("EDGE OF THE VALLEY", 1.5f);
				edge_message_ = 4.0f;
			}
		}
		edge_message_ = std::max(0.0f, edge_message_ - delta);
	}

	// ---- Weapons: 1 rifle, 2-5 the guns taken from enemies, Q / Y cycle ----
	if (in->is_action_just_pressed("weapon1")) switch_to(Weapon::Rifle);
	if (in->is_action_just_pressed("weapon2")) select_gun(0);
	if (in->is_action_just_pressed("weapon3")) select_gun(1);
	if (in->is_action_just_pressed("weapon4")) select_gun(2);
	if (in->is_action_just_pressed("weapon5")) select_gun(3);
	if (in->is_action_just_pressed("switch_weapon") || touch_->weapon_next) cycle_weapon(1);
	touch_->weapon_next = false;
	switch_timer_ = std::max(0.0f, switch_timer_ - delta);
	const bool ready = switch_timer_ <= 0;

	// ---- Aim: hold right mouse / left trigger, or tap Right Shift / SCOPE ----
	if (touch_->scope_toggle || in->is_action_just_pressed("scope_toggle")) scope_toggled_ = !scope_toggled_;
	touch_->scope_toggle = false;
	if (sprinting_) scope_toggled_ = false;
	bool aiming = (in->is_action_pressed("aim") || scope_toggled_) && !sprinting_ && ready;
	rs.cooldown = std::max(0.0f, rs.cooldown - delta);
	if (rs.reload_time > 0) {
		rs.reload_time -= delta;
		if (rs.reload_time <= 0) {
			int loaded = std::min(rs.mag - rs.magazine, rs.reserve);
			rs.magazine += loaded;
			rs.reserve -= loaded;
			rs.reload_time = 0;
		}
	}
	cs.cooldown = std::max(0.0f, cs.cooldown - delta);
	cs.since_shot += delta;
	cs.heat = std::max(0.0f, cs.heat - delta * (cs.since_shot > 0.25f ? 2.5f : 0.4f));
	if (cs.reload_time > 0) {
		cs.reload_time -= delta;
		if (cs.reload_time <= 0) {
			int loaded = std::min(cs.spec().mag - cs.magazine, cs.reserve);
			cs.magazine += loaded;
			cs.reserve -= loaded;
			cs.reload_time = 0;
		}
	}
	bool weapon_reloading = rifle ? rs.reloading() : cs.reloading();
	if (weapon_reloading && !was_reloading_) sound().reload(rifle ? rs.reload_total : cs.spec().reload);
	was_reloading_ = weapon_reloading;
	float aim_target = (aiming && !weapon_reloading) ? 1.0f : 0.0f;
	aim += (aim_target - aim) * std::min(1.0f, delta * (rifle ? 9.0f : 12.0f));
	bool wants_breath = in->is_action_pressed("sprint") || in->is_action_pressed("hold_breath");
	rs.holding_breath = rifle && wants_breath && rs.aim > 0.8f && rs.breath > 0;
	rs.breath = std::clamp(rs.breath + (rs.holding_breath ? -22.0f : 14.0f) * delta, 0.0f, 100.0f);

	// Zoom: wheel or +/- (or the pad's d-pad / right bumper) while scoped.
	if (rifle && rs.aim > 0.5f) {
		if (wheel_ != 0) rs.zoom_index = std::clamp(rs.zoom_index + (wheel_ < 0 ? 1 : -1), 0, rs.zoom_levels - 1);
		if (in->is_action_just_pressed("zoom")) rs.zoom_index = (rs.zoom_index + 1) % rs.zoom_levels;
		if (in->is_action_just_pressed("zoom_in")) rs.zoom_index = std::min(rs.zoom_index + 1, rs.zoom_levels - 1);
		if (in->is_action_just_pressed("zoom_out")) rs.zoom_index = std::max(rs.zoom_index - 1, 0);
	} else if (wheel_ != 0 && aim < 0.5f) {
		// Not aiming: the wheel switches weapons, as in the browser game.
		cycle_weapon(wheel_ > 0 ? 1 : -1);
	}
	wheel_ = 0;
	float magnification = rifle ? 1.0f + (rs.zoom() - 1.0f) * rs.aim : 1.0f + (cs.spec().zoom - 1.0f) * cs.aim;
	camera_->set_fov(BASE_FOV / magnification);

	// ---- Camera: stance height, head bob, scope sway ----
	float hs = Vector2(v.x, v.z).length();
	bob_ += hs * delta * 1.6f;
	float bob_amount = (is_on_floor() ? std::sin(bob_ * 2.0f) * 0.03f * std::min(1.0f, hs / 3.3f) : 0.0f) * (1.0f - aim);
	head_->set_position(Vector3(0, eye_height_ + bob_amount, 0));
	Vector2 sw = rifle ? sway(time_) * (locked_ ? 0.1f : 1.0f) : Vector2();
	set_rotation(Vector3(0, yaw_, 0));
	head_->set_rotation(Vector3(pitch_ + sw.y, sw.x, 0));
	step_camera();
	step_body(delta, hs);

	// View model: raised to the eye while aiming (the rifle hides behind its scope),
	// lowered out of view and back while switching weapons.
	rifle_->set_visible(rifle);
	for (int i = 0; i < GUN_COUNT; i++) gun_models_[i]->set_visible(!rifle && i == gun_);
	carbine_flash_ = gun_flashes_[gun_];
	// The rifle and the DMR hide behind their scopes when aimed.
	bool scoped_in = rifle ? rs.aim > 0.85f : (cs.type == Gun::Marksman && cs.aim > 0.85f);
	view_model_->set_visible(!scoped_in && !(body_ && body_->is_visible()));
	float sway_x = std::sin(bob_) * 0.008f * std::min(1.0f, hs / 3.3f);
	float reload_total = rifle ? rs.reload_total : cs.spec().reload;
	float reload_left = rifle ? rs.reload_time : cs.reload_time;
	float reload_dip = weapon_reloading ? std::sin(std::min(1.0f, (reload_total - reload_left) / reload_total) * 3.14159f) * 0.12f : 0.0f;
	float switch_dip = std::sin(std::min(1.0f, switch_timer_ / 0.45f) * 3.14159f) * 0.35f;
	float kick = rifle ? (rs.cooldown > 0 ? std::max(0.0f, rs.cooldown - (RifleState::BOLT - 0.12f)) * 0.6f : 0.0f)
			   : std::max(0.0f, 0.06f - cs.since_shot) * 0.5f;
	Vector3 hip(sway_x, bob_amount * 0.5f - reload_dip - switch_dip, kick);
	Vector3 ads = rifle ? Vector3(-0.14f, 0.12f, 0.05f) : Vector3(-0.14f, 0.12f, -0.04f + kick);
	view_model_->set_position(hip.lerp(ads, aim));
	view_model_->set_rotation(Vector3(-reload_dip * 1.5f - switch_dip * 1.2f, 0, reload_dip * 0.8f));

	// ---- Firing ----
	if (flash_timer_ > 0) {
		flash_timer_ -= delta;
		if (flash_timer_ <= 0) {
			flash_->set_visible(false);
			for (MeshInstance3D *f : gun_flashes_) if (f) f->set_visible(false);
			if (body_flash_) body_flash_->set_visible(false);
		}
	}
	// ---- Close combat: knife (F / LB) and grenades (G / RB), when not aiming ----
	melee_cooldown_ = std::max(0.0f, melee_cooldown_ - delta);
	grenade_cooldown_ = std::max(0.0f, grenade_cooldown_ - delta);
	melee_anim_ = std::max(0.0f, melee_anim_ - delta);
	if (aim < 0.5f && ready) {
		if ((in->is_action_just_pressed("melee") || touch_->melee) && melee_cooldown_ <= 0) melee();
		if ((in->is_action_just_pressed("grenade") || touch_->grenade) && grenade_cooldown_ <= 0) throw_grenade();
	}
	// Missiles (X / MISSILE): any time the hands are free, scoped or not.
	missile_cooldown_ = std::max(0.0f, missile_cooldown_ - delta);
	if ((in->is_action_just_pressed("missile") || touch_->missile) && missile_cooldown_ <= 0 && ready) fire_missile();
	touch_->melee = touch_->grenade = touch_->missile = false;
	if (melee_anim_ > 0) {
		// A quick stab forward with the whole view model.
		float k = std::sin((1.0f - melee_anim_ / 0.35f) * 3.14159f);
		view_model_->set_position(view_model_->get_position() + Vector3(-0.05f * k, 0.05f * k, -0.3f * k));
		view_model_->set_rotation(view_model_->get_rotation() + Vector3(-0.4f * k, 0.3f * k, 0));
	}

	bool want_reload = in->is_action_just_pressed("reload") || touch_->reload;
	touch_->reload = false;
	if (rifle) {
		if (want_reload && !rs.reloading() && rs.magazine < rs.mag && rs.reserve > 0) rs.reload_time = rs.reload_total;
	} else if (want_reload && !cs.reloading() && cs.magazine < cs.spec().mag && cs.reserve > 0) {
		cs.reload_time = cs.spec().reload;
	}
	// Nothing stays empty for ever: a rifle round every few seconds while low.
	if (rs.magazine + rs.reserve < RESUPPLY_FLOOR) {
		rs.resupply_timer += delta;
		if (rs.resupply_timer >= RESUPPLY_EVERY) {
			rs.resupply_timer -= RESUPPLY_EVERY;
			rs.reserve++;
		}
	} else {
		rs.resupply_timer = 0;
	}
	if (rifle && rs.magazine == 0 && rs.reserve > 0 && rs.cooldown <= 0 && !rs.reloading()) rs.reload_time = rs.reload_total;
	if (!rifle && cs.magazine == 0 && cs.reserve > 0 && !cs.reloading()) cs.reload_time = cs.spec().reload;

	bool can_shoot = ready && (captured || using_pad_ || touch_->active);
	if (rifle) {
		// One shot per press (no automatic fire); the bolt cycles in 0.3 s, so shots can follow quickly.
		bool want_fire = (in->is_action_just_pressed("fire") && can_shoot) || touch_->fire;
		if (autopilot) want_fire = std::fmod(autopilot_time_, 3.0f) < delta;
		if (want_fire && ready) fire();
	} else if (((cs.spec().automatic ? in->is_action_pressed("fire") : in->is_action_just_pressed("fire")) && can_shoot) || touch_->fire ||
			(cs.spec().automatic && touch_->fire_held)) {
		fire_carbine(); // carbine and SMG: automatic while held; shotgun and DMR: one shot per press
	}
	touch_->fire = false;

	// ---- Health: comes back after a few seconds out of fire; medkits (H) heal faster ----
	since_hurt_ += delta;
	hurt_flash_ = std::max(0.0f, hurt_flash_ - delta * 2.0f);
	if (in->is_action_just_pressed("medkit") && !is_dead()) {
		if (medkits_ <= 0) game_->show_message("NO MEDKITS LEFT", 1.5f);
		else if (health_ >= max_health_ - 1.0f) game_->show_message("HEALTH IS FULL", 1.2f);
		else if (heal_left_ <= 0) {
			medkits_--;
			heal_left_ = MEDKIT_HEAL;
			game_->show_message(vformat(U("MEDKIT · +%d HEALTH · %d LEFT"), int(MEDKIT_HEAL), medkits_), 2.0f);
		}
	}
	if (heal_left_ > 0) {
		float h = std::min(heal_left_, MEDKIT_HEAL / MEDKIT_TIME * delta);
		heal_left_ -= h;
		health_ = std::min(max_health_, health_ + h);
		if (health_ >= max_health_) heal_left_ = 0;
	}
	if (since_hurt_ > HEALTH_DELAY && health_ < max_health_) health_ = std::min(max_health_, health_ + HEALTH_RATE * delta);
}

void Player::fire() {
	RifleState &rs = rifle_state_;
	if (rs.reloading() || rs.cooldown > 0) return;
	if (rs.magazine <= 0) {
		if (rs.reserve > 0) rs.reload_time = rs.reload_total;
		else sound().dry_fire();
		return;
	}
	rs.magazine--;
	rs.cooldown = RifleState::BOLT;
	sound().rifle_shot();
	sound().bolt();
	bool body_shown = body_ && body_->is_visible();
	flash_->set_visible(rs.aim < 0.85f && !body_shown);
	if (body_flash_) body_flash_->set_visible(body_shown);
	flash_timer_ = 0.05f;

	// The round leaves along the line of sight (sway included), plus spread from the hip;
	// laid on by auto-aim it goes exactly where the sniper put it.
	Transform3D cam = camera_->get_global_transform();
	Vector3 dir = shot_direction();
	float hip_spread = (1.0f - rs.aim) * 0.035f * (locked_ ? 0.0f : (body_shown ? 0.3f : 1.0f));
	if (hip_spread > 0) {
		Vector3 right = cam.basis.get_column(0), up = cam.basis.get_column(1);
		dir = (dir + right * (float(std::rand()) / RAND_MAX - 0.5f) * hip_spread + up * (float(std::rand()) / RAND_MAX - 0.5f) * hip_spread).normalized();
	}
	// A rifle round destroys a robot wherever it lands: 150 to the head, 100 to the body.
	launch(dir, MUZZLE_VELOCITY, 100.0f, 150.0f);

	float kick = stance_ == Stance::Prone ? 0.012f : (stance_ == Stance::Crouch ? 0.022f : 0.03f);
	pitch_ += kick;
	recoil_ = kick * 0.7f;
	if (using_pad_) Input::get_singleton()->start_joy_vibration(0, 0.35f, 0.8f, 0.15f);
}

void Player::fire_carbine() {
	CarbineState &cs = guns_[gun_];
	if (!cs.owned || cs.reloading() || cs.cooldown > 0) return;
	if (cs.magazine <= 0) {
		if (cs.reserve > 0) cs.reload_time = cs.spec().reload;
		else { sound().dry_fire(); cs.cooldown = 0.3f; }
		return;
	}
	cs.magazine--;
	const GunSpec &sp = cs.spec();
	cs.cooldown = sp.fire;
	sound().gun_shot(int(cs.type));
	cs.heat = std::min(1.0f, cs.heat + (sp.automatic ? 0.12f : 0.3f));
	cs.since_shot = 0;
	bool body_shown = body_ && body_->is_visible();
	if (carbine_flash_) carbine_flash_->set_visible(!body_shown);
	if (body_flash_) body_flash_->set_visible(body_shown);
	flash_timer_ = 0.04f;
	Transform3D cam = camera_->get_global_transform();
	Vector3 aim_dir = shot_direction();
	// Auto-aim tightens the group, but a shotgun still spreads its pellets.
	float spread = cs.spread() * (locked_ && sp.pellets == 1 ? 0.3f : 1.0f);
	Vector3 right = cam.basis.get_column(0), up = cam.basis.get_column(1);
	for (int i = 0; i < sp.pellets; i++) {
		Vector3 dir = (aim_dir + right * (float(std::rand()) / RAND_MAX - 0.5f) * 2.0f * spread + up * (float(std::rand()) / RAND_MAX - 0.5f) * 2.0f * spread).normalized();
		launch(dir, sp.speed, sp.damage, sp.head_damage);
	}
	// Climbing recoil with a little sideways wander (a hard shove from the shotgun).
	pitch_ += sp.kick + cs.heat * 0.006f;
	yaw_ += (float(std::rand()) / RAND_MAX - 0.5f) * sp.kick;
	recoil_ = std::min(0.05f, recoil_ + sp.kick * 0.7f);
	if (using_pad_) Input::get_singleton()->start_joy_vibration(0, 0.2f, 0.5f, 0.06f);
}

// A round leaving the eye along `dir`, bore tilted for a 100 m zero. Every shot is
// heard, and rounds passing close to enemies send them diving for cover.
void Player::launch(const Vector3 &dir, float speed, float body_damage, float head_damage) {
	Vector3 eye = eye_position();
	float t = ZERO_RANGE / speed;
	float zero = std::atan2(0.5f * BULLET_GRAVITY * t * t, ZERO_RANGE);
	float horizontal = Vector2(dir.x, dir.z).length();
	float pitch = std::atan2(dir.y, horizontal) + zero;
	Vector3 flat = horizontal > 1e-6f ? Vector3(dir.x, 0, dir.z) / horizontal : Vector3(0, 0, -1);
	Bullet b;
	b.pos = eye;
	b.vel = (flat * std::cos(pitch) + Vector3(0, std::sin(pitch), 0)) * speed;
	b.speed = speed;
	const float power = (boosts_[BOOST_DAMAGE] > 0 ? 2.0f : 1.0f) * damage_mult_;   // Double Damage gift, rifling upgrade
	b.body_damage = body_damage * power;
	b.head_damage = head_damage * power;
	bullets_.push_back(b);
	game_->player_fired(get_global_position(), eye, dir);
}

// Rounds fly with gravity; each physics tick tests the swept segment.
void Player::step_bullets(float delta) {
	if (bullets_.empty()) return;
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	TypedArray<RID> exclude;
	exclude.push_back(get_rid());
	Vector3 muzzle = (body_ && body_->is_visible() && body_muzzle_) ? body_muzzle_->get_global_position()
			: (weapon_ == Weapon::Carbine && gun_flashes_[gun_]) ? gun_flashes_[gun_]->get_global_position() : flash_->get_global_position();
	for (size_t i = 0; i < bullets_.size();) {
		Bullet &b = bullets_[i];
		Vector3 start = b.pos;
		b.vel.y -= BULLET_GRAVITY * delta;
		Vector3 end = start + b.vel * delta;
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(start, end, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN, exclude);
		Dictionary hit = space->intersect_ray(q);
		// The first tracer segment starts at the muzzle so the shot reads from the hip.
		Vector3 draw_from = (b.age == 0 && !is_scoped()) ? muzzle : start;
		b.age += delta;
		// Birds and drones are not physics bodies: test the same segment against them.
		Vector3 sky_end = hit.is_empty() ? end : Vector3(hit["position"]);
		if (game_->bullet_vs_flyers(start, sky_end, b.body_damage)) {
			game_->effects().tracer(draw_from, sky_end, false);
			bullets_.erase(bullets_.begin() + i);
			continue;
		}
		if (!hit.is_empty()) {
			Vector3 p = hit["position"];
			game_->effects().tracer(draw_from, p, false);
			Object *collider = hit["collider"];
			game_->player_hit(collider, p, b.age * b.speed, b.body_damage, b.head_damage);
			bullets_.erase(bullets_.begin() + i);
			continue;
		}
		game_->effects().tracer(draw_from, end, false);
		b.pos = end;
		if (b.age > MAX_FLIGHT) {
			bullets_.erase(bullets_.begin() + i);
			continue;
		}
		i++;
	}
}

void Player::face(const Vector3 &point) {
	Vector3 d = point - get_global_position();
	yaw_ = std::atan2(-d.x, -d.z);
	pitch_ = std::atan2(d.y - 1.6f, Vector2(d.x, d.z).length()); // from eye height
}

void Player::damage(float amount, const Vector3 &from) {
	if (god_mode || is_dead() || fell_in_trap()) return;
	if (driving_) {
		amount = game_->vehicle_absorb(amount);   // the vehicle's armour takes most of it
		if (amount <= 0.0f) return;
	}
	game_->player_hurt(amount);
	if (boosts_[BOOST_SKIN] > 0) amount *= 0.5f;   // Iron Skin gift
	// Armour plates soak up part of each hit while they last.
	float absorbed = std::min(armor_, amount * ARMOR_ABSORB);
	armor_ -= absorbed;
	health_ = std::max(0.0f, health_ - (amount - absorbed));
	sound().hurt();
	since_hurt_ = 0;
	hurt_flash_ = 1.0f;
	// Direction of the shooter relative to where the player looks (for the HUD arrow).
	Vector3 d = from - get_global_position();
	hurt_dir_ = std::remainder(std::atan2(-d.x, -d.z) - yaw_, 6.2831853f);
}

void Player::fall_in_trap(const Vector3 &pit) {
	if (god_mode || is_dead() || fell_in_trap()) return;
	trap_time_ = 0.0f;
	trap_from_ = get_global_position();
	trap_pit_ = pit;
	sprinting_ = false;
	heal_left_ = 0;
}

bool Player::add_medkits(int n) {
	if (medkits_ >= MAX_MEDKITS) return false;
	medkits_ = std::min(MAX_MEDKITS, medkits_ + n);
	return true;
}

void Player::refill_ammo() {
	rifle_state_.reserve = std::max(rifle_state_.reserve, 40);
	add_missiles(2);
	for (CarbineState &g : guns_)
		if (g.owned) g.reserve = std::max(g.reserve, g.spec().pickup_rounds * 2);
}

void Player::lose_power(float share) {
	if (god_mode || is_dead()) return;
	health_ = std::max(1.0f, health_ * (1.0f - share));
	armor_ *= 1.0f - share;
	heal_left_ = 0;
	since_hurt_ = 0;
	hurt_flash_ = 1.0f;
	sound().hurt();
}

// ---- Third-person body: the whole sniper, animated, the rifle at the shoulder ----

void Player::build_body() {
	Outfit o = sniper_outfit();
	Node3D *man = humans::create(false, o);
	if (!man) return;
	body_ = memnew(Node3D);
	add_child(body_);
	man->set_rotation(Vector3(0, 3.14159265f, 0));   // the model faces +Z, the player -Z
	body_->add_child(man);
	body_sk_ = humans::skeleton(man);
	body_anim_ = humans::add_animator(man);
	// A plate carrier and belt over the snow suit, in white canvas like the suit.
	attach_vest(body_sk_, Materials::pbr_local("cloth", 9.0f, Color(0.88f, 0.9f, 0.92f), 0.95f));
	if (body_sk_) {
		for (int i = 0; i < body_sk_->get_child_count(); i++) {
			if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(body_sk_->get_child(i))) mi->set_extra_cull_margin(2.0f);
		}
	}
	// The rifle rides on the player, at the right shoulder, pitched with the view;
	// the hands are bent onto it every frame (see step_body).
	body_rifle_ = memnew(Node3D);
	add_child(body_rifle_);
	body_sniper_ = memnew(Node3D);
	body_rifle_->add_child(body_sniper_);
	if (!add_rifle_model(body_sniper_, 1.15f, 0.5f, true)) {
		Ref<BoxMesh> b;
		b.instantiate();
		b->set_size(Vector3(0.05f, 0.09f, 1.1f));
		MeshInstance3D *mi = memnew(MeshInstance3D);
		mi->set_mesh(b);
		mi->set_material_override(Materials::solid(Color(0.2f, 0.17f, 0.12f), 0.7f));
		mi->set_position(Vector3(0, 0, -0.5f));
		body_sniper_->add_child(mi);
	}
	// The guns taken from enemies, butt in the shoulder like the rifle.
	for (int i = 0; i < GUN_COUNT; i++) {
		body_guns_[i] = build_gun_mesh(Gun(i), true);
		body_guns_[i]->set_position(Vector3(0, 0.03f, -0.47f));
		body_guns_[i]->set_visible(false);
		body_rifle_->add_child(body_guns_[i]);
	}
	body_muzzle_ = memnew(Node3D);
	body_muzzle_->set_position(Vector3(0, 0.02f, -1.08f));
	body_rifle_->add_child(body_muzzle_);
	Ref<SphereMesh> ball;
	ball.instantiate();
	ball->set_radius(0.08f);
	ball->set_height(0.16f);
	body_flash_ = memnew(MeshInstance3D);
	body_flash_->set_mesh(ball);
	body_flash_->set_material_override(Materials::glow(Color(1.0f, 0.8f, 0.4f), 6.0f));
	body_flash_->set_scale(Vector3(1, 1, 2.5f));
	body_flash_->set_visible(false);
	body_flash_->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	body_muzzle_->add_child(body_flash_);
}

// Third person: the camera sits behind the right shoulder (pulled in front of walls
// and hills); looking through the scope or the carbine's sights is first person.
void Player::step_camera() {
	float aim = std::max(rifle_state_.aim, guns_[gun_].aim);
	float tp = (third_person_ && body_ && !is_dead()) ? std::clamp(1.0f - aim * 1.6f, 0.0f, 1.0f) : 0.0f;
	// Face view: in front of him and a little to the side, turned round to look at
	// his face from his left (the rifle is on his right). Only the camera moves; he
	// walks, turns and aims exactly as before.
	face_cam_ = face_view_ && tp > 0.5f;
	Vector3 off = face_cam_ ? Vector3(-0.4f, 0.0f, -1.75f) : Vector3(0.55f, 0.32f, 2.7f) * tp;
	if (tp > 0) {
		Vector3 from = head_->get_global_position();
		Vector3 to = head_->get_global_transform().xform(off);
		TypedArray<RID> exclude;
		exclude.push_back(get_rid());
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(from, to, LAYER_WORLD, exclude);
		Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(q);
		if (!hit.is_empty()) {
			float d = std::max(0.0f, (Vector3(hit["position"]) - from).length() - 0.25f);
			off = off.normalized() * d;
		}
	}
	camera_->set_position(off);
	camera_->set_rotation(face_cam_ ? Vector3(-0.02f, 3.14159265f + 0.22f, 0) : Vector3());
	// Debug: --body-cam looks at the sniper from the right side.
	static const bool side_cam = OS::get_singleton()->get_cmdline_user_args().has("--body-cam");
	if (side_cam && tp > 0) {
		camera_->set_position(Vector3(2.4f, -0.35f, -0.7f));
		camera_->set_rotation(Vector3(0, 1.5708f, 0));
	}
	if (body_) {
		bool show = tp > 0.05f;
		body_->set_visible(show);
		body_rifle_->set_visible(show);
		if (body_sniper_) body_sniper_->set_visible(weapon_ == Weapon::Rifle);
		for (int i = 0; i < GUN_COUNT; i++) if (body_guns_[i]) body_guns_[i]->set_visible(weapon_ == Weapon::Carbine && i == gun_);
		if (!show && body_flash_) body_flash_->set_visible(false);
	}
}

void Player::step_body(float delta, float speed) {
	if (!body_ || !body_->is_visible() || !body_sk_) return;
	// Prone: the body lies down forward, chest over the player's position.
	float lie = stance_ == Stance::Prone ? 1.0f : 0.0f;
	body_lean_ += (lie - body_lean_) * std::min(1.0f, delta * 6.0f);
	body_->set_rotation(Vector3(-1.5708f * body_lean_, 0, 0));
	body_->set_position(Vector3(0, 0.06f * body_lean_, 1.2f * body_lean_));

	if (body_anim_) {
		const char *name = "Idle";
		float rate = 1.0f;
		if (stance_ == Stance::Crouch) {
			name = speed > 0.3f ? "Crouch_Fwd" : "Crouch_Idle";
			rate = speed > 0.3f ? speed / 1.6f : 1.0f;
		} else if (stance_ == Stance::Stand) {
			if (speed > 5.0f) { name = "Sprint"; rate = speed / 5.6f; }
			else if (speed > 2.0f) { name = "Jog_Fwd"; rate = speed / 2.6f; }
			else if (speed > 0.3f) { name = "Walk"; rate = speed / 1.3f; }
		}
		StringName n(name);
		if (n != body_anim_name_) {
			if (body_anim_->has_animation(n)) body_anim_->play(n, 0.2);
			body_anim_name_ = n;
		}
		body_anim_->set_speed_scale(rate);
		body_anim_->advance(delta);
	}

	Skeleton3D *sk = body_sk_;
	Transform3D to_sk = sk->get_global_transform().affine_inverse() * get_global_transform();
	auto D = [&](const Vector3 &v) { return to_sk.basis.xform(v).normalized(); };
	// Lean the chest with the view (less when lying down).
	int spine = sk->find_bone("spine_03");
	if (spine >= 0) rotate_bone(sk, spine, Basis(D(Vector3(1, 0, 0)), pitch_ * 0.55f * (1.0f - body_lean_)));
	// The rifle butt in the right shoulder pocket, the barrel along the view.
	int shoulder = sk->find_bone("upperarm_r");
	Vector3 sh = shoulder >= 0 ? to_sk.affine_inverse().xform(sk->get_bone_global_pose(shoulder).origin) : Vector3(0.18f, 1.42f, 0);
	Vector3 butt = sh + Vector3(-0.06f, -0.04f, -0.06f);
	float kick = std::max(0.0f, rifle_state_.cooldown - (RifleState::BOLT - 0.1f)) * 0.8f;
	Transform3D rifle_xf(Basis(Vector3(1, 0, 0), pitch_ + kick), butt + Vector3(0, 0, kick * 0.3f));
	body_rifle_->set_transform(rifle_xf);

	// Hands onto the rifle (rifle space, -Z along the barrel).
	Transform3D rifle_to_sk = to_sk * rifle_xf;
	auto P = [&](const Vector3 &v) { return rifle_to_sk.xform(v); };
	auto R = [&](const Vector3 &v) { return rifle_to_sk.basis.xform(v).normalized(); };
	auto protract = [&](const char *bone, float angle) {
		int i = sk->find_bone(bone);
		if (i >= 0) rotate_bone(sk, i, Basis(D(Vector3(0, 1, 0)), angle));
	};
	protract("clavicle_l", -0.35f);
	protract("clavicle_r", 0.1f);
	pose_arm(sk, "r", P(Vector3(0.0f, -0.07f, -0.24f)), R(Vector3(1.0f, -0.5f, 0.3f)),
			R(Vector3(-0.12f, -0.34f, -0.93f)), R(Vector3(0.0f, 0.94f, -0.34f)), 1.0f);
	pose_arm(sk, "l", P(Vector3(-0.02f, -0.06f, -0.62f)), R(Vector3(-0.4f, -0.9f, 0.1f)),
			R(Vector3(0.45f, 0.15f, -0.88f)), R(Vector3(-0.85f, 0.1f, -0.4f)), 0.9f);
}

// ---- Auto-aim ----

bool Player::target_alive() const {
	const auto &robots = game_->ai().robots();
	const auto &tanks = game_->tanks().list();
	if (target_robot_ >= 0) return target_robot_ < int(robots.size()) && robots[target_robot_]->alive();
	if (target_tank_ >= 0) return target_tank_ < int(tanks.size()) && tanks[target_tank_].alive();
	Vector3 p;
	if (target_flyer_ >= 0) return game_->flyers().attacking_drone(target_flyer_, p);
	return false;
}

// Picks the target. Soldiers, robots and tanks are chosen exactly as they always were
// (scan_ground_targets). On top of that, a drone that is attacking the sniper is snapped
// onto, unless the enemy already chosen is itself shooting at him: an attacking drone
// beats a soldier who is not firing, never one who is. Tab moves between them.
void Player::scan_targets(bool skip_current) {
	const int prev_drone = target_flyer_;
	const bool was_drone = prev_drone >= 0;
	const bool had_prev = target_has_prev_;
	const int prev_robot = target_robot_, prev_tank = target_tank_;
	target_flyer_ = -1;
	// Tab on a drone: back to the ground enemies, picked fresh.
	scan_ground_targets(skip_current && !was_drone);
	const bool ground = target_robot_ >= 0 || target_tank_ >= 0;
	int drone = pick_drone(skip_current ? -1 : prev_drone, skip_current ? prev_drone : -1);
	if (drone < 0) return;
	bool take = false;
	if (skip_current) {
		// Tab on a soldier with no other ground enemy to go to: the drone is next.
		// Tab on a drone with no ground enemy in sight: the next drone.
		take = was_drone ? !ground : (!ground || (target_robot_ == prev_robot && target_tank_ == prev_tank));
	} else if (!ground) {
		take = true;
	} else {
		bool shooting = false;
		if (target_robot_ >= 0) shooting = game_->ai().robots()[target_robot_]->since_fired < 6.0f;
		if (target_tank_ >= 0) shooting = game_->tanks().list()[target_tank_].since_shot < 8.0f;
		take = !shooting;
	}
	if (!take) return;
	target_robot_ = target_tank_ = -1;
	target_flyer_ = drone;
	target_has_prev_ = drone == prev_drone && had_prev;
}

// The attacking drone to lay on: in range, nothing solid (or a civilian) in the way,
// closest and nearest the crosshair first. `prefer` (the current one) is kept unless
// another is clearly more urgent; `skip` is left out (Tab).
int Player::pick_drone(int prefer, int skip) const {
	const Flyers &fl = game_->flyers();
	const Vector3 eye = eye_position();
	const Vector3 fwd = -head_->get_global_transform().basis.get_column(2);
	const float range = weapon_ == Weapon::Rifle ? 220.0f : 160.0f;
	struct Cand { int i; float score; Vector3 p; };
	std::vector<Cand> cands;
	for (int i = 0; i < fl.size(); i++) {
		Vector3 p;
		if (i == skip || !fl.attacking_drone(i, p)) continue;
		Vector3 d = p - eye;
		float dist = d.length();
		if (dist > range || dist < 0.8f) continue;
		float angle = std::acos(std::clamp(fwd.dot(d / dist), -1.0f, 1.0f));
		float score = dist + angle * 70.0f - (i == prefer ? 60.0f : 0.0f);
		cands.push_back({ i, score, p });
	}
	if (cands.empty()) return -1;
	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.score < b.score; });
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	TypedArray<RID> exclude;
	exclude.push_back(get_rid());
	int checked = 0;
	for (const Cand &c : cands) {
		if (++checked > 4) break;
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(eye, c.p, LAYER_WORLD | LAYER_CIVILIAN, exclude);
		if (space->intersect_ray(q).is_empty()) return c.i;
	}
	return -1;
}

// Picks the enemy to lay on: in sight from the eye with nothing (no wall, no civilian)
// in the way. Enemies that can see the sniper come first, then the closest and those
// nearest the crosshair; the current target is kept unless something more dangerous
// shows up. `skip_current` (Tab) moves on to the next one.
void Player::scan_ground_targets(bool skip_current) {
	const auto &robots = game_->ai().robots();
	const auto &tanks = game_->tanks().list();
	const Vector3 eye = eye_position();
	const Vector3 fwd = -head_->get_global_transform().basis.get_column(2);
	const bool rifle = weapon_ == Weapon::Rifle;
	const float range = AUTO_AIM_RANGE;   // only close enemies; far ones are aimed by hand
	struct Cand { int robot = -1, tank = -1; float score = 0; };
	std::vector<Cand> cands;
	// Within 15 m anything; farther only an enemy that is shooting at the sniper.
	const float attacker_range = rifle ? std::max(600.0f, float(camera_->get_far())) : 160.0f;
	bool attacking = false;
	auto score_of = [&](const Vector3 &p, float &out) {
		Vector3 d = p - eye;
		float dist = d.length();
		if (dist > (attacking ? attacker_range : range) || dist < 0.5f) return false;
		float angle = std::acos(std::clamp(fwd.dot(d / dist), -1.0f, 1.0f));
		out = dist + angle * 70.0f;
		return true;
	};
	for (int i = 0; i < int(robots.size()); i++) {
		const Robot *r = robots[i];
		Cand c;
		// Attacking: it shot at the sniper in the last 6 s.
		attacking = r->alive() && r->since_fired < 6.0f;
		if (!r->alive() || !score_of(r->chest(), c.score)) continue;
		if (attacking) c.score -= 300.0f;
		if (r->sees_player) c.score -= 200.0f;
		if (r->state == RobotState::Engage) c.score -= 80.0f;
		if (i == target_robot_) {
			if (skip_current) continue;
			c.score -= 60.0f;
		}
		c.robot = i;
		cands.push_back(c);
	}
	for (int i = 0; i < int(tanks.size()); i++) {
		const Tank &t = tanks[i];
		Cand c;
		attacking = t.alive() && t.since_shot < 8.0f;   // it fired at the sniper
		if (!t.alive() || !score_of(tank_point(t), c.score)) continue;
		if (attacking) c.score -= 300.0f;
		c.score += t.sees ? -220.0f : 40.0f;
		if (i == target_tank_) {
			if (skip_current) continue;
			c.score -= 60.0f;
		}
		c.tank = i;
		cands.push_back(c);
	}
	std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.score < b.score; });

	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	TypedArray<RID> exclude;
	exclude.push_back(get_rid());
	auto clear = [&](Object *body, const Vector3 &to) {
		Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(eye, to, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN, exclude);
		Dictionary hit = space->intersect_ray(q);
		Object *hit_body = hit.is_empty() ? nullptr : static_cast<Object *>(hit["collider"]);
		return hit.is_empty() || hit_body == body;
	};
	int checked = 0;
	for (const Cand &c : cands) {
		if (++checked > 8) break;
		if (c.robot >= 0) {
			Robot *r = robots[c.robot];
			// The rifle kills anywhere, so the big chest first; the carbine wants the head.
			bool head_first = !rifle;
			for (int k = 0; k < 2; k++) {
				bool head = (k == 0) == head_first;
				if (clear(r, robot_point(r, head))) {
					if (target_robot_ != c.robot) target_has_prev_ = false;
					target_robot_ = c.robot;
					target_tank_ = -1;
					target_head_ = head;
					return;
				}
			}
		} else {
			const Tank &t = tanks[c.tank];
			if (clear(t.body, tank_point(t))) {
				if (target_tank_ != c.tank) target_has_prev_ = false;
				target_tank_ = c.tank;
				target_robot_ = -1;
				return;
			}
		}
	}
	if (!skip_current) target_robot_ = target_tank_ = -1;   // nothing in sight
}

// Follows the target this frame: the aim point and how fast it is moving.
bool Player::refresh_target(float delta) {
	Vector3 p;
	if (target_robot_ >= 0) {
		const Robot *r = game_->ai().robots()[target_robot_];
		p = robot_point(r, target_head_);
		target_label_ = vformat(U("%s · %d m"), r->is_soldier() ? "SOLDIER" : "ROBOT", int(std::round((p - eye_position()).length())));
	} else if (target_tank_ >= 0) {
		p = tank_point(game_->tanks().list()[target_tank_]);
		target_label_ = vformat(U("TANK · %d m"), int(std::round((p - eye_position()).length())));
	} else if (target_flyer_ >= 0) {
		const char *name = "DRONE";
		if (!game_->flyers().attacking_drone(target_flyer_, p, &name)) {
			target_has_prev_ = false;
			return false;
		}
		target_label_ = vformat(U("%s · %d m"), name, int(std::round((p - eye_position()).length())));
	} else {
		target_has_prev_ = false;
		return false;
	}
	const bool same = target_has_prev_;
	if (target_has_prev_ && delta > 0) {
		Vector3 v = (p - target_prev_) / delta;
		// A jump (teleport, crouch): ignore. A diving drone really is that fast.
		if (v.length() > (target_flyer_ >= 0 ? 60.0f : 30.0f)) v = Vector3();
		target_vel_ = target_vel_.lerp(v, std::min(1.0f, delta * 6.0f));
	} else {
		target_vel_ = Vector3();
	}
	target_prev_ = p;
	target_has_prev_ = true;
	// Smoothed, so a crouch or an animation step does not jerk the view.
	target_point_ = same ? target_point_.lerp(p, std::min(1.0f, delta * 12.0f)) : p;
	return true;
}

// The direction to fire so the round meets the target: led for its movement and
// raised for the drop (net of the 100 m zero that launch() adds).
bool Player::aim_solution(Vector3 &dir) const {
	const float speed = weapon_ == Weapon::Rifle ? MUZZLE_VELOCITY : guns_[gun_].spec().speed;
	const Vector3 eye = eye_position();
	Vector3 p = target_point_;
	for (int i = 0; i < 2; i++) p = target_point_ + target_vel_ * ((p - eye).length() / speed);
	Vector3 d = p - eye;
	float x = Vector2(d.x, d.z).length();
	if (x < 0.3f) return false;
	float t = x / speed;
	float zt = ZERO_RANGE / speed;
	float zero = std::atan2(0.5f * BULLET_GRAVITY * zt * zt, ZERO_RANGE);
	float pitch = std::atan2(d.y + 0.5f * BULLET_GRAVITY * t * t, x) - zero;
	Vector3 flat(d.x / x, 0, d.z / x);
	dir = flat * std::cos(pitch) + Vector3(0, std::sin(pitch), 0);
	return true;
}

Vector3 Player::shot_direction() {
	Vector3 dir;
	if (auto_aim_ && locked_ && has_target() && aim_solution(dir)) return dir;
	// Face view: the camera looks back at him, so he fires where his head points.
	if (face_cam_) return -head_->get_global_transform().basis.get_column(2);
	Transform3D cam = camera_->get_global_transform();
	Vector3 fwd = -cam.basis.get_column(2);
	if (camera_->get_position().length_squared() < 0.0001f) return fwd;
	// Third person: the round goes from the eye to whatever the screen centre is on.
	TypedArray<RID> exclude;
	exclude.push_back(get_rid());
	Vector3 far = cam.origin + fwd * 2000.0f;
	Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(cam.origin, far, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN, exclude);
	Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(q);
	Vector3 p = hit.is_empty() ? far : Vector3(hit["position"]);
	Vector3 d = p - eye_position();
	return d.length() > 0.5f ? d.normalized() : fwd;
}

} // namespace zama

namespace zama {

void Player::apply_loadout(const Loadout &l) {
	max_health_ = l.max_health;
	health_ = max_health_;
	armor_ = std::min(MAX_ARMOR, l.start_armor);
	damage_mult_ = l.damage;
	rifle_state_.mag = RifleState::MAG + l.extra_mag;
	rifle_state_.magazine = rifle_state_.mag;
	rifle_state_.reload_total = RifleState::RELOAD * l.reload;
	rifle_state_.zoom_levels = std::clamp(l.zoom_levels, 1, 3);
	grenades_ = max_grenades_ = l.grenades;
	medkits_ = l.medkits;
}

void Player::set_driving(bool on) {
	if (on == driving_) return;
	driving_ = on;
	set_velocity(Vector3());
	if (on) {
		set_stance(Stance::Stand);
		rifle_state_.aim = 0;
		for (CarbineState &g : guns_) g.aim = 0;
		scope_toggled_ = false;
		set_collision_layer(0);
		set_collision_mask(0);
		if (view_model_) view_model_->set_visible(false);
		if (body_) body_->set_visible(false);
	} else {
		set_collision_layer(LAYER_PLAYER);
		set_collision_mask(LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN | LAYER_VEHICLE);
		camera_->make_current();
		pitch_ = 0;
	}
}

void Player::melee() {
	melee_cooldown_ = 0.6f;
	melee_anim_ = 0.35f;
	Vector3 fwd = -get_global_transform().basis.get_column(2);
	fwd.y = 0;
	fwd = fwd.normalized();
	game_->melee_attack(get_global_position(), fwd);
}

void Player::throw_grenade() {
	if (grenades_ <= 0) {
		game_->show_message("NO GRENADES LEFT", 1.2f);
		grenade_cooldown_ = 0.5f;
		return;
	}
	grenades_--;
	grenade_cooldown_ = 0.9f;
	melee_anim_ = 0.3f;
	Basis cam = camera_->get_global_transform().basis;
	Vector3 dir = -cam.get_column(2);
	Vector3 from = eye_position() + dir * 0.6f + Vector3(0, 0.1f, 0);
	// Thrown up and out: a little over 30 m on flat ground.
	Vector3 vel = dir * 15.0f + Vector3(0, 5.0f, 0) + get_velocity() * 0.5f;
	game_->throw_grenade(from, vel);
	game_->show_message(vformat(U("GRENADE OUT · %d LEFT"), grenades_), 1.2f);
}

void Player::fire_missile() {
	if (missiles_ <= 0) {
		game_->show_message("NO MISSILES LEFT", 1.2f);
		missile_cooldown_ = 0.5f;
		sound().dry_fire();
		return;
	}
	missiles_--;
	missile_cooldown_ = 1.2f;
	// Same aim as the rifle (auto-aim's lead included), from the right shoulder.
	Vector3 dir = shot_direction();
	Basis b = get_global_transform().basis;
	Vector3 from = eye_position() + dir * 0.9f + b.get_column(0).normalized() * 0.3f - Vector3(0, 0.15f, 0);
	game_->player_missile(from, dir);
	recoil_ += 0.03f;
	pitch_ += 0.03f;
	game_->show_message(vformat(U("MISSILE AWAY · %d LEFT"), missiles_), 1.2f);
}

} // namespace zama
