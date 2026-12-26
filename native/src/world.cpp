#include "world.h"

#include "materials.h"
#include "props.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/height_map_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/surface_tool.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

namespace {

constexpr float HALF = WORLD_SIZE * 0.5f;
constexpr int CHUNK = 64;                      // metres per terrain chunk
constexpr int CHUNKS = WORLD_SIZE / CHUNK;     // per side
constexpr float NEAR_LOD_END = 150.0f;         // detailed terrain up to here
constexpr int TREE_CELL = 128;                 // metres per far-tree area
constexpr int TREE_CELLS = WORLD_SIZE / TREE_CELL;
constexpr int GRASS_CELL = 32;                 // metres per grass patch
constexpr int GRASS_CELLS = WORLD_SIZE / GRASS_CELL;
constexpr int FIR_VARIANTS = 3, BROAD_VARIANTS = 3;

float smoothstep(float a, float b, float x) {
	float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

StaticBody3D *new_static_body(Node3D *parent, const String &name) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_name(name);
	body->set_collision_layer(LAYER_WORLD);
	body->set_collision_mask(0);
	parent->add_child(body);
	return body;
}

void add_shape(Node3D *body, const Ref<Shape3D> &shape, const Transform3D &xf) {
	CollisionShape3D *cs = memnew(CollisionShape3D);
	cs->set_shape(shape);
	cs->set_transform(xf);
	body->add_child(cs);
}

// Appends a box (placed by `xf`) with flat normals and UVs in metres / tex_size.
// On walls the texture's "up" follows the box's up axis.
void add_box(SurfaceTool *st, const Transform3D &xf, const Vector3 &size, float tex_size) {
	Vector3 h = size * 0.5f;
	const Vector3 n[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	for (const Vector3 &face : n) {
		bool horizontal = std::abs(face.y) > 0.5f;
		Vector3 u = horizontal ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		Vector3 v = face.cross(u);
		Vector3 c = face * h;
		Vector3 du = u * std::abs(u.dot(h)), dv = v * std::abs(v.dot(h));
		Vector3 p[4] = { c - du - dv, c + du - dv, c + du + dv, c - du + dv };
		Vector2 uv[4];
		for (int i = 0; i < 4; i++) {
			// Texture coordinates from the box-local position so neighbouring parts line up.
			Vector3 q = xf.basis.xform(p[i]);
			Vector3 w = q + xf.origin;
			if (horizontal) uv[i] = Vector2(w.x, w.z) / tex_size;
			else {
				Vector3 side = xf.basis.xform(v).normalized();
				uv[i] = Vector2(w.dot(side), -w.y) / tex_size;
			}
		}
		Vector3 wn = xf.basis.xform(face).normalized();
		int order[6] = { 0, 2, 1, 0, 3, 2 };
		// Godot treats clockwise triangles as front faces; for (v0,v1,v2) the front
		// normal is (v2-v0)x(v1-v0). Flip the order if that would point inwards.
		Vector3 tri_n = (p[2] - p[0]).cross(p[1] - p[0]);
		bool flip = tri_n.dot(face) > 0;
		for (int i = 0; i < 6; i++) {
			int k = order[flip ? 5 - i : i];
			st->set_normal(wn);
			st->set_uv(uv[k]);
			st->add_vertex(xf.xform(p[k]));
		}
	}
}

Ref<SurfaceTool> begin_tool() {
	Ref<SurfaceTool> st;
	st.instantiate();
	st->begin(Mesh::PRIMITIVE_TRIANGLES);
	return st;
}

MeshInstance3D *mesh_node(Node3D *parent, const String &name, const Ref<Mesh> &mesh, const Ref<Material> &mat) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_name(name);
	mi->set_mesh(mesh);
	if (mat.is_valid()) mi->set_material_override(mat);
	parent->add_child(mi);
	return mi;
}

// MultiMesh transform buffer layout: 12 floats per instance (3x4 row-major).
void put_xf(PackedFloat32Array &buf, int i, const Transform3D &t) {
	float *w = buf.ptrw() + i * 12;
	for (int r = 0; r < 3; r++) {
		w[r * 4 + 0] = t.basis.rows[r].x;
		w[r * 4 + 1] = t.basis.rows[r].y;
		w[r * 4 + 2] = t.basis.rows[r].z;
		w[r * 4 + 3] = t.origin[r];
	}
}

// A boulder: a sphere pushed in and out by layered noise, ridged a little and with a
// flattened underside so it sits in the ground. Mapped by world position (triplanar),
// so it needs no UVs; the seam vertices are welded for smooth shading.
Ref<Mesh> make_rock_mesh(uint64_t seed, const Ref<Material> &mat) {
	Ref<SphereMesh> base;
	base.instantiate();
	base->set_radius(0.9f);
	base->set_height(1.2f);
	base->set_radial_segments(16);
	base->set_rings(10);
	Array a = base->get_mesh_arrays();
	PackedVector3Array v = a[Mesh::ARRAY_VERTEX];
	PackedInt32Array idx = a[Mesh::ARRAY_INDEX];
	Ref<FastNoiseLite> noise;
	noise.instantiate();
	noise->set_seed(int(seed & 0x7fffffff));
	noise->set_frequency(0.9f);
	noise->set_fractal_octaves(3);
	for (int i = 0; i < v.size(); i++) {
		Vector3 p = v[i];
		Vector3 dir = p.length() > 0.001f ? p.normalized() : Vector3(0, 1, 0);
		float n = noise->get_noise_3dv(p * 1.7f);
		float ridge = 1.0f - std::abs(noise->get_noise_3dv(p * 3.1f + Vector3(9, 4, 2)));
		p += dir * (n * 0.26f + (ridge - 0.6f) * 0.08f);
		if (p.y < -0.22f) p.y = -0.22f + (p.y + 0.22f) * 0.25f;
		v.set(i, p);
	}
	Ref<SurfaceTool> st;
	st.instantiate();
	st->begin(Mesh::PRIMITIVE_TRIANGLES);
	for (int i = 0; i < idx.size(); i++) st->add_vertex(v[idx[i]]);
	st->index();
	st->generate_normals();
	st->set_material(mat);
	return st->commit();
}

Ref<MultiMesh> new_multimesh(const Ref<Mesh> &mesh) {
	Ref<MultiMesh> mm;
	mm.instantiate();
	mm->set_transform_format(MultiMesh::TRANSFORM_3D);
	mm->set_mesh(mesh);
	return mm;
}

void fill_multimesh(const Ref<MultiMesh> &mm, const std::vector<Transform3D> &xfs) {
	mm->set_instance_count(int(xfs.size()));
	if (xfs.empty()) return;
	PackedFloat32Array buf;
	buf.resize(int(xfs.size()) * 12);
	for (size_t i = 0; i < xfs.size(); i++) put_xf(buf, int(i), xfs[i]);
	mm->set_buffer(buf);
}

Vector3 tree_cell_origin(int c) {
	return Vector3(-HALF + (c % TREE_CELLS + 0.5f) * TREE_CELL, 0, -HALF + (c / TREE_CELLS + 0.5f) * TREE_CELL);
}

} // namespace

