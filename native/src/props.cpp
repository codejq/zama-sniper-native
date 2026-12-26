#include "props.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <vector>

using namespace godot;

namespace zama {
namespace props {

namespace {

const char *const FILES[int(Prop::COUNT)] = {
	"res://assets/props/tyre/old_tyre.gltf",
	"res://assets/props/jerrycan/metal_jerrycan_green.gltf",
	"res://assets/props/ammo_box/ammo_box.gltf",
	"res://assets/props/crate/old_military_crate.gltf",
	"res://assets/props/barrel/barrel_03.gltf",
};

struct Entry {
	bool tried = false;
	Ref<ArrayMesh> mesh;
	AABB box;
};
Entry g_props[int(Prop::COUNT)];
bool g_ruck_tried = false;
Ref<Mesh> g_ruck;

// One surface being merged: every part that uses the same material.
struct Merge {
	Ref<Material> mat;
	PackedVector3Array v, n;
	PackedFloat32Array t;
	PackedVector2Array uv;
	PackedInt32Array idx;
};

void collect(Node *node, const Transform3D &parent_xf, std::vector<Merge> &out) {
	Transform3D xf = parent_xf;
	if (Node3D *n3 = Object::cast_to<Node3D>(node)) xf = parent_xf * n3->get_transform();
	if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node)) {
		Ref<Mesh> m = mi->get_mesh();
		if (m.is_valid()) {
			const Basis nb = xf.basis.inverse().transposed();
			for (int s = 0; s < m->get_surface_count(); s++) {
				Ref<Material> mat = mi->get_material_override();
				if (mat.is_null()) mat = mi->get_surface_override_material(s);
				if (mat.is_null()) mat = m->surface_get_material(s);
				Merge *dst = nullptr;
				for (Merge &mg : out) {
					if (mg.mat == mat) dst = &mg;
				}
				if (!dst) {
					out.push_back(Merge());
					dst = &out.back();
					dst->mat = mat;
				}
				Array a = m->surface_get_arrays(s);
				PackedVector3Array v = a[Mesh::ARRAY_VERTEX];
				PackedVector3Array n = a[Mesh::ARRAY_NORMAL];
				PackedFloat32Array t = a[Mesh::ARRAY_TANGENT];
				PackedVector2Array uv = a[Mesh::ARRAY_TEX_UV];
				PackedInt32Array idx = a[Mesh::ARRAY_INDEX];
				const int base = dst->v.size();
				for (int i = 0; i < v.size(); i++) {
					dst->v.push_back(xf.xform(v[i]));
					dst->n.push_back(i < n.size() ? nb.xform(n[i]).normalized() : Vector3(0, 1, 0));
					if (t.size() >= (i + 1) * 4) {
						Vector3 tv = xf.basis.xform(Vector3(t[i * 4], t[i * 4 + 1], t[i * 4 + 2])).normalized();
						dst->t.push_back(tv.x);
						dst->t.push_back(tv.y);
						dst->t.push_back(tv.z);
						dst->t.push_back(t[i * 4 + 3]);
					} else {
						dst->t.push_back(1);
						dst->t.push_back(0);
						dst->t.push_back(0);
						dst->t.push_back(1);
					}
					dst->uv.push_back(i < uv.size() ? uv[i] : Vector2());
				}
				if (idx.is_empty()) {
					for (int i = 0; i < v.size(); i++) dst->idx.push_back(base + i);
				} else {
					for (int i = 0; i < idx.size(); i++) dst->idx.push_back(base + idx[i]);
				}
			}
		}
	}
	for (int i = 0; i < node->get_child_count(); i++) collect(node->get_child(i), xf, out);
}

Ref<ArrayMesh> merge_tree(Node *root) {
	std::vector<Merge> parts;
	collect(root, Transform3D(), parts);
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	for (Merge &mg : parts) {
		if (mg.v.is_empty()) continue;
		Array a;
		a.resize(Mesh::ARRAY_MAX);
		a[Mesh::ARRAY_VERTEX] = mg.v;
		a[Mesh::ARRAY_NORMAL] = mg.n;
		a[Mesh::ARRAY_TANGENT] = mg.t;
		a[Mesh::ARRAY_TEX_UV] = mg.uv;
		a[Mesh::ARRAY_INDEX] = mg.idx;
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a);
		mesh->surface_set_material(mesh->get_surface_count() - 1, mg.mat);
	}
	return mesh;
}

Entry &load(Prop p) {
	Entry &e = g_props[int(p)];
	if (e.tried) return e;
	e.tried = true;
	ResourceLoader *rl = ResourceLoader::get_singleton();
	if (!rl->exists(FILES[int(p)])) {
		UtilityFunctions::push_warning("Missing prop ", FILES[int(p)], " (run tools/fetch_assets.py --props)");
		return e;
	}
	Ref<PackedScene> scene = rl->load(FILES[int(p)]);
	if (scene.is_null()) return e;
	Node *root = scene->instantiate();
	if (!root) return e;
	Ref<ArrayMesh> mesh = merge_tree(root);
	memdelete(root);
	if (mesh->get_surface_count() == 0) return e;
	e.mesh = mesh;
	e.box = mesh->get_aabb();
	return e;
}

} // namespace

Ref<ArrayMesh> merge(Node *root) { return merge_tree(root); }

Ref<Mesh> mesh(Prop p) { return load(p).mesh; }

AABB bounds(Prop p) { return load(p).box; }

Node3D *make(Prop p, float scale, bool shadows, float range) {
	Entry &e = load(p);
	if (e.mesh.is_null()) return nullptr;
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(e.mesh);
	mi->set_scale(Vector3(scale, scale, scale));
	mi->set_cast_shadows_setting(shadows ? GeometryInstance3D::SHADOW_CASTING_SETTING_ON : GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	if (range > 0) mi->set_visibility_range_end(range);
	return mi;
}

Ref<Mesh> rucksack() {
	if (!g_ruck_tried) {
		g_ruck_tried = true;
		const char *path = "res://assets/props/rucksack/rucksack.obj";
		if (ResourceLoader::get_singleton()->exists(path)) g_ruck = ResourceLoader::get_singleton()->load(path);
	}
	return g_ruck;
}

void clear() {
	for (Entry &e : g_props) e = Entry();
	g_ruck = Ref<Mesh>();
	g_ruck_tried = false;
}

} // namespace props
} // namespace zama
