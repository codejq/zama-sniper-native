// Procedural "Green Valley" for the prototype: terrain in chunks with two detail
// levels, batched trees and rocks (MultiMesh), a village of enterable houses, a lake.
// Everything comes from one seed, so the same seed always builds the same world.
#pragma once

#include "common.h"
#include "quality.h"

#include "levels.h"
#include "trees.h"

#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace zama {

struct House {
	godot::Vector3 center;   // floor centre
	godot::Vector3 door;     // just outside the door
	godot::Vector3 inside;   // a point inside, used by civilians to hide
	float yaw;               // door faces +Z rotated by yaw
};

// A spike pit the sniper must walk around: stepping in is a fall to his death.
struct Trap {
	godot::Vector3 pos;   // centre of the pit at ground level
	float yaw;
};
constexpr float TRAP_HALF = 1.0f;   // the deadly opening is 2 x 2 m

// Something solid and tall that an enemy can hide behind: a tree trunk or a house.
struct Cover {
	godot::Vector3 pos;   // centre at ground level
	float radius;         // horizontal half size
};

class World {
public:
	World(uint64_t seed, const QualityPreset &q);

	// Builds all nodes under `parent`. Call once.
	void build(godot::Node3D *parent);
	// Swaps trees between the detailed and the far meshes around the viewer.
	// Cheap when the viewer has not moved much; call every frame.
	void update(const godot::Vector3 &viewer);

	// Ground height at a point (metres). Matches the collision shape.
	float height_at(float x, float z) const;
	bool is_water(float x, float z) const { return height_at(x, z) < WATER_LEVEL + 0.3f; }
	bool in_bounds(float x, float z, float margin = 8.0f) const;
	godot::Vector3 ground(float x, float z) const { return godot::Vector3(x, height_at(x, z), z); }

	// The deepest-water test: the lake floor is below this; lava burns here.
	bool in_lava(const godot::Vector3 &feet) const { return lava_ && feet.y < WATER_LEVEL + 0.25f && is_water(feet.x, feet.z); }
	struct Lake { godot::Vector3 center; float radius; };
	const std::vector<Lake> &lakes() const { return lakes_; }

	const std::vector<House> &houses() const { return houses_; }
	godot::Vector3 village_center() const { return village_; }
	godot::Vector3 player_start() const;
	// A random dry, walkable point at least `min_dist` from `away_from`.
	godot::Vector3 random_land_point(Rng &rng, const godot::Vector3 &away_from, float min_dist) const;

	// Cover within `radius` of a point (trunks and houses), appended to `out`.
	void covers_near(const godot::Vector3 &p, float radius, std::vector<Cover> &out) const;

	const std::vector<Trap> &traps() const { return traps_; }
	// The pit these feet are standing over, or nullptr.
	const Trap *trap_at(const godot::Vector3 &feet) const;
	// Red markers over every pit (the Trap Finder gift).
	void set_traps_revealed(bool on);

	int tree_count() const { return tree_count_; }
	int grass_count() const { return grass_count_; }
	// Ground material weights at a point: r=grass, g=rock, b=dirt, a=sand.
	godot::Color ground_weights(float x, float z) const;

private:
	float raw_height(float x, float z) const;
	void build_terrain(godot::Node3D *parent);
	void build_water(godot::Node3D *parent);
	void build_village(godot::Node3D *parent);
	void build_props(godot::Node3D *parent);   // crates, drums, jerry cans and tyres by the houses
	void build_trees_and_rocks(godot::Node3D *parent);
	void build_grass(godot::Node3D *parent);
	void build_traps(godot::Node3D *parent);
	godot::Vector3 normal_at(float x, float z) const;

	// Trees: every tree is in exactly one of the near MultiMeshes (around the viewer)
	// or its area's far MultiMesh. See docs/PLAN.md "Tree level of detail".
	struct Tree { godot::Transform3D xf; int variant; int cell; };
	struct FarCell { std::vector<godot::Ref<godot::MultiMesh>> per_variant; };
	void rebuild_trees(const godot::Vector3 &viewer);
	std::vector<TreeMeshes> variants_;
	std::vector<Tree> trees_;
	std::vector<FarCell> far_cells_;
	std::vector<godot::Ref<godot::MultiMesh>> near_mm_;
	std::vector<char> tree_is_near_;
	godot::Vector3 last_viewer_ = godot::Vector3(1e9, 0, 1e9);
	float near_dist_ = 60.0f;

	uint64_t seed_;
	QualityPreset q_;
	godot::Ref<godot::FastNoiseLite> noise_;
	godot::Ref<godot::FastNoiseLite> detail_;
	godot::Ref<godot::FastNoiseLite> forest_;
	godot::Vector3 village_;
	std::vector<Lake> lakes_;
	bool lava_ = false;
	float plateau_inner_ = 42.0f, plateau_outer_ = 70.0f;   // village flattening
	const WorldStyle &style_;
	std::vector<House> houses_;
	std::vector<Trap> traps_;
	godot::Node3D *trap_markers_ = nullptr;
	bool traps_revealed_ = false;
	void add_cover(const godot::Vector3 &p, float radius);
	std::vector<std::vector<Cover>> cover_grid_;   // 32 m cells
	int tree_count_ = 0;
	int grass_count_ = 0;
};

} // namespace zama
