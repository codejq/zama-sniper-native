// Shared loading and dressing of the skinned people (CC0 Quaternius models from the
// browser game). Used by civilians, robots (as their frame) and the first-person arms.
//  * The animations live in human-anims.glb on plain nodes; they are retargeted once
//    to "Skeleton3D:<bone>" so every body can play them.
//  * Each body mesh is rebuilt once with its rest-pose positions in CUSTOM0, which
//    shaders/human.gdshader uses to paint clothes, hair and any face covering by region.
#pragma once

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

namespace zama {

struct Outfit {
	godot::Color shirt = godot::Color(0.4f, 0.4f, 0.4f);
	godot::Color pants = godot::Color(0.2f, 0.2f, 0.2f);
	godot::Color shoes = godot::Color(0.1f, 0.08f, 0.06f);
	godot::Color gloves = godot::Color(0.08f, 0.08f, 0.08f);
	bool gloves_on = false;
	godot::Color wrap_a = godot::Color(0.92f, 0.92f, 0.9f);
	godot::Color wrap_b = godot::Color(0.65f, 0.08f, 0.08f);
	bool wrap_checked = false;
	bool head_cover = true;   // balaclava / wrap with an eye slit (soldiers); civilians show their face
	godot::Color hair = godot::Color(0.12f, 0.08f, 0.05f);
	bool long_hair = false;
	bool camo = false;
	// Camouflage colours (olive by default; the sniper wears snow white).
	godot::Color camo_a = godot::Color(0.25f, 0.28f, 0.18f);
	godot::Color camo_b = godot::Color(0.35f, 0.32f, 0.22f);
	godot::Color camo_c = godot::Color(0.12f, 0.13f, 0.1f);
	float skin = 1.0f;
	godot::Color skin_tint = godot::Color(1, 1, 1);   // per channel; above 1 lightens
	bool long_sleeves = true;
	bool long_pants = true;
	bool robe = false;        // a loose ankle-length thobe / abaya skirt over the legs
};

namespace humans {

bool available();
// A new body (facing +Z, feet at the origin). `skin` overrides every body material
// (robots); otherwise the body is dressed with `outfit`. Returns null if the models
// are missing.
godot::Node3D *create(bool female, const Outfit &outfit, bool arms_only = false, const godot::Ref<godot::Material> &skin = godot::Ref<godot::Material>());
// An AnimationPlayer for a body from create(), in manual mode (call advance()).
godot::AnimationPlayer *add_animator(godot::Node3D *body);
godot::Skeleton3D *skeleton(godot::Node3D *body);
// Attaches `child` to `bone` so that, in the rest pose, it sits at `model_xf`
// (body space: +Y up, +Z forward, feet at the origin). It then follows the bone.
void attach(godot::Skeleton3D *sk, const char *bone, godot::Node3D *child, const godot::Transform3D &model_xf);
void clear();

} // namespace humans
} // namespace zama
