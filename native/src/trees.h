// Procedural trees built from a seed: a textured trunk and branches plus leaf /
// needle "cards" (alpha-tested quads). Each tree has two meshes:
//   near: full detail (whorls of fir fronds, or ~50 leaf clusters)
//   far:  a handful of large cards; swapped in by distance (visibility ranges)
// Card normals point away from the crown centre, so a tree is lit like a solid
// rounded shape instead of a pile of flat planes.
#pragma once

#include <godot_cpp/classes/array_mesh.hpp>

#include <cstdint>

namespace zama {

struct TreeMeshes {
	godot::Ref<godot::ArrayMesh> near_mesh;
	godot::Ref<godot::ArrayMesh> far_mesh;
	float height = 10.0f;
};

struct WorldStyle;
TreeMeshes make_fir(uint64_t seed, const WorldStyle &style);
TreeMeshes make_broadleaf(uint64_t seed, const WorldStyle &style);

// One grass clump (14 blades, 2 segments each). UV.y = 0 at the root, 1 at the tip.
godot::Ref<godot::ArrayMesh> make_grass_clump();

} // namespace zama
