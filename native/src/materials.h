// Materials. Every mesh of the same kind shares one material instance, which lets
// Godot batch draws and keeps the number of shader variants small.
// Textures and shaders live in game/assets and game/shaders (see tools/fetch_assets.py).
#pragma once

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>

namespace zama {

class Materials {
public:
	// Plain colours (effects, simple parts).
	static godot::Ref<godot::StandardMaterial3D> solid(const godot::Color &c, float roughness = 0.9f);
	static godot::Ref<godot::StandardMaterial3D> metal(const godot::Color &c);
	static godot::Ref<godot::StandardMaterial3D> glow(const godot::Color &c, float energy = 3.0f);

	// Textured, from game/assets/textures/<base>_albedo.jpg and <base>_normal.jpg.
	// uv_scale: texture repeats per metre. triplanar: no UVs needed (rocks).
	static godot::Ref<godot::StandardMaterial3D> pbr(const char *base, float uv_scale, const godot::Color &tint = godot::Color(1, 1, 1),
			float roughness = 0.85f, float metallic = 0.0f, bool triplanar = false);
	// The same, mapped on the object's own axes (triplanar in object space), for things
	// that move (vehicles, guns, gear): the texture stays put on them.
	static godot::Ref<godot::StandardMaterial3D> pbr_local(const char *base, float uv_scale, const godot::Color &tint = godot::Color(1, 1, 1),
			float roughness = 0.85f, float metallic = 0.0f);

	// Shader materials (game/shaders/*.gdshader).
	static godot::Ref<godot::Material> terrain(bool detail);
	static godot::Ref<godot::Material> foliage(const char *card, const godot::Color &tint, float wind);
	static godot::Ref<godot::Material> grass(float fade_start, float fade_end);
	static godot::Ref<godot::Material> water(bool lava = false);

	static godot::Ref<godot::Texture2D> texture(const godot::String &path);
	static void clear(); // call on shutdown so nothing outlives the engine
};

} // namespace zama