World::World(uint64_t seed, const QualityPreset &q) : seed_(seed), q_(q), style_(Levels::style()) {
	noise_.instantiate();
	noise_->set_noise_type(FastNoiseLite::TYPE_SIMPLEX_SMOOTH);
	noise_->set_seed(int32_t(seed & 0x7fffffff));
	noise_->set_frequency(style_.hill_freq);
	noise_->set_fractal_octaves(4);

	detail_.instantiate();
	detail_->set_noise_type(FastNoiseLite::TYPE_SIMPLEX);
	detail_->set_seed(int32_t((seed >> 8) & 0x7fffffff));
	detail_->set_frequency(0.05f);
	detail_->set_fractal_octaves(1);

	forest_.instantiate();
	forest_->set_noise_type(FastNoiseLite::TYPE_SIMPLEX);
	forest_->set_seed(int32_t((seed >> 16) & 0x7fffffff));
	forest_->set_frequency(0.011f);
	forest_->set_fractal_octaves(2);

	Rng rng(seed);
	float a = rng.range(0.0f, 6.2831853f);
	lava_ = style_.lava;
	if (style_.town) {
		// A city fills the middle of the map: a wide flat district.
		village_ = Vector3(std::cos(a) * 30.0f, 0, std::sin(a) * 30.0f - 40.0f);
		plateau_inner_ = 92.0f;
		plateau_outer_ = 125.0f;
	} else {
		village_ = Vector3(std::cos(a) * 70.0f, 0, std::sin(a) * 70.0f - 20.0f);
	}
	const Vector3 start(0, 0, HALF - 85.0f);
	if (style_.lake_radius > 0.0f) {
		// Across the valley from the village, turned aside if it would swallow the start.
		const float r = style_.lake_radius;
		const float offs[] = { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.5f, -1.5f };
		for (float off : offs) {
			float la = a + 3.14159265f + off;
			Vector3 c(std::cos(la) * 110.0f, 0, std::sin(la) * 95.0f);
			if (style_.town) c = Vector3(std::cos(la) * 175.0f, 0, std::sin(la) * 170.0f);
			c.x = std::clamp(c.x, -HALF + r * 1.6f + 20.0f, HALF - r * 1.6f - 20.0f);
			c.z = std::clamp(c.z, -HALF + r * 1.6f + 20.0f, HALF - r * 1.6f - 20.0f);
			if (flat_dist(c, start) > r * 1.6f + 30.0f && flat_dist(c, village_) > r * 1.6f + plateau_outer_ * 0.75f) {
				lakes_.push_back({ c, r });
				break;
			}
		}
	}
	// Ponds (marsh): spread out, away from the start, the village and each other.
	for (int tries = 0; tries < 400 && int(lakes_.size()) < 1 + style_.extra_lakes; tries++) {
		Vector3 c(rng.range(-HALF + 70.0f, HALF - 70.0f), 0, rng.range(-HALF + 70.0f, HALF - 70.0f));
		float r = rng.range(14.0f, 26.0f);
		bool ok = flat_dist(c, start) > r * 1.7f + 30.0f && flat_dist(c, village_) > r * 1.7f + plateau_outer_;
		for (const Lake &l : lakes_) ok = ok && flat_dist(c, l.center) > (l.radius + r) * 1.7f + 8.0f;
		if (ok) lakes_.push_back({ c, r });
	}
	village_.y = raw_height(village_.x, village_.z);
	if (village_.y < WATER_LEVEL + 1.5f) village_.y = WATER_LEVEL + 1.5f;

	// Radius around the viewer where trees use the detailed mesh (with shadows).
	near_dist_ = q_.near_trees;
}

float World::raw_height(float x, float z) const {
	float n = noise_->get_noise_2d(x, z);
	// Ridges: fold the noise so crests are sharp (canyons and mountain spines).
	float ridged = (1.0f - std::abs(n) * 2.0f) * 0.9f;
	n = n * (1.0f - style_.ridge) + ridged * style_.ridge;
	float h = n * style_.hill_height + detail_->get_noise_2d(x, z) * style_.detail_height + 2.0f;

	// Hills around the border keep the player inside the map naturally.
	float edge = std::max(std::abs(x), std::abs(z));
	h += smoothstep(HALF - 70.0f, HALF - 4.0f, edge) * 28.0f;

	// Lakes: smooth bowls that dip below the water line.
	for (const Lake &l : lakes_) {
		float dl = Vector2(x - l.center.x, z - l.center.z).length();
		if (dl < l.radius * 1.6f) {
			float t = 1.0f - smoothstep(0.0f, l.radius * 1.6f, dl);
			h = h * (1.0f - t) + (WATER_LEVEL - 4.0f) * t;
		}
	}
	return h;
}

float World::height_at(float x, float z) const {
	float h = raw_height(x, z);
	// Village plateau, blended into the surrounding terrain.
	float dv = Vector2(x - village_.x, z - village_.z).length();
	if (dv < plateau_outer_) {
		float t = 1.0f - smoothstep(plateau_inner_, plateau_outer_, dv);
		h = h * (1.0f - t) + village_.y * t;
	}
	return h;
}

Vector3 World::normal_at(float x, float z) const {
	const float e = 1.0f;
	Vector3 n(height_at(x - e, z) - height_at(x + e, z), 2.0f * e, height_at(x, z - e) - height_at(x, z + e));
	return n.normalized();
}

