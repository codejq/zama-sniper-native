#include "effects.h"

#include "materials.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>

using namespace godot;

namespace zama {

void Effects::init(Node3D *parent) {
	Ref<BoxMesh> line;
	line.instantiate();
	line->set_size(Vector3(0.035f, 0.035f, 1.0f));
	Ref<SphereMesh> ball;
	ball.instantiate();
	ball->set_radius(0.12f);
	ball->set_height(0.24f);
	ball->set_radial_segments(6);
	ball->set_rings(3);

	enemy_tracer_ = Materials::glow(Color(1.0f, 0.25f, 0.2f), 4.0f);
	player_tracer_ = Materials::glow(Color(1.0f, 0.85f, 0.5f), 3.0f);
	spark_ = Materials::glow(Color(1.0f, 0.7f, 0.3f), 5.0f);
	blood_ = Materials::solid(Color(0.5f, 0.05f, 0.05f));

	auto make = [&](const Ref<Mesh> &mesh) {
		MeshInstance3D *mi = memnew(MeshInstance3D);
		mi->set_mesh(mesh);
		mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		mi->set_visible(false);
		parent->add_child(mi);
		return mi;
	};
	tracers_.resize(24);
	for (Slot &s : tracers_) s.mesh = make(line);
	sparks_.resize(16);
	for (Slot &s : sparks_) s.mesh = make(ball);
}

void Effects::tracer(const Vector3 &from, const Vector3 &to, bool enemy) {
	Vector3 d = to - from;
	float len = d.length();
	if (len < 0.5f || tracers_.empty()) return;
	Slot &s = tracers_[next_tracer_++ % tracers_.size()];
	Vector3 mid = from + d * 0.5f;
	Vector3 up = std::abs(d.normalized().y) > 0.95f ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
	Transform3D xf = Transform3D(Basis(), mid).looking_at(to, up);
	xf.basis = xf.basis.scaled_local(Vector3(1, 1, len));
	s.mesh->set_global_transform(xf);
	s.mesh->set_material_override(enemy ? enemy_tracer_ : player_tracer_);
	s.mesh->set_visible(true);
	s.life = 0.06f;
}

void Effects::spark(const Vector3 &at, bool blood) {
	if (sparks_.empty()) return;
	Slot &s = sparks_[next_spark_++ % sparks_.size()];
	s.mesh->set_global_position(at);
	s.mesh->set_material_override(blood ? blood_ : spark_);
	s.mesh->set_visible(true);
	s.life = 0.18f;
}

void Effects::update(double delta) {
	for (auto *list : { &tracers_, &sparks_ }) {
		for (Slot &s : *list) {
			if (s.life <= 0) continue;
			s.life -= float(delta);
			if (s.life <= 0) s.mesh->set_visible(false);
		}
	}
}

} // namespace zama
