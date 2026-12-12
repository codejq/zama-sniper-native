// Pooled visual effects: bullet tracers and impact sparks. Nothing is allocated
// during combat; a fixed pool of meshes is shown and hidden. No real lights are
// used (point lights are expensive on phones); flashes are unshaded glow meshes.
#pragma once

#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <vector>

namespace zama {

class Effects {
public:
	void init(godot::Node3D *parent);
	void tracer(const godot::Vector3 &from, const godot::Vector3 &to, bool enemy);
	void spark(const godot::Vector3 &at, bool blood);
	void update(double delta);

private:
	struct Slot { godot::MeshInstance3D *mesh = nullptr; float life = 0; };
	std::vector<Slot> tracers_, sparks_;
	size_t next_tracer_ = 0, next_spark_ = 0;
	godot::Ref<godot::Material> enemy_tracer_, player_tracer_, spark_, blood_;
};

} // namespace zama