Color World::ground_weights(float x, float z) const {
	float h = height_at(x, z);
	float slope = 1.0f - normal_at(x, z).y;
	float forest = forest_->get_noise_2d(x, z) * 0.5f + 0.5f;
	float patch = detail_->get_noise_2d(x * 0.3f, z * 0.3f);

	float rock = smoothstep(0.12f, 0.30f, slope) + smoothstep(20.0f, 32.0f, h) * 0.6f;
	float shore = 0.0f;
	for (const Lake &l : lakes_)
		shore = std::max(shore, 1.0f - smoothstep(l.radius * 1.15f, l.radius * 1.7f, Vector2(x - l.center.x, z - l.center.z).length()));
	float sand = shore * (1.0f - smoothstep(WATER_LEVEL + 0.5f, WATER_LEVEL + 2.4f, h));
	float plaza_r = style_.town ? 80.0f : 13.0f;
	float plaza = 1.0f - smoothstep(plaza_r, plaza_r + 8.0f, Vector2(x - village_.x, z - village_.z).length());
	// Dirt under dense forest (leaf litter), on the plaza and in scattered patches.
	float dirt = smoothstep(0.62f, 0.85f, forest) * 0.75f + plaza + smoothstep(0.45f, 0.7f, patch) * 0.5f;
	// The world's own ground: desert sand, bare rock, mud.
	float cover = patch * 0.5f + 0.5f;
	rock += style_.rock_cover * smoothstep(0.15f, 0.55f, cover + style_.rock_cover * 0.5f);
	sand += style_.sand_cover * smoothstep(0.1f, 0.4f, cover + style_.sand_cover * 0.5f) * (1.0f - plaza);
	dirt += style_.dirt_cover * smoothstep(0.35f, 0.65f, forest);
	rock = std::clamp(rock, 0.0f, 1.0f);
	sand = std::clamp(sand, 0.0f, 1.0f) * (1.0f - rock * 0.7f);
	dirt = std::clamp(dirt, 0.0f, 1.0f) * (1.0f - rock) * (1.0f - sand);
	float grass = std::max(0.0f, 1.0f - rock - sand - dirt);
	return Color(grass, rock, dirt, sand);
}

bool World::in_bounds(float x, float z, float margin) const {
	return std::abs(x) < HALF - margin && std::abs(z) < HALF - margin;
}

namespace {
constexpr float COVER_CELL = 32.0f;
constexpr int COVER_CELLS = int(WORLD_SIZE / COVER_CELL);
int cover_cell(float v) { return std::clamp(int((v + HALF) / COVER_CELL), 0, COVER_CELLS - 1); }
} // namespace

void World::add_cover(const Vector3 &p, float radius) {
	if (cover_grid_.empty()) cover_grid_.resize(COVER_CELLS * COVER_CELLS);
	cover_grid_[cover_cell(p.z) * COVER_CELLS + cover_cell(p.x)].push_back({ p, radius });
}

void World::covers_near(const Vector3 &p, float radius, std::vector<Cover> &out) const {
	if (cover_grid_.empty()) return;
	int x0 = cover_cell(p.x - radius), x1 = cover_cell(p.x + radius);
	int z0 = cover_cell(p.z - radius), z1 = cover_cell(p.z + radius);
	for (int z = z0; z <= z1; z++) {
		for (int x = x0; x <= x1; x++) {
			for (const Cover &c : cover_grid_[z * COVER_CELLS + x]) {
				if (flat_dist(c.pos, p) <= radius) out.push_back(c);
			}
		}
	}
}

Vector3 World::player_start() const {
	// South of the map, facing north into the valley.
	return ground(0.0f, HALF - 85.0f) + Vector3(0, 1.0f, 0);
}

Vector3 World::random_land_point(Rng &rng, const Vector3 &away_from, float min_dist) const {
	for (int tries = 0; tries < 200; tries++) {
		float x = rng.range(-HALF + 50.0f, HALF - 50.0f);
		float z = rng.range(-HALF + 50.0f, HALF - 50.0f);
		if (is_water(x, z)) continue;
		if (flat_dist(Vector3(x, 0, z), away_from) < min_dist) continue;
		return ground(x, z);
	}
	return ground(0, 0);
}

void World::build(Node3D *parent) {
	build_terrain(parent);
	build_water(parent);
	build_village(parent);
	build_props(parent);
	build_trees_and_rocks(parent);
	build_traps(parent);
	build_grass(parent);
}

// ---------------------------------------------------------------------------
// Terrain: CHUNKS x CHUNKS meshes in two detail levels swapped by distance
// (visibility ranges), plus one heightmap collision shape. Vertex colours carry
// the ground blend weights read by shaders/terrain.gdshader.
// ---------------------------------------------------------------------------
void World::build_terrain(Node3D *parent) {
	Node3D *root = memnew(Node3D);
	root->set_name("Terrain");
	parent->add_child(root);
	Ref<Material> mat = Materials::terrain(q_.terrain_detail);

	auto make_chunk = [&](int cx, int cz, int step) {
		Ref<SurfaceTool> st = begin_tool();
		int n = CHUNK / step + 1;
		float ox = -HALF + cx * CHUNK, oz = -HALF + cz * CHUNK;
		auto vertex = [&](int i, int j, float drop) {
			float x = ox + i * step, z = oz + j * step;
			st->set_color(ground_weights(x, z));
			st->set_normal(normal_at(x, z));
			st->set_uv(Vector2(x, z));
			st->add_vertex(Vector3(i * step, height_at(x, z) - drop, j * step));
		};
		for (int j = 0; j < n; j++)
			for (int i = 0; i < n; i++) vertex(i, j, 0.0f);
		for (int j = 0; j < n - 1; j++) {
			for (int i = 0; i < n - 1; i++) {
				int a = j * n + i, b = a + 1, c = a + n, d = c + 1;
				st->add_index(a); st->add_index(b); st->add_index(c);
				st->add_index(b); st->add_index(d); st->add_index(c);
			}
		}
		// Skirts hide cracks between neighbouring chunks at different detail levels.
		// Both windings are emitted so a skirt is visible from either side.
		int next = n * n;
		auto skirt = [&](int top_a, int top_b, int ia, int ja, int ib, int jb) {
			vertex(ia, ja, 6.0f);
			vertex(ib, jb, 6.0f);
			int la = next, lb = next + 1;
			next += 2;
			st->add_index(top_a); st->add_index(top_b); st->add_index(la);
			st->add_index(top_b); st->add_index(lb); st->add_index(la);
			st->add_index(top_a); st->add_index(la); st->add_index(top_b);
			st->add_index(top_b); st->add_index(la); st->add_index(lb);
		};
		for (int i = 0; i < n - 1; i++) {
			skirt(i, i + 1, i, 0, i + 1, 0);
			skirt((n - 1) * n + i, (n - 1) * n + i + 1, i, n - 1, i + 1, n - 1);
			skirt(i * n, (i + 1) * n, 0, i, 0, i + 1);
			skirt(i * n + n - 1, (i + 1) * n + n - 1, n - 1, i, n - 1, i + 1);
		}
		st->generate_tangents();
		MeshInstance3D *mi = memnew(MeshInstance3D);
		mi->set_mesh(st->commit());
		mi->set_material_override(mat);
		mi->set_position(Vector3(ox, 0, oz));
		return mi;
	};

	for (int cz = 0; cz < CHUNKS; cz++) {
		for (int cx = 0; cx < CHUNKS; cx++) {
			MeshInstance3D *near_mesh = make_chunk(cx, cz, 2);
			near_mesh->set_name(vformat("Chunk_%d_%d_near", cx, cz));
			near_mesh->set_visibility_range_end(NEAR_LOD_END);
			near_mesh->set_visibility_range_end_margin(8.0f);
			root->add_child(near_mesh);

			MeshInstance3D *far_mesh = make_chunk(cx, cz, 8);
			far_mesh->set_name(vformat("Chunk_%d_%d_far", cx, cz));
			far_mesh->set_visibility_range_begin(NEAR_LOD_END);
			far_mesh->set_visibility_range_begin_margin(8.0f);
			far_mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			root->add_child(far_mesh);
		}
	}

	// Collision: one heightmap at 1 m spacing (513 x 513, as Jolt prefers 2^n + 1).
	const int W = WORLD_SIZE + 1;
	PackedFloat32Array data;
	data.resize(W * W);
	float *d = data.ptrw();
	for (int j = 0; j < W; j++)
		for (int i = 0; i < W; i++) d[j * W + i] = height_at(i - HALF, j - HALF);
	Ref<HeightMapShape3D> hm;
	hm.instantiate();
	hm->set_map_width(W);
	hm->set_map_depth(W);
	hm->set_map_data(data);
	add_shape(new_static_body(root, "TerrainBody"), hm, Transform3D());
}

