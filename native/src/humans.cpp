#include "humans.h"
#include "materials.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/surface_tool.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <map>
#include <string>

using namespace godot;

namespace zama {
namespace humans {

namespace {

struct Body {
	Ref<PackedScene> scene;
	std::map<std::string, Ref<ArrayMesh>> baked;   // mesh node name -> mesh with rest positions in CUSTOM0
	Ref<Texture2D> albedo, normal;
	float height = 1.81f;
	Ref<ArrayMesh> robe;   // skirt of a thobe / abaya, body space
};

struct Assets {
	Body male, female;
	Ref<AnimationLibrary> lib;
	Ref<Shader> shader;
	std::map<std::string, Ref<ShaderMaterial>> materials;
	std::map<std::string, Ref<StandardMaterial3D>> robe_materials;
	std::map<std::string, Ref<Material>> brows;
	bool tried = false, ok = false;
};

Assets &assets() {
	static Assets a;
	return a;
}

// Rebuilds a mesh with each vertex's rest position in CUSTOM0 (RGBA float).
Ref<ArrayMesh> bake_rest(const Ref<Mesh> &src) {
	Ref<ArrayMesh> out;
	out.instantiate();
	Ref<ArrayMesh> am = src;
	if (am.is_valid()) {
		for (int i = 0; i < am->get_blend_shape_count(); i++) out->add_blend_shape(am->get_blend_shape_name(i));
		out->set_blend_shape_mode(am->get_blend_shape_mode());
	}
	for (int s = 0; s < src->get_surface_count(); s++) {
		Array arrays = src->surface_get_arrays(s);
		PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		PackedFloat32Array custom;
		custom.resize(verts.size() * 4);
		float *w = custom.ptrw();
		for (int v = 0; v < verts.size(); v++) {
			w[v * 4 + 0] = verts[v].x;
			w[v * 4 + 1] = verts[v].y;
			w[v * 4 + 2] = verts[v].z;
			w[v * 4 + 3] = 1.0f;
		}
		arrays[Mesh::ARRAY_CUSTOM0] = custom;
		int64_t flags = int64_t(Mesh::ARRAY_CUSTOM_RGBA_FLOAT) << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
		if (am.is_valid() && (am->surface_get_format(s) & Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS)) flags |= Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
		Array blend = am.is_valid() ? am->surface_get_blend_shape_arrays(s) : Array();
		out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, blend, Dictionary(), BitField<Mesh::ArrayFormat>(flags));
		out->surface_set_material(s, src->surface_get_material(s));
	}
	return out;
}

// The loose lower part of a thobe or abaya: an open, flaring tube from the waist to
// the ankles with soft vertical folds, sized from the body's hip section. It rides on
// the pelvis bone, so the legs move inside it like under real cloth.
Ref<ArrayMesh> build_robe(float hip_half_width) {
	const int SEG = 28;
	// height, half width, half depth (body space, +Z forward; hips centred at z -0.025)
	const float rings[][3] = {
		{ 1.09f, hip_half_width - 0.03f, 0.115f },
		{ 0.98f, hip_half_width + 0.02f, 0.145f },
		{ 0.80f, hip_half_width + 0.045f, 0.175f },
		{ 0.50f, hip_half_width + 0.06f, 0.205f },
		{ 0.25f, hip_half_width + 0.075f, 0.225f },
		{ 0.07f, hip_half_width + 0.085f, 0.24f },
	};
	const int RINGS = sizeof(rings) / sizeof(rings[0]);
	Ref<SurfaceTool> st;
	st.instantiate();
	st->begin(Mesh::PRIMITIVE_TRIANGLES);
	for (int r = 0; r < RINGS; r++) {
		float t = float(r) / float(RINGS - 1); // 0 at the waist, 1 at the hem
		for (int i = 0; i <= SEG; i++) {
			float a = 6.2831853f * float(i) / float(SEG);
			float fold = 1.0f + 0.045f * t * std::sin(a * 9.0f + t * 1.7f) + 0.02f * t * std::sin(a * 4.0f);
			st->set_uv(Vector2(float(i) / float(SEG), t));
			st->add_vertex(Vector3(std::sin(a) * rings[r][1] * fold, rings[r][0], -0.025f + std::cos(a) * rings[r][2] * fold));
		}
	}
	for (int r = 0; r + 1 < RINGS; r++) {
		for (int i = 0; i < SEG; i++) {
			int a = r * (SEG + 1) + i, b = a + 1, c = a + SEG + 1, d = c + 1;
			st->add_index(a); st->add_index(b); st->add_index(c);
			st->add_index(b); st->add_index(d); st->add_index(c);
		}
	}
	st->generate_normals();
	return st->commit();
}

Ref<StandardMaterial3D> robe_material(const Color &c) {
	std::string key = String(c.to_html()).utf8().get_data();
	auto &cache = assets().robe_materials;
	auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_albedo(Color(std::min(c.r, 0.86f), std::min(c.g, 0.86f), std::min(c.b, 0.86f)));
	m->set_roughness(0.95f);
	m->set_specular(0.25f);
	m->set_cull_mode(BaseMaterial3D::CULL_DISABLED); // the inside shows at the hem
	cache[key] = m;
	return m;
}

bool load_body(Body &b, const char *path) {
	b.scene = ResourceLoader::get_singleton()->load(path);
	if (b.scene.is_null()) return false;
	Node *inst = b.scene->instantiate();
	Skeleton3D *sk = Object::cast_to<Skeleton3D>(inst->find_child("Skeleton3D", true, false));
	if (sk) {
		for (int i = 0; i < sk->get_child_count(); i++) {
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(sk->get_child(i));
			if (!mi || mi->get_mesh().is_null()) continue;
			std::string name = String(mi->get_name()).utf8().get_data();
			b.baked[name] = bake_rest(mi->get_mesh());
			if (name != "Eyes" && name != "Eyebrows") {
				AABB box = mi->get_aabb();
				b.height = box.position.y + box.size.y;
				// Hip half width: the widest point of the body between 0.85 and 1.0 m.
				float hip = 0.17f;
				Array arrays = mi->get_mesh()->surface_get_arrays(0);
				PackedVector3Array v = arrays[Mesh::ARRAY_VERTEX];
				for (int k = 0; k < v.size(); k++) {
					if (v[k].y > 0.85f && v[k].y < 1.0f && std::abs(v[k].x) < 0.3f) hip = std::max(hip, std::abs(v[k].x));
				}
				b.robe = build_robe(hip);
				Ref<StandardMaterial3D> m = mi->get_mesh()->surface_get_material(0);
				if (m.is_valid()) {
					b.albedo = m->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
					b.normal = m->get_texture(BaseMaterial3D::TEXTURE_NORMAL);
				}
			}
		}
	}
	memdelete(inst);
	return sk != nullptr;
}

bool load() {
	Assets &a = assets();
	if (a.tried) return a.ok;
	a.tried = true;
	ResourceLoader *rl = ResourceLoader::get_singleton();
	if (!load_body(a.male, "res://assets/models/human-male.glb") || !load_body(a.female, "res://assets/models/human-female.glb")) {
		UtilityFunctions::push_warning("Human models missing (run tools/fetch_assets.py): using simple shapes.");
		return false;
	}
	a.shader = rl->load("res://shaders/human.gdshader");
	Ref<PackedScene> anims = rl->load("res://assets/models/human-anims.glb");
	if (a.shader.is_null() || anims.is_null()) return false;
	Node *inst = anims->instantiate();
	AnimationPlayer *src = Object::cast_to<AnimationPlayer>(inst->find_child("AnimationPlayer", true, false));
	if (src) {
		a.lib.instantiate();
		const char *keep[] = { "Idle", "Walk", "Jog_Fwd", "Sprint", "Death01", "Pistol_Aim_Neutral", "Crouch_Idle", "Crouch_Fwd", "Idle_Talking", "Hit_Chest" };
		for (const char *name : keep) {
			if (!src->has_animation(name)) continue;
			Ref<Animation> anim = src->get_animation(name)->duplicate(true);
			for (int t = anim->get_track_count() - 1; t >= 0; t--) {
				PackedStringArray parts = String(anim->track_get_path(t)).split("/");
				// Drop scale tracks and tracks on the armature itself.
				if (anim->track_get_type(t) == Animation::TYPE_SCALE_3D || parts.size() < 2) {
					anim->remove_track(t);
					continue;
				}
				anim->track_set_path(t, NodePath("Skeleton3D:" + parts[parts.size() - 1]));
			}
			String n(name);
			anim->set_loop_mode(n == "Death01" || n == "Hit_Chest" ? Animation::LOOP_NONE : Animation::LOOP_LINEAR);
			a.lib->add_animation(name, anim);
		}
	}
	memdelete(inst);
	a.ok = a.lib.is_valid() && a.lib->get_animation_list().size() > 0;
	return a.ok;
}

Ref<ShaderMaterial> dress(const Body &b, bool female, const Outfit &o, bool arms_only) {
	Assets &a = assets();
	std::string key = std::string(female ? "f" : "m") + (arms_only ? "A" : "") +
			String(o.shirt.to_html()).utf8().get_data() + String(o.pants.to_html()).utf8().get_data() +
			String(o.wrap_a.to_html()).utf8().get_data() + String(o.wrap_b.to_html()).utf8().get_data() +
			std::to_string(int(o.wrap_checked)) + std::to_string(int(o.head_cover)) + std::to_string(int(o.long_hair)) + String(o.hair.to_html()).utf8().get_data() + std::to_string(int(o.gloves_on)) + std::to_string(int(o.camo)) +
			std::to_string(int(o.long_sleeves)) + std::to_string(int(o.long_pants)) + std::to_string(int(o.skin * 100)) +
			String(o.camo_a.to_html()).utf8().get_data() + std::to_string(int(o.skin_tint.r * 100)) + "," + std::to_string(int(o.skin_tint.g * 100)) + "," + std::to_string(int(o.skin_tint.b * 100)) + String(o.gloves.to_html()).utf8().get_data();
	auto it = a.materials.find(key);
	if (it != a.materials.end()) return it->second;
	Ref<ShaderMaterial> m;
	m.instantiate();
	m->set_shader(a.shader);
	m->set_shader_parameter("albedo_tex", b.albedo);
	m->set_shader_parameter("normal_tex", b.normal);
	m->set_shader_parameter("has_normal", b.normal.is_valid());
	m->set_shader_parameter("shirt", o.shirt);
	m->set_shader_parameter("pants", o.pants);
	m->set_shader_parameter("shoes", o.shoes);
	m->set_shader_parameter("gloves", o.gloves);
	m->set_shader_parameter("gloves_on", o.gloves_on);
	m->set_shader_parameter("wrap_a", o.wrap_a);
	m->set_shader_parameter("wrap_b", o.wrap_b);
	m->set_shader_parameter("wrap_checked", o.wrap_checked);
	m->set_shader_parameter("head_cover", o.head_cover);
	m->set_shader_parameter("hair", o.hair);
	m->set_shader_parameter("long_hair", o.long_hair);
	m->set_shader_parameter("camo_on", o.camo);
	m->set_shader_parameter("camo_a", o.camo_a);
	m->set_shader_parameter("camo_b", o.camo_b);
	m->set_shader_parameter("camo_c", o.camo_c);
	m->set_shader_parameter("skin", o.skin);
	m->set_shader_parameter("skin_tint", Vector3(o.skin_tint.r, o.skin_tint.g, o.skin_tint.b));
	m->set_shader_parameter("sleeve_end", o.long_sleeves ? 0.67f : 0.4f);
	m->set_shader_parameter("pants_end", o.long_pants ? 0.1f : 0.5f);
	m->set_shader_parameter("body_scale", 1.81f / b.height);
	m->set_shader_parameter("arms_only", arms_only);
	// Woven cloth on the clothes (Poly Haven rough_linen); without it they stay plain.
	Ref<Texture2D> cloth_a = Materials::texture("res://assets/textures/cloth_albedo.jpg");
	Ref<Texture2D> cloth_n = Materials::texture("res://assets/textures/cloth_normal.jpg");
	m->set_shader_parameter("cloth_albedo", cloth_a);
	m->set_shader_parameter("cloth_normal", cloth_n);
	m->set_shader_parameter("has_cloth", cloth_a.is_valid() && cloth_n.is_valid());
	a.materials[key] = m;
	return m;
}

} // namespace

bool available() { return load(); }

Node3D *create(bool female, const Outfit &outfit, bool arms_only, const Ref<Material> &skin) {
	if (!load()) return nullptr;
	const Body &b = female ? assets().female : assets().male;
	Node3D *body = Object::cast_to<Node3D>(b.scene->instantiate());
	Skeleton3D *sk = skeleton(body);
	if (!sk) return body;
	Ref<ShaderMaterial> clothes = skin.is_null() ? dress(b, female, outfit, arms_only) : Ref<ShaderMaterial>();
	for (int i = 0; i < sk->get_child_count(); i++) {
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(sk->get_child(i));
		if (!mi) continue;
		String name = mi->get_name();
		auto it = b.baked.find(name.utf8().get_data());
		if (it != b.baked.end()) mi->set_mesh(it->second);
		if (name == "Eyebrows") {
			bool shown = !arms_only && skin.is_null() && !outfit.head_cover; // hidden under a head covering
			mi->set_visible(shown);
			if (shown) {
				// Coloured like the hair (the model's own eyebrow material is a pale placeholder).
				std::string key = std::string("brow") + String(outfit.hair.to_html()).utf8().get_data();
				Ref<Material> &brow = assets().brows[key];
				if (brow.is_null()) {
					Ref<StandardMaterial3D> sm;
					sm.instantiate();
					sm->set_albedo(outfit.hair * 0.8f);
					sm->set_roughness(0.8f);
					brow = sm;
				}
				mi->set_material_override(brow);
			}
		} else if (name == "Eyes") {
			if (arms_only) mi->set_visible(false);
		} else {
			mi->set_material_override(skin.is_valid() ? skin : Ref<Material>(clothes));
		}
	}
	if (outfit.robe && !arms_only && skin.is_null() && b.robe.is_valid()) {
		MeshInstance3D *robe = memnew(MeshInstance3D);
		robe->set_name("Robe");
		robe->set_mesh(b.robe);
		robe->set_material_override(robe_material(outfit.pants));
		attach(sk, "pelvis", robe, Transform3D());
	}
	return body;
}

AnimationPlayer *add_animator(Node3D *body) {
	if (!load() || !body) return nullptr;
	AnimationPlayer *ap = memnew(AnimationPlayer);
	body->add_child(ap); // root_node ".." = the body, so "Skeleton3D:bone" resolves
	ap->add_animation_library("", assets().lib);
	ap->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
	ap->play("Idle");
	ap->advance(0.0); // apply the first frame now: sleeping far actors are not advanced
	return ap;
}

Skeleton3D *skeleton(Node3D *body) {
	return body ? Object::cast_to<Skeleton3D>(body->find_child("Skeleton3D", true, false)) : nullptr;
}

void attach(Skeleton3D *sk, const char *bone, Node3D *child, const Transform3D &model_xf) {
	int idx = sk ? sk->find_bone(bone) : -1;
	if (idx < 0) {
		if (sk) sk->add_child(child);
		child->set_transform(model_xf);
		return;
	}
	BoneAttachment3D *att = memnew(BoneAttachment3D);
	sk->add_child(att);
	att->set_bone_name(bone);
	att->add_child(child);
	child->set_transform(sk->get_bone_global_rest(idx).affine_inverse() * model_xf);
}

void clear() {
	assets() = Assets();
}

} // namespace humans
} // namespace zama
