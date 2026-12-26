#include "materials.h"
#include "levels.h"

#include <godot_cpp/classes/fast_noise_lite.hpp>
#include <godot_cpp/classes/noise_texture2d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <map>
#include <string>

using namespace godot;

namespace zama {

namespace {
std::map<std::string, Ref<Material>> &cache() {
	static std::map<std::string, Ref<Material>> c;
	return c;
}
std::string key(const char *kind, const Color &c, float a = 0, float b = 0, const char *extra = "") {
	char buf[160];
	snprintf(buf, sizeof(buf), "%s|%08x|%.3f|%.3f|%s", kind, c.to_rgba32(), a, b, extra);
	return buf;
}
template <typename T>
Ref<T> cached(const std::string &k) {
	auto it = cache().find(k);
	return it == cache().end() ? Ref<T>() : Ref<T>(Object::cast_to<T>(it->second.ptr()));
}
Ref<ShaderMaterial> shader_material(const char *file) {
	Ref<Shader> sh = ResourceLoader::get_singleton()->load(String("res://shaders/") + file);
	Ref<ShaderMaterial> m;
	m.instantiate();
	if (sh.is_valid()) m->set_shader(sh);
	else UtilityFunctions::push_error("Missing shader res://shaders/", file);
	return m;
}
} // namespace

Ref<Texture2D> Materials::texture(const String &path) {
	ResourceLoader *rl = ResourceLoader::get_singleton();
	if (!rl->exists(path)) {
		UtilityFunctions::push_warning("Missing texture ", path, " (run tools/fetch_assets.py)");
		return Ref<Texture2D>();
	}
	return rl->load(path);
}

Ref<StandardMaterial3D> Materials::solid(const Color &col, float roughness) {
	std::string k = key("solid", col, roughness);
	if (auto m = cached<StandardMaterial3D>(k); m.is_valid()) return m;
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_albedo(col);
	m->set_roughness(roughness);
	cache()[k] = m;
	return m;
}

Ref<StandardMaterial3D> Materials::metal(const Color &col) {
	std::string k = key("metal", col);
	if (auto m = cached<StandardMaterial3D>(k); m.is_valid()) return m;
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_albedo(col);
	m->set_metallic(0.7f);
	m->set_roughness(0.45f);
	cache()[k] = m;
	return m;
}

Ref<StandardMaterial3D> Materials::glow(const Color &col, float energy) {
	std::string k = key("glow", col, energy);
	if (auto m = cached<StandardMaterial3D>(k); m.is_valid()) return m;
	Ref<StandardMaterial3D> m;
	m.instantiate();
	m->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	m->set_albedo(col);
	m->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	m->set_emission(col);
	m->set_emission_energy_multiplier(energy);
	cache()[k] = m;
	return m;
}

Ref<StandardMaterial3D> Materials::pbr(const char *base, float uv_scale, const Color &tint, float roughness, float metallic, bool triplanar) {
	std::string k = key("pbr", tint, uv_scale, roughness + metallic * 10 + (triplanar ? 100 : 0), base);
	if (auto m = cached<StandardMaterial3D>(k); m.is_valid()) return m;
	Ref<StandardMaterial3D> m;
	m.instantiate();
	String dir = String("res://assets/textures/") + base;
	Ref<Texture2D> albedo = texture(dir + "_albedo.jpg");
	Ref<Texture2D> normal = texture(dir + "_normal.jpg");
	if (albedo.is_valid()) m->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, albedo);
	if (normal.is_valid()) {
		m->set_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING, true);
		m->set_texture(BaseMaterial3D::TEXTURE_NORMAL, normal);
	}
	m->set_albedo(tint);
	m->set_roughness(roughness);
	m->set_metallic(metallic);
	m->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC);
	if (triplanar) {
		m->set_flag(BaseMaterial3D::FLAG_UV1_USE_TRIPLANAR, true);
		m->set_flag(BaseMaterial3D::FLAG_UV1_USE_WORLD_TRIPLANAR, true);
		m->set_uv1_triplanar_blend_sharpness(4.0f);
	}
	m->set_uv1_scale(Vector3(uv_scale, uv_scale, uv_scale));
	cache()[k] = m;
	return m;
}