void World::build_water(Node3D *parent) {
	for (size_t i = 0; i < lakes_.size(); i++) {
		Ref<PlaneMesh> plane;
		plane.instantiate();
		float size = lakes_[i].radius * 3.4f;
		plane->set_size(Vector2(size, size));
		MeshInstance3D *mi = mesh_node(parent, vformat("Lake_%d", int(i)), plane, Materials::water(lava_));
		mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		mi->set_position(Vector3(lakes_[i].center.x, WATER_LEVEL, lakes_[i].center.z));
	}
}

// ---------------------------------------------------------------------------
// Props by the houses: crates, steel drums, jerry cans, ammunition boxes and old tyres
// (Poly Haven models) along the outside walls. One MultiMesh per kind for the whole
// village; no collision, so nothing about movement, cover or line of sight changes.
// Their own random stream, so the rest of the world is laid out exactly as before.
// ---------------------------------------------------------------------------
void World::build_props(Node3D *parent) {
	if (houses_.empty()) return;
	Rng rng(seed_ ^ 0x9A0B5ull);
	std::vector<Transform3D> xfs[int(Prop::COUNT)];
	auto place = [&](const House &h, Prop p, const Vector3 &local, float turn, float tilt = 0.0f, float scale = 1.0f) {
		Basis hb(Vector3(0, 1, 0), h.yaw);
		Vector3 at = h.center + hb.xform(local);
		Vector3 g = ground(at.x, at.z);
		Basis b = Basis(Vector3(0, 1, 0), h.yaw + turn) * Basis(Vector3(1, 0, 0), tilt);
		xfs[int(p)].push_back(Transform3D(b.scaled(Vector3(scale, scale, scale)), g + Vector3(0, local.y - 0.03f, 0)));
	};
	for (const House &h : houses_) {
		float side = rng.chance(0.5f) ? 1.0f : -1.0f;
		// A crate or two against one side wall, ammunition boxes on top.
		place(h, Prop::Crate, Vector3(side * 4.75f, 0, rng.range(-2.0f, 1.0f)), 1.5708f + rng.range(-0.08f, 0.08f));
		if (rng.chance(0.5f)) place(h, Prop::AmmoBox, Vector3(side * 4.75f, 0.0f, rng.range(1.6f, 2.4f)), rng.range(0.0f, 6.28f), 0.0f, 1.6f);
		// Steel drums by the other wall.
		int drums = rng.range_i(1, 3);
		for (int i = 0; i < drums; i++) place(h, Prop::Barrel, Vector3(-side * 4.85f, 0, -2.5f + i * 0.68f), rng.range(0.0f, 6.28f));
		// A jerry can by the door and an old tyre at the back.
		place(h, Prop::Jerrycan, Vector3(side * rng.range(1.9f, 2.6f), 0, 4.75f), rng.range(-0.4f, 0.4f));
		if (rng.chance(0.6f)) place(h, Prop::Tyre, Vector3(rng.range(-2.5f, 2.5f), 0.33f, -4.75f), rng.range(-0.3f, 0.3f), 0.2f, 1.1f);
	}
	Node3D *root = memnew(Node3D);
	root->set_name("Props");
	parent->add_child(root);
	for (int p = 0; p < int(Prop::COUNT); p++) {
		Ref<Mesh> mesh = props::mesh(Prop(p));
		if (mesh.is_null() || xfs[p].empty()) continue;
		Ref<MultiMesh> mm = new_multimesh(mesh);
		fill_multimesh(mm, xfs[p]);
		MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
		mmi->set_name(vformat("Props_%d", p));
		mmi->set_multimesh(mm);
		mmi->set_visibility_range_end(std::min(160.0f, q_.tree_distance));
		if (!q_.shadows) mmi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		root->add_child(mmi);
	}
}

