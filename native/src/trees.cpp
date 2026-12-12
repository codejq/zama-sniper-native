#include "trees.h"
#include "levels.h"

#include "common.h"
#include "materials.h"

#include <godot_cpp/classes/surface_tool.hpp>

#include <algorithm>
#include <vector>

using namespace godot;

namespace zama {

namespace {

constexpr float TAU = 6.2831853f;

// Tapered cylinder from a to b, with bark UVs (1 repeat per ~1.2 m).
void add_cylinder(SurfaceTool *st, const Vector3 &a, const Vector3 &b, float r0, float r1, int sides) {
	Vector3 axis = b - a;
	float len = axis.length();
	Vector3 dir = axis / len;
	Vector3 ref = std::abs(dir.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
	Vector3 u = dir.cross(ref).normalized();
	Vector3 v = dir.cross(u);
	for (int i = 0; i < sides; i++) {
		float a0 = TAU * i / sides, a1 = TAU * (i + 1) / sides;
		Vector3 n0 = u * std::cos(a0) + v * std::sin(a0);
		Vector3 n1 = u * std::cos(a1) + v * std::sin(a1);
		Vector3 p00 = a + n0 * r0, p01 = a + n1 * r0, p10 = b + n0 * r1, p11 = b + n1 * r1;
		float u0 = float(i) / sides * 2.0f, u1 = float(i + 1) / sides * 2.0f, vt = len / 1.2f;
		// Two triangles, clockwise seen from outside (Godot front faces).
		struct V { Vector3 p, n; Vector2 uv; } q[6] = {
			{ p00, n0, { u0, 0 } }, { p10, n0, { u0, vt } }, { p01, n1, { u1, 0 } },
			{ p01, n1, { u1, 0 } }, { p10, n0, { u0, vt } }, { p11, n1, { u1, vt } },
		};
		for (const V &x : q) {
			st->set_normal(x.n);
			st->set_uv(x.uv);
			st->set_uv2(Vector2(0, 0));
			st->add_vertex(x.p);
		}
	}
}

// A card (quad) centred at `c`, spanning `right` and `up` (full lengths).
// `normal` is the lighting normal. sway0/sway1: wind weight at the bottom/top edge.
void add_card(SurfaceTool *st, const Vector3 &c, const Vector3 &right, const Vector3 &up, const Vector3 &normal,
		float sway0, float sway1, const Color &col) {
	Vector3 hr = right * 0.5f, hu = up * 0.5f;
	Vector3 p[4] = { c - hr - hu, c + hr - hu, c + hr + hu, c - hr + hu };
	Vector2 uv[4] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };
	float sw[4] = { sway0, sway0, sway1, sway1 };
	int idx[6] = { 0, 2, 1, 0, 3, 2 };
	for (int i : idx) {
		st->set_color(col);
		st->set_normal(normal);
		st->set_uv(uv[i]);
		st->set_uv2(Vector2(sw[i], 0));
		st->add_vertex(p[i]);
	}
}

Ref<ArrayMesh> finish(const Ref<SurfaceTool> &bark, const Ref<SurfaceTool> &leaves, const Ref<Material> &bark_mat, const Ref<Material> &leaf_mat) {
	Ref<ArrayMesh> mesh;
	bark->generate_tangents();
	mesh = bark->commit();
	mesh->surface_set_material(0, bark_mat);
	leaves->commit(mesh);
	mesh->surface_set_material(1, leaf_mat);
	return mesh;
}

Ref<SurfaceTool> begin() {
	Ref<SurfaceTool> st;
	st.instantiate();
	st->begin(Mesh::PRIMITIVE_TRIANGLES);
	return st;
}

} // namespace

TreeMeshes make_fir(uint64_t seed, const WorldStyle &style) {
	Rng rng(seed);
	TreeMeshes out;
	float H = rng.range(11.0f, 16.0f);
	float R = H * rng.range(0.2f, 0.25f);
	out.height = H;
	Ref<Material> bark_mat = Materials::pbr("bark", 1.0f, Color(0.85f, 0.8f, 0.75f) * style.bark_tint, 0.95f);
	Ref<Material> leaf_mat = Materials::foliage("needles_card.png", style.fir_tint, 0.12f);
	Vector3 crown_center(0, H * 0.45f, 0);

	auto build = [&](bool near) {
		Ref<SurfaceTool> bark = begin(), leaves = begin();
		add_cylinder(bark.ptr(), Vector3(0, -0.3f, 0), Vector3(0, H * 0.96f, 0), 0.32f, 0.05f, near ? 8 : 5);

		// Silhouette: three crossed full-height cards (the needle card is fir-shaped).
		for (int k = 0; k < 3; k++) {
			float a = TAU / 6.0f * k + rng.range(-0.1f, 0.1f);
			Vector3 right(std::cos(a) * R * 2.1f, 0, std::sin(a) * R * 2.1f);
			Vector3 n = Vector3(-right.z, 0, right.x).normalized();
			add_card(leaves.ptr(), Vector3(0, H * 0.55f, 0), right, Vector3(0, H * 0.92f, 0), n, 0.0f, 0.6f,
					Color(0.8f, 0.85f, 0.8f));
		}
		if (near) {
			// Whorls of fronds radiating from the trunk, drooping slightly.
			int whorls = 15;
			for (int w = 0; w < whorls; w++) {
				float t = (w + 0.5f) / whorls;
				float y = H * (0.18f + 0.78f * t);
				float len = std::max(0.6f, R * std::pow(1.0f - t, 0.85f) * 1.15f);
				int count = 7 + (w % 2);
				float base = rng.range(0.0f, TAU);
				for (int i = 0; i < count; i++) {
					float a = base + TAU * i / count + rng.range(-0.25f, 0.25f);
					Vector3 out_dir(std::cos(a), -0.28f, std::sin(a));
					out_dir = out_dir.normalized();
					Vector3 side = Vector3(0, 1, 0).cross(out_dir).normalized();
					// Tilt each frond around its own axis so it shows from the side too.
					side = side.rotated(out_dir, rng.range(-0.5f, 0.5f));
					Vector3 center = Vector3(0, y, 0) + out_dir * (len * 0.5f);
					Vector3 n = (center - crown_center).normalized().lerp(Vector3(0, 1, 0), 0.35f).normalized();
					float shade = 0.75f + 0.25f * t;
					add_card(leaves.ptr(), center, side * len * 0.9f, out_dir * len, n, 0.15f, 1.0f, Color(shade, shade, shade));
				}
			}
		}
		return finish(bark, leaves, bark_mat, leaf_mat);
	};
	out.near_mesh = build(true);
	out.far_mesh = build(false);
	return out;
}

TreeMeshes make_broadleaf(uint64_t seed, const WorldStyle &style) {
	Rng rng(seed);
	TreeMeshes out;
	float H = rng.range(8.5f, 12.0f);
	out.height = H;
	Ref<Material> bark_mat = Materials::pbr("bark", 1.0f, Color(0.75f, 0.72f, 0.68f) * style.bark_tint, 0.95f);
	Ref<Material> leaf_mat = Materials::foliage("leaves_card.png", style.leaf_tint, 0.16f);
	Vector3 crown(0, H * 0.66f, 0);
	Vector3 radii(H * 0.36f, H * 0.3f, H * 0.36f);

	// Branches are shared by both detail levels (decided once).
	struct Branch { Vector3 a, b; float r; };
	std::vector<Branch> branches;
	float trunk_top = H * 0.5f;
	int nb = rng.range_i(3, 5);
	for (int i = 0; i < nb; i++) {
		float a = TAU * i / nb + rng.range(-0.3f, 0.3f);
		Vector3 start(0, trunk_top * rng.range(0.75f, 1.0f), 0);
		Vector3 end = crown + Vector3(std::cos(a) * radii.x * 0.7f, rng.range(-0.5f, 1.5f), std::sin(a) * radii.z * 0.7f);
		branches.push_back({ start, end, 0.16f });
	}

	// Secondary branches fork off the main ones towards the crown surface.
	std::vector<Branch> twigs;
	for (const Branch &b : branches) {
		for (int k = 0; k < 3; k++) {
			Vector3 start = b.a.lerp(b.b, rng.range(0.45f, 0.85f));
			Vector3 dir = ((b.b - b.a).normalized() + Vector3(rng.range(-0.8f, 0.8f), rng.range(-0.1f, 0.7f), rng.range(-0.8f, 0.8f))).normalized();
			Vector3 end = crown + Vector3(dir.x * radii.x, dir.y * radii.y, dir.z * radii.z) * 0.8f;
			twigs.push_back({ start, end, 0.07f });
		}
	}

	auto build = [&](bool near) {
		Ref<SurfaceTool> bark = begin(), leaves = begin();
		add_cylinder(bark.ptr(), Vector3(0, -0.3f, 0), Vector3(0, trunk_top + 0.5f, 0), 0.34f, 0.2f, near ? 9 : 5);
		if (near) {
			for (const Branch &b : branches) add_cylinder(bark.ptr(), b.a, b.b, b.r, 0.05f, 6);
			for (const Branch &b : twigs) add_cylinder(bark.ptr(), b.a, b.b, b.r, 0.02f, 4);
		}

		int cards = near ? 120 : 18;
		float size = near ? H * 0.2f : H * 0.46f;
		Rng crng(seed ^ 0x51ull);
		for (int i = 0; i < cards; i++) {
			// Point in the crown ellipsoid, biased towards the surface.
			Vector3 d(crng.range(-1, 1), crng.range(-1, 1), crng.range(-1, 1));
			if (d.length() < 0.05f) d = Vector3(0, 1, 0);
			d = d.normalized() * std::pow(crng.range(0.45f, 1.0f), 0.45f);
			Vector3 c = crown + Vector3(d.x * radii.x, d.y * radii.y, d.z * radii.z);
			Vector3 n = (c - crown).normalized();
			if (n.length() < 0.5f) n = Vector3(0, 1, 0);
			Vector3 r2, u2;
			if (near && (i % 2) == 1) {
				// A spray growing outward: the card's stems (bottom edge) point back into
				// the crown and its face turns round the outward axis.
				u2 = n;
				Vector3 ref = std::abs(u2.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
				r2 = u2.cross(ref).normalized().rotated(u2, crng.range(0.0f, TAU));
				c += n * size * 0.25f;
			} else {
				// A cluster facing outward, randomly rotated within its plane and tilted
				// off the outward direction so neighbours overlap naturally.
				Vector3 ref = std::abs(n.y) < 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
				Vector3 right = n.cross(ref).normalized();
				Vector3 up = right.cross(n).normalized();
				float rot = crng.range(0.0f, TAU);
				r2 = right * std::cos(rot) + up * std::sin(rot);
				u2 = n.cross(r2).normalized();
				Vector3 face = (n + Vector3(crng.range(-0.4f, 0.4f), crng.range(-0.2f, 0.4f), crng.range(-0.4f, 0.4f))).normalized();
				r2 = face.cross(u2).normalized();
				u2 = r2.cross(face).normalized();
			}
			float shade = 0.6f + 0.4f * std::clamp(d.length() + d.y * 0.25f, 0.0f, 1.0f); // darker inside / below
			float s = size * crng.range(0.8f, 1.25f);
			add_card(leaves.ptr(), c, r2 * s, u2 * s, n.lerp(Vector3(0, 1, 0), 0.2f).normalized(), 0.35f, 1.0f, Color(shade, shade, shade * 0.95f));
		}
		return finish(bark, leaves, bark_mat, leaf_mat);
	};
	out.near_mesh = build(true);
	out.far_mesh = build(false);
	return out;
}

Ref<ArrayMesh> make_grass_clump() {
	Ref<SurfaceTool> st = begin();
	Rng rng(0x6A55ull);
	for (int b = 0; b < 14; b++) {
		float a = rng.range(0.0f, TAU);
		float off = rng.range(0.0f, 0.22f);
		Vector3 base(std::cos(a) * off, 0, std::sin(a) * off);
		float h = rng.range(0.22f, 0.55f);
		float w = rng.range(0.012f, 0.022f);
		float face = rng.range(0.0f, TAU);
		Vector3 side(std::cos(face) * w, 0, std::sin(face) * w);
		Vector3 lean(std::cos(a) * h * 0.35f, 0, std::sin(a) * h * 0.35f);
		Vector3 n = Vector3(-side.z, 0, side.x).normalized();
		float g = rng.range(0.85f, 1.15f);
		Color col(g, g, g);
		// root (2) -> middle (2) -> tip (1)
		Vector3 r0 = base - side, r1 = base + side;
		Vector3 m0 = base + lean * 0.35f + Vector3(0, h * 0.5f, 0) - side * 0.7f;
		Vector3 m1 = base + lean * 0.35f + Vector3(0, h * 0.5f, 0) + side * 0.7f;
		Vector3 tip = base + lean + Vector3(0, h, 0);
		struct V { Vector3 p; float t; } tris[9] = {
			{ r0, 0 }, { m0, 0.5f }, { r1, 0 },
			{ r1, 0 }, { m0, 0.5f }, { m1, 0.5f },
			{ m0, 0.5f }, { tip, 1 }, { m1, 0.5f },
		};
		for (const V &v : tris) {
			st->set_color(col);
			st->set_normal(n);
			st->set_uv(Vector2(0.5f, v.t));
			st->add_vertex(v.p);
		}
	}
	return st->commit();
}

} // namespace zama
