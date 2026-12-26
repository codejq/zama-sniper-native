// Small CC0 props from Poly Haven (tyres, jerry cans, ammo boxes, crates, steel drums)
// and the MakeHuman rucksack, loaded once from game/assets/props (see
// tools/fetch_assets.py). Each prop's parts are merged into one mesh with a surface
// per material, so a copy costs one draw per material and props can go in a MultiMesh.
#pragma once

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/aabb.hpp>

namespace zama {

enum class Prop { Tyre = 0, Jerrycan, AmmoBox, Crate, Barrel, COUNT };

namespace props {

// The merged mesh as modelled (metres, +Y up, base at y = 0; the tyre's axle is Z).
// Null if the files are missing.
godot::Ref<godot::Mesh> mesh(Prop p);
godot::AABB bounds(Prop p);
// A new MeshInstance3D of the prop scaled by `scale`, shadows on or off, drawn up to
// `range` metres away (0: no limit). Null if the files are missing.
godot::Node3D *make(Prop p, float scale = 1.0f, bool shadows = true, float range = 0.0f);
// The rucksack mesh (back panel centred at the origin, straps towards -Z). Null if missing.
godot::Ref<godot::Mesh> rucksack();
// Merges every MeshInstance3D under `root` (in root space) into one mesh with a
// surface per material. `root` is left as it is (the caller frees it).
godot::Ref<godot::ArrayMesh> merge(godot::Node *root);
void clear();

} // namespace props
} // namespace zama