// ---------------------------------------------------------------------------
// Village: plastered houses on stone bases with pitched tile roofs, wooden door
// frames and glazed windows. All houses share one mesh per material, so the
// whole village is 5 draw calls.
// ---------------------------------------------------------------------------
void World::build_village(Node3D *parent) {
	Rng rng(seed_ ^ 0xA11CEull);
	auto add_house = [&](const Vector3 &center, float yaw) {
		House h;
		h.center = center;
		h.yaw = yaw;
		Basis b(Vector3(0, 1, 0), h.yaw);
		h.door = h.center + b.xform(Vector3(0, 0, 4.4f));
		h.inside = h.center + b.xform(Vector3(0, 0, -1.0f));
		houses_.push_back(h);
		add_cover(h.center, 4.2f);
	};
	if (style_.town) {
		// City blocks: houses in pairs facing each other across streets 14 m apart,
		// on a 6 x 6 grid with an open square in the middle.
		const float STEP_X = 15.0f, STEP_Z = 22.0f;
		for (int gz = -3; gz < 3 && int(houses_.size()) < style_.houses; gz++) {
			for (int gx = -3; gx <= 3 && int(houses_.size()) < style_.houses; gx++) {
				if (std::abs(gx) <= 1 && (gz == -1 || gz == 0)) continue;   // the square
				Vector3 c(village_.x + gx * STEP_X, village_.y, village_.z + (gz + 0.5f) * STEP_Z);
				// Doors face the street between this row and the next.
				float yaw = (gz % 2 == 0) ? 0.0f : 3.14159265f;
				add_house(c, yaw + rng.range(-0.04f, 0.04f));
			}
		}
	} else {
		int count = std::max(4, style_.houses);
		for (int i = 0; i < count; i++) {
			float a = (6.2831853f / count) * i + rng.range(-0.12f, 0.12f);
			float r = rng.range(24.0f, 33.0f) * std::sqrt(count / 10.0f);
			Vector3 c(village_.x + std::cos(a) * r, village_.y, village_.z + std::sin(a) * r);
			// Door faces the plaza.
			Vector3 to_center = (village_ - c);
			add_house(c, std::atan2(to_center.x, to_center.z));
		}
	}

	Node3D *root = memnew(Node3D);
	root->set_name("Village");
	parent->add_child(root);

	Ref<SurfaceTool> walls = begin_tool(), roofs = begin_tool(), wood = begin_tool(), glass = begin_tool(), stone = begin_tool();

	// Local layout: 8 m wide (x), 7 m deep (z), 3 m walls, door in the +z wall.
	const float W = 8.0f, D = 7.0f, H = 3.0f, T = 0.25f, DOOR = 1.5f, DOOR_H = 2.2f;
	const float PITCH = 0.55f; // roof slope, radians
	const float side = (W - DOOR) * 0.5f;
	const float rise = std::tan(PITCH) * (D * 0.5f);
	const float half_d = D * 0.5f + 0.5f; // eaves overhang 0.5 m
	const float slab = half_d / std::cos(PITCH);

	for (size_t hi = 0; hi < houses_.size(); hi++) {
		const House &h = houses_[hi];
		Transform3D xf(Basis(Vector3(0, 1, 0), h.yaw), h.center);
		StaticBody3D *body = new_static_body(root, vformat("House_%d", int(hi)));
		body->set_transform(xf);
		Basis I;
		auto part = [&](const Ref<SurfaceTool> &st, const Vector3 &pos, const Vector3 &size, const Basis &rot, float tex, bool collide) {
			Transform3D local(rot, pos);
			add_box(st.ptr(), xf * local, size, tex);
			if (collide) {
				Ref<BoxShape3D> shape;
				shape.instantiate();
				shape->set_size(size);
				add_shape(body, shape, local);
			}
		};
		// Stone base, sunk into the ground so the house sits well on gentle slopes.
		part(stone, Vector3(0, -0.4f, 0), Vector3(W + 0.3f, 1.0f, D + 0.3f), I, 2.0f, true);
		// Walls.
		part(walls, Vector3(0, H * 0.5f, -D * 0.5f), Vector3(W, H, T), I, 3.0f, true);
		part(walls, Vector3(-W * 0.5f, H * 0.5f, 0), Vector3(T, H, D), I, 3.0f, true);
		part(walls, Vector3(W * 0.5f, H * 0.5f, 0), Vector3(T, H, D), I, 3.0f, true);
		part(walls, Vector3(-(DOOR + side) * 0.5f, H * 0.5f, D * 0.5f), Vector3(side, H, T), I, 3.0f, true);
		part(walls, Vector3((DOOR + side) * 0.5f, H * 0.5f, D * 0.5f), Vector3(side, H, T), I, 3.0f, true);
		part(walls, Vector3(0, DOOR_H + (H - DOOR_H) * 0.5f, D * 0.5f), Vector3(DOOR, H - DOOR_H, T), I, 3.0f, true);
		part(wood, Vector3(0, 0.13f, 0), Vector3(W - T, 0.06f, D - T), I, 2.0f, false); // floor boards
		part(walls, Vector3(0, H - 0.05f, 0), Vector3(W - T, 0.1f, D - T), I, 3.0f, true); // ceiling

		// Pitched roof: two tiled slabs meeting at a ridge along X.
		for (int s = -1; s <= 1; s += 2) {
			Basis rot(Vector3(1, 0, 0), float(s) * PITCH); // slopes down towards s*Z
			Vector3 pos(0, H + rise - std::tan(PITCH) * half_d * 0.5f + 0.1f, float(s) * half_d * 0.5f);
			part(roofs, pos, Vector3(W + 0.9f, 0.14f, slab), rot, 2.0f, true);
		}
		// Gable triangles (front and back) in plaster.
		for (int s = -1; s <= 1; s += 2) {
			float z = s * D * 0.5f;
			Vector3 tri[3] = { xf.xform(Vector3(-W * 0.5f, H, z)), xf.xform(Vector3(W * 0.5f, H, z)), xf.xform(Vector3(0, H + rise, z)) };
			Vector2 uvs[3] = { { 0, 0 }, { W / 3.0f, 0 }, { W / 6.0f, -rise / 3.0f } };
			Vector3 n = xf.basis.xform(Vector3(0, 0, float(s))).normalized();
			const int front[3] = { 0, 2, 1 }, back[3] = { 0, 1, 2 };
			for (int k : (s > 0 ? front : back)) {
				walls->set_normal(n);
				walls->set_uv(uvs[k]);
				walls->add_vertex(tri[k]);
			}
		}
		// Door frame.
		part(wood, Vector3(-DOOR * 0.5f - 0.06f, DOOR_H * 0.5f, D * 0.5f), Vector3(0.12f, DOOR_H, T + 0.08f), I, 1.0f, false);
		part(wood, Vector3(DOOR * 0.5f + 0.06f, DOOR_H * 0.5f, D * 0.5f), Vector3(0.12f, DOOR_H, T + 0.08f), I, 1.0f, false);
		part(wood, Vector3(0, DOOR_H + 0.06f, D * 0.5f), Vector3(DOOR + 0.24f, 0.12f, T + 0.08f), I, 1.0f, false);
		// Windows: wooden frame with a dark glass pane slightly proud of it.
		struct Win { Vector3 pos; bool side_wall; };
		const Win wins[] = {
			{ { -W * 0.32f, 1.6f, D * 0.5f }, false }, { { W * 0.32f, 1.6f, D * 0.5f }, false },
			{ { -W * 0.5f, 1.6f, 0 }, true }, { { W * 0.5f, 1.6f, 0 }, true }, { { 0, 1.6f, -D * 0.5f }, false },
		};
		for (const Win &w : wins) {
			Vector3 frame = w.side_wall ? Vector3(T + 0.1f, 1.2f, 1.3f) : Vector3(1.3f, 1.2f, T + 0.1f);
			Vector3 pane = w.side_wall ? Vector3(T + 0.14f, 1.0f, 1.1f) : Vector3(1.1f, 1.0f, T + 0.14f);
			part(wood, w.pos, frame, I, 1.0f, false);
			part(glass, w.pos, pane, I, 1.0f, false);
		}
		// Chimney.
		part(stone, Vector3(W * 0.3f, H + rise * 0.6f + 0.6f, -D * 0.2f), Vector3(0.6f, 1.6f, 0.6f), I, 1.0f, false);
	}

	auto emit = [&](const Ref<SurfaceTool> &st, const char *name, const Ref<Material> &mat) {
		st->generate_tangents();
		mesh_node(root, name, st->commit(), mat);
	};
	emit(walls, "HouseWalls", Materials::pbr("wall_plaster", 1.0f, style_.wall_tint, 0.9f));
	emit(roofs, "HouseRoofs", Materials::pbr("roof_tiles", 1.0f, style_.roof_tint, 0.8f));
	emit(wood, "HouseWood", Materials::pbr("wood_planks", 1.0f, Color(0.75f, 0.62f, 0.5f), 0.8f));
	emit(stone, "HouseStone", Materials::pbr("ground_rock", 1.0f, Color(0.85f, 0.85f, 0.85f), 0.9f));
	// At night the windows are lit from inside.
	emit(glass, "HouseGlass", style_.lit_windows ? Ref<Material>(Materials::glow(Color(1.0f, 0.72f, 0.38f), 2.2f)) : Ref<Material>(Materials::metal(Color(0.08f, 0.1f, 0.12f))));
}