Ref<StandardMaterial3D> Materials::pbr_local(const char *base, float uv_scale, const Color &tint, float roughness, float metallic) {
	std::string k = key("pbr_local", tint, uv_scale, roughness + metallic * 10, base);
	if (auto m = cached<StandardMaterial3D>(k); m.is_valid()) return m;
	Ref<StandardMaterial3D> m = pbr(base, uv_scale, tint, roughness, metallic, true)->duplicate();
	m->set_flag(BaseMaterial3D::FLAG_UV1_USE_WORLD_TRIPLANAR, false);
	cache()[k] = m;
	return m;
}

Ref<Material> Materials::terrain(bool detail) {
	std::string k = key("terrain", Color(), detail ? 1 : 0, float(Levels::current_index()));
	if (auto m = cached<Material>(k); m.is_valid()) return m;
	Ref<ShaderMaterial> m = shader_material("terrain.gdshader");
	const char *layers[4] = { "grass", "rock", "dirt", "sand" };
	for (const char *l : layers) {
		m->set_shader_parameter(String(l) + "_albedo", texture(String("res://assets/textures/ground_") + l + "_albedo.jpg"));
		m->set_shader_parameter(String(l) + "_normal", texture(String("res://assets/textures/ground_") + l + "_normal.jpg"));
	}
	m->set_shader_parameter("high_detail", detail);
	const WorldStyle &st = Levels::style();
	m->set_shader_parameter("grass_tint", st.grass_tint);
	m->set_shader_parameter("rock_tint", st.rock_tint);
	m->set_shader_parameter("dirt_tint", st.dirt_tint);
	m->set_shader_parameter("sand_tint", st.sand_tint);
	m->set_shader_parameter("snow_amount", st.snow);
	cache()[k] = m;
	return m;
}

Ref<Material> Materials::foliage(const char *card, const Color &tint, float wind) {
	std::string k = key("foliage", tint, wind, 0, card);
	if (auto m = cached<Material>(k); m.is_valid()) return m;
	Ref<ShaderMaterial> m = shader_material("foliage.gdshader");
	m->set_shader_parameter("card", texture(String("res://assets/foliage/") + card));
	m->set_shader_parameter("tint", tint);
	m->set_shader_parameter("wind", wind);
	cache()[k] = m;
	return m;
}

Ref<Material> Materials::grass(float fade_start, float fade_end) {
	std::string k = key("grass", Color(), fade_start, fade_end + 1000.0f * Levels::current_index());
	if (auto m = cached<Material>(k); m.is_valid()) return m;
	Ref<ShaderMaterial> m = shader_material("grass.gdshader");
	m->set_shader_parameter("fade_start", fade_start);
	m->set_shader_parameter("fade_end", fade_end);
	m->set_shader_parameter("root_color", Levels::style().grass_root);
	m->set_shader_parameter("tip_color", Levels::style().grass_tip);
	cache()[k] = m;
	return m;
}

Ref<Material> Materials::water(bool lava) {
	std::string k = key("water", Color(), lava ? 1.0f : 0.0f);
	if (auto m = cached<Material>(k); m.is_valid()) return m;
	Ref<ShaderMaterial> m = shader_material("water.gdshader");
	// Ripple normal map generated from noise (no texture file needed).
	Ref<FastNoiseLite> noise;
	noise.instantiate();
	noise->set_frequency(0.02f);
	noise->set_fractal_octaves(3);
	Ref<NoiseTexture2D> tex;
	tex.instantiate();
	tex->set_width(512);
	tex->set_height(512);
	tex->set_seamless(true);
	tex->set_as_normal_map(true);
	tex->set_bump_strength(6.0f);
	tex->set_noise(noise);
	m->set_shader_parameter("ripples", tex);
	m->set_shader_parameter("lava", lava);
	cache()[k] = m;
	return m;
}

void Materials::clear() {
	cache().clear();
}

} // namespace zama