// ---------------------------------------------------------------------------
// Trees and rocks. Trees: 3 fir and 3 broadleaf variants. Each tree lives either
// in its variant's near MultiMesh (detailed, casts shadows) or in its area's far
// MultiMesh (a few cards, no shadows); update() moves trees between them.
// ---------------------------------------------------------------------------
void World::build_trees_and_rocks(Node3D *parent) {
	Node3D *root = memnew(Node3D);
	root->set_name("Vegetation");
	parent->add_child(root);

	for (int i = 0; i < FIR_VARIANTS; i++) variants_.push_back(make_fir(seed_ * 31 + i + 1, style_));
	for (int i = 0; i < BROAD_VARIANTS; i++) variants_.push_back(make_broadleaf(seed_ * 57 + i + 1, style_));
	const int V = int(variants_.size());

	Ref<Mesh> rock = make_rock_mesh(seed_ * 131 + 7, Materials::pbr("ground_rock", 0.5f, Color(0.9f, 0.9f, 0.88f) * style_.rock_tint, 0.9f, 0.0f, true));

	Ref<CylinderShape3D> trunk_shape;
	trunk_shape.instantiate();
	trunk_shape->set_radius(0.35f);
	trunk_shape->set_height(5.0f);

	Rng rng(seed_ ^ 0x7EEE5ull);
	const float CELL = 7.0f;
	std::vector<std::vector<Transform3D>> rocks(TREE_CELLS * TREE_CELLS);
	Vector3 start = player_start();

	for (float z = -HALF; z < HALF; z += CELL) {
		for (float x = -HALF; x < HALF; x += CELL) {
			float px = x + rng.range(0.5f, CELL - 0.5f);
			float pz = z + rng.range(0.5f, CELL - 0.5f);
			if (!in_bounds(px, pz, 6.0f) || is_water(px, pz)) continue;
			Vector3 p = ground(px, pz);
			if (flat_dist(p, village_) < plateau_inner_ + 8.0f) continue;
			if (flat_dist(p, start) < 10.0f) continue;
			float slope = 1.0f - normal_at(px, pz).y;
			float f = forest_->get_noise_2d(px, pz) * 0.5f + 0.5f;
			int cell = std::clamp(int((pz + HALF) / TREE_CELL), 0, TREE_CELLS - 1) * TREE_CELLS +
					std::clamp(int((px + HALF) / TREE_CELL), 0, TREE_CELLS - 1);
			bool tree = slope < 0.35f && rng.chance(std::clamp((f - 0.33f) * 1.7f, 0.025f, 0.92f) * q_.tree_density * style_.tree_density);
			if (tree) {
				// Firs on higher ground, broadleaf trees down in the valley (or the world's own mix).
				bool fir = rng.chance(style_.fir_share >= 0.0f ? style_.fir_share : std::clamp(0.35f + p.y / 30.0f, 0.15f, 0.9f));
				int variant = fir ? rng.range_i(0, FIR_VARIANTS - 1) : FIR_VARIANTS + rng.range_i(0, BROAD_VARIANTS - 1);
				float s = rng.range(0.8f, 1.25f);
				Basis b = Basis(Vector3(0, 1, 0), rng.range(0.0f, 6.28f)).scaled(Vector3(s, s, s));
				trees_.push_back({ Transform3D(b, p - Vector3(0, 0.1f, 0)), variant, cell });
			} else if (rng.chance(std::min(0.9f, (0.05f + 0.2f * slope) * style_.rocks))) {
				float s = rng.range(0.4f, 1.8f);
				Vector3 axis = Vector3(rng.range(-1, 1), 1, rng.range(-1, 1)).normalized();
				Basis b = Basis(axis, rng.range(0.0f, 6.28f)).scaled(Vector3(s * 1.4f, s, s * 1.1f));
				rocks[cell].push_back(Transform3D(b, p + Vector3(0, 0.15f * s, 0)));
				if (s > 1.2f) add_cover(p, 0.9f * 1.2f * s); // big enough to crouch behind
			}
		}
	}
	tree_count_ = int(trees_.size());
	tree_is_near_.assign(trees_.size(), 0);

	// Far trees: one MultiMesh per area and variant, no shadows.
	far_cells_.resize(TREE_CELLS * TREE_CELLS);
	for (int c = 0; c < TREE_CELLS * TREE_CELLS; c++) {
		Vector3 origin = tree_cell_origin(c);
		for (int v = 0; v < V; v++) {
			Ref<MultiMesh> mm = new_multimesh(variants_[v].far_mesh);
			far_cells_[c].per_variant.push_back(mm);
			MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
			mmi->set_name(vformat("TreesFar_%d_%d", c, v));
			mmi->set_multimesh(mm);
			mmi->set_position(origin);
			mmi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			mmi->set_visibility_range_end(q_.tree_distance + TREE_CELL * 0.7f);
			root->add_child(mmi);
		}
		if (!rocks[c].empty()) {
			for (Transform3D &t : rocks[c]) t.origin -= origin;
			Ref<MultiMesh> mm = new_multimesh(rock);
			fill_multimesh(mm, rocks[c]);
			MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
			mmi->set_name(vformat("Rocks_%d", c));
			mmi->set_multimesh(mm);
			mmi->set_position(origin);
			mmi->set_visibility_range_end(q_.tree_distance * 0.7f + TREE_CELL * 0.7f);
			root->add_child(mmi);
		}
	}
	// Near trees: one MultiMesh per variant, refilled around the viewer.
	for (int v = 0; v < V; v++) {
		Ref<MultiMesh> mm = new_multimesh(variants_[v].near_mesh);
		near_mm_.push_back(mm);
		MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
		mmi->set_name(vformat("TreesNear_%d", v));
		mmi->set_multimesh(mm);
		if (!q_.shadows) mmi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		root->add_child(mmi);
	}

	// Trunk collision, one static body per area.
	std::vector<StaticBody3D *> bodies(TREE_CELLS * TREE_CELLS, nullptr);
	for (const Tree &t : trees_) {
		if (!bodies[t.cell]) bodies[t.cell] = new_static_body(root, vformat("TreeBody_%d", t.cell));
		add_shape(bodies[t.cell], trunk_shape, Transform3D(Basis(), t.xf.origin + Vector3(0, 2.5f, 0)));
		add_cover(t.xf.origin, 0.35f);
	}
}

void World::update(const Vector3 &viewer) {
	if (trees_.empty()) return;
	if (flat_dist(viewer, last_viewer_) < 6.0f) return;
	rebuild_trees(viewer);
	last_viewer_ = viewer;
}

void World::rebuild_trees(const Vector3 &viewer) {
	const int V = int(variants_.size());
	const bool first = last_viewer_.x > 1e8f;
	std::vector<char> dirty(far_cells_.size(), first ? 1 : 0);
	std::vector<std::vector<Transform3D>> near(V);
	for (size_t i = 0; i < trees_.size(); i++) {
		char is_near = flat_dist(trees_[i].xf.origin, viewer) < near_dist_;
		if (is_near) near[trees_[i].variant].push_back(trees_[i].xf);
		if (tree_is_near_[i] != is_near) dirty[trees_[i].cell] = 1;
		tree_is_near_[i] = is_near;
	}
	for (int v = 0; v < V; v++) fill_multimesh(near_mm_[v], near[v]);

	for (size_t c = 0; c < far_cells_.size(); c++) {
		if (!dirty[c]) continue;
		Vector3 origin = tree_cell_origin(int(c));
		std::vector<std::vector<Transform3D>> far(V);
		for (size_t i = 0; i < trees_.size(); i++) {
			if (trees_[i].cell != int(c) || tree_is_near_[i]) continue;
			Transform3D t = trees_[i].xf;
			t.origin -= origin;
			far[trees_[i].variant].push_back(t);
		}
		for (int v = 0; v < V; v++) fill_multimesh(far_cells_[c].per_variant[v], far[v]);
	}
}

// ---------------------------------------------------------------------------
// Grass: one MultiMesh of clumps per 32 m patch, only on grassy ground, drawn
// up to the quality's grass distance (the shader shrinks it away before that).
// ---------------------------------------------------------------------------
void World::build_grass(Node3D *parent) {
	if (q_.grass_distance <= 0.0f || q_.grass_density <= 0.0f || style_.grass <= 0.0f) return;
	Node3D *root = memnew(Node3D);
	root->set_name("Grass");
	parent->add_child(root);
	Ref<ArrayMesh> clump = make_grass_clump();
	clump->surface_set_material(0, Materials::grass(q_.grass_distance * 0.6f, q_.grass_distance));
	Rng rng(seed_ ^ 0x6A55ull);

	const int per_cell = int(GRASS_CELL * GRASS_CELL * q_.grass_density * style_.grass);
	for (int cz = 0; cz < GRASS_CELLS; cz++) {
		for (int cx = 0; cx < GRASS_CELLS; cx++) {
			float ox = -HALF + cx * GRASS_CELL, oz = -HALF + cz * GRASS_CELL;
			Vector3 origin(ox + GRASS_CELL * 0.5f, 0, oz + GRASS_CELL * 0.5f);
			std::vector<Transform3D> xfs;
			xfs.reserve(per_cell);
			for (int i = 0; i < per_cell; i++) {
				float x = ox + rng.range(0.0f, float(GRASS_CELL)), z = oz + rng.range(0.0f, float(GRASS_CELL));
				if (!in_bounds(x, z, 4.0f)) continue;
				float g = ground_weights(x, z).r;
				if (g < 0.45f || !rng.chance(g)) continue;
				bool in_house = false;
				for (const House &h : houses_)
					if (flat_dist(Vector3(x, 0, z), h.center) < 5.5f) { in_house = true; break; }
				if (in_house) continue;
				bool in_trap = false;   // keep the pits easy to see
				for (const Trap &t : traps_)
					if (flat_dist(Vector3(x, 0, z), t.pos) < 2.4f) { in_trap = true; break; }
				if (in_trap) continue;
				float s = rng.range(0.7f, 1.35f);
				Basis b = Basis(Vector3(0, 1, 0), rng.range(0.0f, 6.28f)).scaled(Vector3(s, s * rng.range(0.8f, 1.2f), s));
				xfs.push_back(Transform3D(b, Vector3(x, height_at(x, z) - 0.03f, z) - origin));
			}
			if (xfs.empty()) continue;
			Ref<MultiMesh> mm = new_multimesh(clump);
			fill_multimesh(mm, xfs);
			MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
			mmi->set_name(vformat("Grass_%d_%d", cx, cz));
			mmi->set_multimesh(mm);
			mmi->set_position(origin);
			mmi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			mmi->set_visibility_range_end(q_.grass_distance + GRASS_CELL * 0.75f);
			root->add_child(mmi);
			grass_count_ += int(xfs.size());
		}
	}
}

// ---------------------------------------------------------------------------
// Traps: spike pits scattered over the valley, and beside the paths to some of
// the houses. Each is a dark 2 m opening with sharpened stakes sticking out,
// framed by logs; all of them together are three draw calls.
// ---------------------------------------------------------------------------
void World::build_traps(Node3D *parent) {
	Rng rng(seed_ ^ 0x7EA9ull);
	const Vector3 start = player_start();
	auto flat_enough = [&](const Vector3 &p) {
		float lo = 1e9f, hi = -1e9f;
		for (int i = 0; i < 9; i++) {
			float h = height_at(p.x + (i % 3 - 1) * 1.4f, p.z + (i / 3 - 1) * 1.4f);
			lo = std::min(lo, h); hi = std::max(hi, h);
		}
		return hi - lo < 0.45f;
	};
	auto clear_spot = [&](const Vector3 &p, float spacing) {
		if (!in_bounds(p.x, p.z, 30.0f) || is_water(p.x, p.z) || !flat_enough(p)) return false;
		if (flat_dist(p, start) < 35.0f || flat_dist(p, village_) < 12.0f) return false;
		for (const House &h : houses_) if (flat_dist(p, h.center) < 7.0f) return false;
		for (const Trap &t : traps_) if (flat_dist(p, t.pos) < spacing) return false;
		std::vector<Cover> near;
		covers_near(p, 3.0f, near);
		for (const Cover &c : near) if (flat_dist(p, c.pos) < c.radius + 1.8f) return false;
		return true;
	};
	// Beside the path to every other house: a gift inside is worth a careful walk.
	for (size_t hi = 0; hi < houses_.size(); hi += 2) {
		const House &h = houses_[hi];
		Basis b(Vector3(0, 1, 0), h.yaw);
		float side = rng.chance(0.5f) ? 1.0f : -1.0f;
		Vector3 p = h.door + b.xform(Vector3(side * 2.9f, 0, 2.6f));
		p = ground(p.x, p.z);
		if (clear_spot(p, 8.0f)) traps_.push_back({ p, h.yaw + rng.range(-0.3f, 0.3f) });
	}
	// Out in the valley.
	const size_t max_traps = size_t(std::max(4, Levels::current().traps));
	for (int tries = 0; tries < 600 && traps_.size() < max_traps; tries++) {
		Vector3 p = ground(rng.range(-HALF, HALF), rng.range(-HALF, HALF));
		if (clear_spot(p, 16.0f)) traps_.push_back({ p, rng.range(0.0f, 3.14159f) });
	}

	Node3D *root = memnew(Node3D);
	root->set_name("Traps");
	parent->add_child(root);
	Ref<SurfaceTool> hole = begin_tool(), stakes = begin_tool(), logs = begin_tool(), marks = begin_tool();
	const float O = TRAP_HALF;
	for (Trap &t : traps_) {
		// Sit the frame on the highest corner so no edge sinks into the slope.
		float top = t.pos.y;
		for (int i = 0; i < 4; i++)
			top = std::max(top, height_at(t.pos.x + ((i & 1) ? O : -O), t.pos.z + ((i & 2) ? O : -O)));
		t.pos.y = top;
		Transform3D xf(Basis(Vector3(0, 1, 0), t.yaw), t.pos);
		Basis I;
		// The opening: a black slab, so it reads as a deep hole.
		add_box(hole.ptr(), xf * Transform3D(I, Vector3(0, 0.03f, 0)), Vector3(O * 2.0f, 0.06f, O * 2.0f), 1.0f);
		// Sharpened stakes poking up out of the dark.
		for (int i = 0; i < 9; i++) {
			Vector3 at((i % 3 - 1) * O * 0.62f + rng.range(-0.12f, 0.12f), 0, (i / 3 - 1) * O * 0.62f + rng.range(-0.12f, 0.12f));
			float h = rng.range(0.35f, 0.6f);
			Basis tilt = Basis(Vector3(1, 0, 0), rng.range(-0.18f, 0.18f)) * Basis(Vector3(0, 0, 1), rng.range(-0.18f, 0.18f));
			add_box(stakes.ptr(), xf * Transform3D(tilt, at + Vector3(0, h * 0.5f - 0.05f, 0)), Vector3(0.07f, h, 0.07f), 0.5f);
			add_box(stakes.ptr(), xf * Transform3D(tilt * Basis(Vector3(0, 1, 0), 0.785f), at + tilt.xform(Vector3(0, h - 0.02f, 0))), Vector3(0.045f, 0.12f, 0.045f), 0.5f);
		}
		// Logs around the edge.
		for (int s = 0; s < 4; s++) {
			Basis r(Vector3(0, 1, 0), s * 1.5708f);
			add_box(logs.ptr(), xf * Transform3D(r, r.xform(Vector3(0, 0.1f, O + 0.13f))), Vector3(O * 2.0f + 0.5f, 0.22f, 0.24f), 1.0f);
		}
		// Trap Finder markers: a glowing ring and a tall thin beam.
		for (int s = 0; s < 4; s++) {
			Basis r(Vector3(0, 1, 0), s * 1.5708f);
			add_box(marks.ptr(), xf * Transform3D(r, r.xform(Vector3(0, 0.45f, O + 0.13f))), Vector3(O * 2.0f + 0.5f, 0.06f, 0.06f), 1.0f);
		}
		add_box(marks.ptr(), xf * Transform3D(I, Vector3(0, 2.5f, 0)), Vector3(0.08f, 4.0f, 0.08f), 1.0f);
	}
	auto add_mesh = [&](const Ref<SurfaceTool> &st, const char *name, const Ref<Material> &mat, bool shadows) {
		st->generate_tangents();
		MeshInstance3D *mi = mesh_node(root, name, st->commit(), mat);
		if (!shadows) mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		return mi;
	};
	if (traps_.empty()) return;
	add_mesh(hole, "TrapHoles", Materials::solid(Color(0.015f, 0.012f, 0.01f), 1.0f), false);
	add_mesh(stakes, "TrapStakes", Materials::solid(Color(0.62f, 0.5f, 0.34f), 0.85f), q_.shadows);
	add_mesh(logs, "TrapLogs", Materials::solid(Color(0.3f, 0.21f, 0.13f), 0.95f), q_.shadows);
	trap_markers_ = add_mesh(marks, "TrapMarkers", Materials::glow(Color(1.0f, 0.15f, 0.1f), 3.0f), false);
	trap_markers_->set_visible(traps_revealed_);
}

const Trap *World::trap_at(const Vector3 &feet) const {
	for (const Trap &t : traps_) {
		Vector3 d = feet - t.pos;
		if (std::abs(d.x) > 2.0f || std::abs(d.z) > 2.0f || std::abs(d.y) > 1.6f) continue;
		Vector3 local = Basis(Vector3(0, 1, 0), t.yaw).inverse().xform(d);
		if (std::abs(local.x) < TRAP_HALF * 0.9f && std::abs(local.z) < TRAP_HALF * 0.9f) return &t;
	}
	return nullptr;
}

void World::set_traps_revealed(bool on) {
	if (on == traps_revealed_) return;
	traps_revealed_ = on;
	if (trap_markers_) trap_markers_->set_visible(on);
}

} // namespace zama
