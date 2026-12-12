#include "game.h"
#include "audio.h"
#include "winkeys.h"

#include "actors.h"
#include "hud.h"
#include "player.h"

#include "materials.h"
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_joypad_button.hpp>
#include <godot_cpp/classes/input_event_joypad_motion.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/panorama_sky_material.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

void ZamaGame::parse_args() {
	PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		String a = args[i];
		String v = a.get_slice("=", 1);
		if (a.begins_with("--quality=")) {
			forced_quality_ = v == "low" ? 0 : (v == "high" ? 2 : 1);
		} else if (a.begins_with("--max-fps=")) {
			Engine::get_singleton()->set_max_fps(v.to_int());   // pretend to be a slow machine
		} else if (a == "--no-auto") {
			auto_quality_ = false;
		} else if (a.begins_with("--seed=")) {
			seed_ = uint64_t(v.to_int());
		} else if (a.begins_with("--bench=")) {
			bench_seconds_ = float(v.to_float());
		} else if (a.begins_with("--shot=")) {
			shot_path_ = v;
		} else if (a == "--spawn=village") {
			spawn_village_ = true;
		} else if (a == "--spawn=robot") {
			spawn_robot_ = true;
		} else if (a == "--spawn=tank") {
			spawn_tank_ = true;
		} else if (a == "--spawn=soldier") {
			spawn_robot_ = true;
			spawn_soldier_ = true;
		} else if (a.begins_with("--vm-cam=")) {
			vm_cam_ = v;
		} else if (a.begins_with("--spawn=civilian")) {
			spawn_civilian_ = true;
			if (a.contains(":")) civilian_index_ = a.get_slice(":", 1).to_int();
		} else if (a.begins_with("--fire-at=")) {
			fire_at_ = v.to_float();
		} else if (a == "--carbine") {
			give_carbine_ = true;
		} else if (a == "--scope") {
			start_scoped_ = true;
		} else if (a.begins_with("--shot-delay=")) {
			shot_delay_ = float(v.to_float());
		}
	}
}

// Controls: the browser game's keys (world/src/core/controls.ts) — the arrow-key
// layout (arrows move and turn, Ctrl fires) and WASD + mouse work side by side —
// plus a standard gamepad (Xbox / PlayStation / Switch layouts, via SDL mappings).
void ZamaGame::setup_input() {
	InputMap *im = InputMap::get_singleton();
	auto action = [&](const char *name) {
		StringName a(name);
		if (!im->has_action(a)) im->add_action(a, 0.2f);
		return a;
	};
	auto key = [&](const char *name, Key k) {
		Ref<InputEventKey> e;
		e.instantiate();
		e->set_physical_keycode(k);
		im->action_add_event(action(name), e);
	};
	auto mouse = [&](const char *name, MouseButton b) {
		Ref<InputEventMouseButton> e;
		e.instantiate();
		e->set_button_index(b);
		im->action_add_event(action(name), e);
	};
	auto pad = [&](const char *name, JoyButton b) {
		Ref<InputEventJoypadButton> e;
		e.instantiate();
		e->set_button_index(b);
		e->set_device(-1); // any pad
		im->action_add_event(action(name), e);
	};
	auto axis = [&](const char *name, JoyAxis ax, float sign) {
		Ref<InputEventJoypadMotion> e;
		e.instantiate();
		e->set_axis(ax);
		e->set_axis_value(sign);
		e->set_device(-1);
		im->action_add_event(action(name), e);
	};
	if (im->has_action("move_forward")) return; // already set up (scene reload)
	// Move (arrows / WASD, Home / End strafe, left stick).
	key("move_forward", KEY_UP); key("move_forward", KEY_W); axis("move_forward", JOY_AXIS_LEFT_Y, -1);
	key("move_back", KEY_DOWN); key("move_back", KEY_S); axis("move_back", JOY_AXIS_LEFT_Y, 1);
	key("move_left", KEY_HOME); key("move_left", KEY_A); axis("move_left", JOY_AXIS_LEFT_X, -1);
	key("move_right", KEY_END); key("move_right", KEY_D); axis("move_right", JOY_AXIS_LEFT_X, 1);
	// Turn and look (arrow keys, Page Up / Page Down or Insert / Delete, right stick).
	key("turn_left", KEY_LEFT);
	key("turn_right", KEY_RIGHT);
	key("look_up", KEY_PAGEUP); key("look_up", KEY_INSERT);
	key("look_down", KEY_PAGEDOWN); key("look_down", KEY_DELETE);
	axis("pad_look_left", JOY_AXIS_RIGHT_X, -1);
	axis("pad_look_right", JOY_AXIS_RIGHT_X, 1);
	axis("pad_look_up", JOY_AXIS_RIGHT_Y, -1);
	axis("pad_look_down", JOY_AXIS_RIGHT_Y, 1);
	// Weapon.
	key("fire", KEY_CTRL); mouse("fire", MOUSE_BUTTON_LEFT); axis("fire", JOY_AXIS_TRIGGER_RIGHT, 1);
	mouse("aim", MOUSE_BUTTON_RIGHT); axis("aim", JOY_AXIS_TRIGGER_LEFT, 1);
	action("scope_toggle"); // Right Shift tap (handled by the player) and the touch SCOPE button
	key("zoom", KEY_EQUAL); key("zoom", KEY_MINUS); key("zoom", KEY_KP_ADD); key("zoom", KEY_KP_SUBTRACT); pad("zoom", JOY_BUTTON_RIGHT_SHOULDER);
	pad("zoom_in", JOY_BUTTON_DPAD_UP);
	pad("zoom_out", JOY_BUTTON_DPAD_DOWN);
	key("reload", KEY_BACKSPACE); key("reload", KEY_R); pad("reload", JOY_BUTTON_X);
	key("weapon1", KEY_1); key("weapon1", KEY_KP_1);
	key("weapon2", KEY_2); key("weapon2", KEY_KP_2);
	key("weapon3", KEY_3); key("weapon3", KEY_KP_3);
	key("weapon4", KEY_4); key("weapon4", KEY_KP_4);
	key("weapon5", KEY_5); key("weapon5", KEY_KP_5);
	key("switch_weapon", KEY_Q); pad("switch_weapon", JOY_BUTTON_Y);
	key("medkit", KEY_H); pad("medkit", JOY_BUTTON_DPAD_LEFT);
	key("auto_aim", KEY_T);
	key("next_target", KEY_TAB); mouse("next_target", MOUSE_BUTTON_MIDDLE);
	key("view", KEY_V); pad("view", JOY_BUTTON_BACK);
	key("interact", KEY_ENTER); key("interact", KEY_KP_ENTER); key("interact", KEY_E); pad("interact", JOY_BUTTON_DPAD_RIGHT);
	// Body.
	key("sprint", KEY_SHIFT); pad("sprint", JOY_BUTTON_LEFT_STICK);   // also holds breath while scoped
	pad("hold_breath", JOY_BUTTON_LEFT_SHOULDER);
	key("jump", KEY_SPACE); pad("jump", JOY_BUTTON_A);
	key("crouch", KEY_C); pad("crouch", JOY_BUTTON_B);
	key("prone", KEY_Z); pad("prone", JOY_BUTTON_RIGHT_STICK);
	pad("pause", JOY_BUTTON_START);
}

void ZamaGame::setup_rendering() {
	Viewport *vp = get_viewport();
	vp->set_scaling_3d_mode(q_->render_scale < 0.99f ? Viewport::SCALING_3D_MODE_FSR : Viewport::SCALING_3D_MODE_BILINEAR);
	vp->set_scaling_3d_scale(q_->render_scale);
	vp->set_msaa_3d(q_->msaa >= 4 ? Viewport::MSAA_4X : (q_->msaa >= 2 ? Viewport::MSAA_2X : Viewport::MSAA_DISABLED));
	if (q_->shadows) RenderingServer::get_singleton()->directional_shadow_atlas_set_size(q_->shadow_atlas, true);
	// Measure how long the graphics card takes per frame (for the perf line and auto quality).
	RenderingServer::get_singleton()->viewport_set_measure_render_time(vp->get_viewport_rid(), true);
}

// The ladder auto quality climbs down on a slow GPU. Each step keeps everything
// above it; the world itself (trees, grass, view distance, enemies) never changes,
// only how many pixels are drawn and the costly screen effects.
static constexpr int AUTO_STEPS = 7;

void ZamaGame::apply_auto_step(int step) {
	step = std::clamp(step, 0, AUTO_STEPS - 1);
	if (step != auto_step_) UtilityFunctions::print(vformat("Auto quality: step %d -> %d (frame %.1f ms, GPU %.1f ms)", auto_step_, step, frame_ms_avg_, gpu_ms_));
	auto_step_ = step;
	const int s = auto_step_;
	static const float SCALE[AUTO_STEPS] = { 1.0f, 0.85f, 0.85f, 0.75f, 0.75f, 0.65f, 0.55f };
	float scale = std::max(0.5f, q_->render_scale * SCALE[s]);
	Viewport *vp = get_viewport();
	vp->set_scaling_3d_mode(scale < 0.99f ? Viewport::SCALING_3D_MODE_FSR : Viewport::SCALING_3D_MODE_BILINEAR);
	vp->set_scaling_3d_scale(scale);
	vp->set_fsr_sharpness(0.2f + 0.3f * float(s) / float(AUTO_STEPS - 1));  // a little sharper as it drops
	int msaa = s >= 2 ? 0 : q_->msaa;
	vp->set_msaa_3d(msaa >= 4 ? Viewport::MSAA_4X : (msaa >= 2 ? Viewport::MSAA_2X : Viewport::MSAA_DISABLED));
	if (env_) {
		env_->set_ssao_enabled(q_->ssao && s < 2);
		env_->set_glow_enabled(q_->level != QualityLevel::Low && s < 6);
	}
	if (sun_ && q_->shadows) {
		bool light = s >= 4;
		sun_->set_shadow_mode(q_->shadow_splits >= 4 && !light ? DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS : DirectionalLight3D::SHADOW_PARALLEL_2_SPLITS);
		sun_->set_blend_splits(q_->shadow_splits >= 4 && !light);
		sun_->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, q_->shadow_distance * (light ? 0.6f : 1.0f));
		RenderingServer::get_singleton()->directional_shadow_atlas_set_size(light ? std::min(q_->shadow_atlas, 2048) : q_->shadow_atlas, true);
	}
}

void ZamaGame::step_auto_quality(double delta) {
	if (!auto_quality_ || bench_seconds_ > 0 || run_time_ < 3.0f) return;  // skip the loading hitches
	float ms = float(delta) * 1000.0f;
	if (ms > 400.0f) return;   // a one-off hitch (shader compile, alt-tab), not the steady cost
	auto_time_ += float(delta);
	auto_frames_++;
	double gpu = RenderingServer::get_singleton()->viewport_get_measured_render_time_gpu(get_viewport()->get_viewport_rid());
	if (gpu > 0) { auto_gpu_ += float(gpu); auto_gpu_samples_++; }
	auto_calm_ += float(delta);
	if (auto_time_ < 1.0f) return;
	frame_ms_avg_ = auto_time_ * 1000.0f / float(auto_frames_);
	gpu_ms_ = auto_gpu_samples_ ? auto_gpu_ / float(auto_gpu_samples_) : 0.0f;
	auto_time_ = 0; auto_frames_ = 0; auto_gpu_ = 0; auto_gpu_samples_ = 0;

	const bool slow = frame_ms_avg_ > 1000.0f / 40.0f;                 // under 40 FPS
	const bool spare = gpu_ms_ > 0 ? gpu_ms_ < 9.0f && frame_ms_avg_ < 20.0f : frame_ms_avg_ < 12.0f;
	// Fewer pixels only help when the graphics card is what holds the frame back.
	const bool gpu_bound = gpu_ms_ <= 0.0f || gpu_ms_ > frame_ms_avg_ * 0.6f;
	if (slow && gpu_bound && auto_step_ < AUTO_STEPS - 1 && auto_calm_ > 1.0f) {
		// Bigger jumps when it is very slow, so a weak card gets playable in seconds.
		apply_auto_step(auto_step_ + (frame_ms_avg_ > 60.0f ? 2 : 1));
		auto_calm_ = 0;
	} else if (spare && auto_step_ > 0 && auto_calm_ > 5.0f) {
		apply_auto_step(auto_step_ - 1);
		auto_calm_ = 0;
	}
	// Still slow with every step taken: the preset itself is too heavy for this machine.
	// Early in a run, switch down a preset (more trees and grass go) and keep it.
	// (Also when the processor is the limit: a lighter preset has fewer enemies and trees.)
	auto_slow_ = slow && (auto_step_ == AUTO_STEPS - 1 || !gpu_bound) && frame_ms_avg_ > 1000.0f / 28.0f ? auto_slow_ + 1.0f : 0.0f;
	if (auto_slow_ >= 4.0f && level_ != QualityLevel::Low && forced_quality_ < 0 && run_time_ < 60.0f) {
		Quality::save(QualityLevel(int(level_) - 1));
		UtilityFunctions::print("Auto quality: too slow on ", q_->name, ", switching to a lighter preset");
		restart();
	}
}

void ZamaGame::setup_environment() {
	// Sky: a CC0 HDR photo of a partly cloudy sky (Poly Haven), which also lights
	// the scene (ambient + reflections). Falls back to a procedural sky if missing.
	Ref<Sky> sky;
	sky.instantiate();
	Ref<Texture2D> hdr = ResourceLoader::get_singleton()->load("res://assets/sky/sky.hdr");
	if (hdr.is_valid()) {
		Ref<PanoramaSkyMaterial> pano;
		pano.instantiate();
		pano->set_panorama(hdr);
		pano->set_energy_multiplier(1.0f);
		sky->set_material(pano);
	} else {
		UtilityFunctions::push_warning("assets/sky/sky.hdr missing: run tools/fetch_assets.py");
		Ref<ProceduralSkyMaterial> sky_mat;
		sky_mat.instantiate();
		sky_mat->set_sky_top_color(Color(0.3f, 0.5f, 0.8f));
		sky_mat->set_sky_horizon_color(Color(0.72f, 0.8f, 0.88f));
		sky->set_material(sky_mat);
	}
	sky->set_radiance_size(q_->level == QualityLevel::Low ? Sky::RADIANCE_SIZE_32 : Sky::RADIANCE_SIZE_128);
	sky->set_process_mode(Sky::PROCESS_MODE_QUALITY);

	// The sun's direction in the HDR image (its brightest pixel, measured once
	// offline). The sky is turned so the sun lights the valley
	// from behind the player's right shoulder at the start.
	const float sky_turn = 1.5708f;
	const Vector3 sun_in_image(0.3767f, 0.7420f, -0.5546f);
	Vector3 to_sun = Basis(Vector3(0, 1, 0), sky_turn).inverse().xform(sun_in_image).normalized();

	Ref<Environment> env;
	env.instantiate();
	env->set_background(Environment::BG_SKY);
	env->set_sky(sky);
	env->set_sky_rotation(Vector3(0, sky_turn, 0));
	env->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	env->set_ambient_light_sky_contribution(1.0f);
	env->set_reflection_source(Environment::REFLECTION_SOURCE_SKY);
	env->set_tonemapper(Environment::TONE_MAPPER_AGX);
	env->set_tonemap_exposure(1.0f);
	env->set_tonemap_white(6.0f);
	// Exponential fog that takes its colour from the sky (aerial perspective):
	// distant hills fade into blue haze instead of popping at the far plane.
	env->set_fog_enabled(true);
	env->set_fog_mode(Environment::FOG_MODE_EXPONENTIAL);
	env->set_fog_light_color(Color(0.68f, 0.76f, 0.86f));
	env->set_fog_density(1.0f / q_->view_distance);
	env->set_fog_aerial_perspective(0.5f);
	env->set_fog_sky_affect(0.0f);
	env->set_fog_sun_scatter(0.15f);
	// Glow on bright highlights (sun glints on water, muzzle flash).
	env->set_glow_enabled(q_->level != QualityLevel::Low);
	env->set_glow_intensity(0.6f);
	env->set_glow_bloom(0.05f);
	env->set_glow_hdr_bleed_threshold(1.2f);
	// Screen-space ambient occlusion (Forward+ only; ignored by the mobile renderer).
	env->set_ssao_enabled(q_->ssao);
	env->set_ssao_radius(1.2f);
	env->set_ssao_intensity(1.6f);
	env->set_adjustment_enabled(true);
	env->set_adjustment_saturation(1.08f);
	env->set_adjustment_contrast(1.04f);

	env_ = env.ptr();
	WorldEnvironment *we = memnew(WorldEnvironment);
	we->set_name("Environment");
	we->set_environment(env);
	add_child(we);

	sun_ = memnew(DirectionalLight3D);
	sun_->set_name("Sun");
	add_child(sun_);
	sun_->look_at_from_position(Vector3(), -to_sun, Vector3(0, 0, 1));
	sun_->set_param(Light3D::PARAM_ENERGY, 1.6f);
	sun_->set_color(Color(1.0f, 0.95f, 0.86f));
	sun_->set_sky_mode(DirectionalLight3D::SKY_MODE_LIGHT_ONLY); // the HDR already shows the sun
	sun_->set_shadow(q_->shadows);
	sun_->set_shadow_mode(q_->shadow_splits >= 4 ? DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS : DirectionalLight3D::SHADOW_PARALLEL_2_SPLITS);
	sun_->set_blend_splits(q_->shadow_splits >= 4);
	sun_->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, q_->shadow_distance);
	sun_->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS, 1.5f);
}

void ZamaGame::_exit_tree() {
	block_accessibility_shortcuts(false);   // give Windows its Sticky / Filter Keys shortcuts back
}

void ZamaGame::_ready() {
	block_accessibility_shortcuts(true);
	parse_args();
	setup_input();

	level_ = forced_quality_ >= 0 ? QualityLevel(forced_quality_) : Quality::load_or_detect(&quality_reason_);
	if (forced_quality_ >= 0) quality_reason_ = "command line";
	q_ = &Quality::preset(level_);
	UtilityFunctions::print("Zama Sniper Native: quality ", q_->name, " (", quality_reason_, "), seed ", int64_t(seed_));

	touch_ui_ = OS::get_singleton()->has_feature("mobile") || DisplayServer::get_singleton()->is_touchscreen_available();
	touch_.active = touch_ui_;

	setup_rendering();
	setup_environment();
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a.begins_with("--auto-step=")) { auto_quality_ = false; apply_auto_step(a.get_slice("=", 1).to_int()); }
	}

	world_ = std::make_unique<World>(seed_, *q_);
	world_->build(this);
	fx_.init(this);

	player_ = memnew(Player);
	player_->set_name("Player");
	add_child(player_);
	sound().setup(this);
	player_->setup(this, &touch_, q_->view_distance);
	player_->set_global_position(world_->player_start());
	if (spawn_village_) {
		Vector3 v = world_->village_center();
		Vector3 from = world_->ground(v.x, v.z + 45.0f) + Vector3(0, 1.0f, 0);
		player_->set_global_position(from);
		player_->face(v);
	}
	if (give_carbine_) {
		player_->take_carbine();
		player_->debug_use_carbine();
	}
	// Debug: --gun=N (0 carbine, 1 SMG, 2 shotgun, 3 DMR) starts with every gun, N in hand.
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (!a.begins_with("--gun=")) continue;
		for (int g = 0; g < GUN_COUNT; g++) player_->take_gun(Gun(g));
		player_->debug_use_gun(std::clamp(int(a.get_slice("=", 1).to_int()), 0, GUN_COUNT - 1));
	}
	spawn_gifts();
	// Debug: --at-trap stands 6 m from a pit facing it, --at-gift=N in house N facing its gift.
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a == "--at-trap" && !world_->traps().empty()) {
			const Trap &t = world_->traps()[world_->traps().size() / 2];
			Vector3 from = world_->ground(t.pos.x + 6.0f, t.pos.z) + Vector3(0, 0.3f, 0);
			player_->set_global_position(from);
			player_->face(t.pos);
		} else if (a.begins_with("--at-gift=") && !gifts_.empty()) {
			const Gift &g = gifts_[std::clamp(int(a.get_slice("=", 1).to_int()), 0, int(gifts_.size()) - 1)];
			const House &h = world_->houses()[&g - gifts_.data()];
			Vector3 from = h.center + (g.pos - h.center) * -0.6f;
			from.y = h.center.y + 0.3f;
			player_->set_global_position(from);
			player_->face(g.pos);
		}
	}
	if (start_scoped_) touch_.scope_toggle = true;
	world_->update(player_->get_global_position());
	if (!shot_path_.is_empty()) player_->god_mode = true; // screenshots must not die first
	if (OS::get_singleton()->get_cmdline_user_args().has("--mortal")) player_->god_mode = false;
	if (bench_seconds_ > 0) {
		player_->god_mode = true;
		player_->autopilot = true;
	}

	ai_.spawn(this, *world_, *q_, seed_);
	robots_total_ = int(ai_.robots().size());
	// Tanks patrol as in the browser game: one round the village, the rest across open country.
	tanks_.spawn(this, *world_, std::max(4, q_->robots / 12) + 1, seed_);
	if (spawn_tank_ && tanks_.total() > 0) {
		const Tank &t = tanks_.list()[0];
		Vector3 away = Vector3(std::sin(t.heading + 1.2f), 0, std::cos(t.heading + 1.2f)) * 45.0f;
		if (OS::get_singleton()->get_cmdline_user_args().has("--solo")) {
			for (Robot *o : ai_.robots()) o->set_visible(false);
		}
		Vector3 from = world_->ground(t.pos.x + away.x, t.pos.z + away.z) + Vector3(0, 0.3f, 0);
		player_->set_global_position(from);
		player_->face(t.pos + Vector3(0, 1.4f, 0));
		world_->update(from);
	}
	if (spawn_tank_ && tanks_.total() > 0 && OS::get_singleton()->get_cmdline_user_args().has("--tank-cam")) {
		// Debug: a camera riding beside the first tank, looking at it.
		Camera3D *cam = memnew(Camera3D);
		Node3D *body = tanks_.list()[0].body;
		body->add_child(cam);
		Vector3 eye(7.5f, 3.2f, 8.5f);
		cam->set_transform(Transform3D(Basis::looking_at(Vector3(0, 1.2f, 0) - eye, Vector3(0, 1, 0)), eye));
		cam->set_fov(55.0f);
		cam->make_current();
		if (OS::get_singleton()->get_cmdline_user_args().has("--kill-tank")) {
			Tank &t = const_cast<Tank &>(tanks_.list()[0]);
			tanks_.damage(t, 1000.0f, player_->get_global_position());
		}
	}
	if (!vm_cam_.is_empty()) {
		// Debug views of the first-person arms and rifle (camera space, -Z forward).
		Camera3D *dbg = memnew(Camera3D);
		player_->camera()->add_child(dbg);
		Vector3 pos = vm_cam_ == "side" ? Vector3(0.9f, -0.15f, -0.35f) : (vm_cam_ == "front" ? Vector3(0.1f, -0.1f, -1.3f) : (vm_cam_ == "top" ? Vector3(0.1f, 0.8f, -0.3f) : Vector3()));
		Vector3 at(0.1f, -0.25f, -0.32f);
		if (vm_cam_ == "wide") {
			dbg->set_fov(110.0f);
		} else {
			dbg->set_transform(Transform3D(Basis::looking_at(at - pos, vm_cam_ == "top" ? Vector3(0, 0, -1) : Vector3(0, 1, 0)), pos));
			dbg->set_fov(45.0f);
		}
		dbg->set_near(0.01f);
		dbg->make_current();
	}
	if (spawn_civilian_ && !ai_.civilians().empty()) {
		// Debug view: stand 2.5 m in front of a civilian, looking at their face.
		Node3D *civ = ai_.civilians()[std::min<size_t>(civilian_index_, ai_.civilians().size() - 1)];
		Vector3 c = civ->get_global_position();
		if (OS::get_singleton()->get_cmdline_user_args().has("--solo")) {
			for (Civilian *o : ai_.civilians()) if (o != civ) o->set_visible(false);
			for (Robot *o : ai_.robots()) o->set_visible(false);
		}
		Vector3 ahead = -civ->get_global_transform().basis.get_column(2); // the body is turned to face -Z
		ahead.y = 0;
		ahead = ahead.length() > 0.01f ? ahead.normalized() * 4.0f : Vector3(4.0f, 0, 0);
		Vector3 from = world_->ground(c.x + ahead.x, c.z + ahead.z) + Vector3(0, 0.3f, 0);
		player_->set_global_position(from);
		player_->face(c + Vector3(0, 1.7f, 0));
		world_->update(from);
	}
	if (spawn_robot_ && !ai_.robots().empty()) {
		// Debug view: stand a few metres from the first robot (or soldier), looking at it.
		Robot *pick = ai_.robots()[0];
		for (Robot *r : ai_.robots()) {
			if (r->is_soldier() == spawn_soldier_) { pick = r; break; }
		}
		Vector3 r = pick->get_global_position();
		float off = pick->is_soldier() ? 1.6f : 2.5f;
		if (OS::get_singleton()->get_cmdline_user_args().has("--far")) off = 25.0f; // about 35 m away
		Vector3 from = world_->ground(r.x + off, r.z + off) + Vector3(0, 1.0f, 0);
		player_->set_global_position(from);
		player_->face(r + Vector3(0, 1.2f * pick->scale, 0));
		world_->update(from);
	}

	CanvasLayer *ui = memnew(CanvasLayer);
	ui->set_name("UI");
	add_child(ui);
	hud_ = memnew(Hud);
	hud_->set_name("Hud");
	ui->add_child(hud_);
	hud_->setup(this);
	if (touch_ui_) {
		touch_controls_ = memnew(TouchControls);
		touch_controls_->set_name("Touch");
		ui->add_child(touch_controls_);
		touch_controls_->setup(this);
	} else if (bench_seconds_ <= 0 && shot_path_.is_empty()) {
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
	}

	UtilityFunctions::print(vformat("World: %d trees, %d houses, %d robots, quality %s",
			world_->tree_count(), int(world_->houses().size()), robots_total_, q_->name));
	int soldiers = 0;
	for (Robot *r : ai_.robots()) soldiers += r->is_soldier() ? 1 : 0;
	if (OS::get_singleton()->get_cmdline_user_args().has("--where")) {
		UtilityFunctions::print("player ", player_->get_global_position());
		for (Civilian *c : ai_.civilians()) UtilityFunctions::print("civ ", c->home, " ", c->get_global_position(), " d=", flat_dist(c->get_global_position(), player_->get_global_position()));
	}
	show_message(vformat("Clear Green Valley: %d robots, %d soldiers and %d tanks. Don't shoot civilians.", robots_total_ - soldiers, soldiers, tanks_.total()), 6.0f);
}

void ZamaGame::_physics_process(double delta) {
	if (!player_ || paused_) return;
	player_->step(delta);
	ai_.physics_step(float(delta), *player_, fx_);
	tanks_.step(float(delta), *player_, ai_, *this);
	step_pickups(float(delta));
	step_gifts(float(delta));
	step_traps();
	if (fire_at_ > 0 && run_time_ >= fire_at_) {
		fire_at_ = 0;
		// Debug shot: aim at the nearest enemy's chest first.
		Robot *best = nullptr;
		for (Robot *r : ai_.robots()) {
			if (r->alive() && (!best || flat_dist(r->get_global_position(), player_->get_global_position()) < flat_dist(best->get_global_position(), player_->get_global_position()))) best = r;
		}
		if (best && spawn_robot_) player_->face(best->chest());
		player_->debug_fire();
	}

	if (!ended_) {
		if (player_->is_dead()) {
			ended_ = true;
			if (player_->fell_in_trap())
				show_message(touch_ui_ ? "You fell into a spike trap! Tap to play this level again." : "You fell into a spike trap! Press R to play this level again.", 1e9f);
			else
				show_message(touch_ui_ ? "You were destroyed. Tap to try again." : "You were destroyed. Press R to try again.", 1e9f);
		} else if (ai_.stats().robots_alive == 0 && tanks_.alive() == 0) {
			ended_ = true;
			show_message("Green Valley is clear!", 1e9f);
		}
	}
}

void ZamaGame::_process(double delta) {
	run_time_ += float(delta);
	fx_.update(delta);
	if (player_ && player_->camera()) sound().set_listener(player_->camera()->get_global_transform());
	sound().update(run_time_);
	// People chatting by their houses: now and then one of the talkers near the sniper says something.
	chatter_timer_ -= float(delta);
	if (chatter_timer_ <= 0 && player_) {
		chatter_timer_ = 0.6f + float(std::rand() % 100) / 100.0f;
		std::vector<Civilian *> near;
		for (Civilian *c : ai_.civilians()) {
			if (c->alive() && c->talker && !c->is_dog() && c->state == CivilianState::Wander &&
					c->get_global_position().distance_to(player_->get_global_position()) < 24.0f) near.push_back(c);
		}
		if (!near.empty()) {
			Civilian *c = near[std::rand() % near.size()];
			sound().chatter(c->get_global_position() + Vector3(0, 1.5f * c->scale, 0), c->is_child() || std::rand() % 2 == 0);
		}
	}
	if (player_) world_->update(player_->get_global_position());
	if (message_timer_ > 0) {
		message_timer_ -= float(delta);
		if (message_timer_ <= 0) message_ = "";
	}
	if (!hint_shown_ && run_time_ > 6.5f && message_.is_empty()) {
		hint_shown_ = true;
		show_message(U("Beware of spike traps · gifts are hidden in the houses"), 5.0f);
	}
	step_auto_quality(delta);
	update_perf(delta);
	if (hud_) {
		// Nothing but the game on screen while the sniper walks or runs (the scope
		// stays); the HUD comes back as soon as he stops.
		bool moving = player_ && !player_->is_dead() && player_->is_moving() && !player_->is_scoped();
		hud_alpha_ += ((moving ? 0.0f : 1.0f) - hud_alpha_) * std::min(1.0f, float(delta) * (moving ? 4.0f : 8.0f));
		hud_->set_modulate(Color(1, 1, 1, hud_alpha_));
		hud_->queue_redraw();
	}
	if (touch_controls_) touch_controls_->queue_redraw();

	if (bench_seconds_ > 0) {
		if (run_time_ > 3.0f) frame_ms_.push_back(float(delta * 1000.0));
		if (run_time_ > 3.0f + bench_seconds_) finish_bench();
	}
	if (!shot_path_.is_empty() && run_time_ > shot_delay_) {
		Ref<ViewportTexture> tex = get_viewport()->get_texture();
		if (tex.is_valid()) {
			Ref<Image> img = tex->get_image();
			if (img.is_valid()) {
				img->save_png(shot_path_);
				UtilityFunctions::print("Screenshot saved to ", shot_path_);
				if (OS::get_singleton()->get_cmdline_user_args().has("--ai-debug")) {
					// Who is near, and can the player see them (eye to chest, terrain and props)?
					PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
					Vector3 eye = player_->eye_position();
					UtilityFunctions::print("PLAYER vel=", player_->get_velocity(), " moving=", player_->is_moving(), " target=", player_->has_target(), " ", player_->target_label());
					for (Robot *r : ai_.robots()) {
						float d = flat_dist(r->get_global_position(), eye);
						if (d > 70.0f) continue;
						Ref<PhysicsRayQueryParameters3D> q = PhysicsRayQueryParameters3D::create(eye, r->chest(), LAYER_WORLD);
						bool visible = space->intersect_ray(q).is_empty();
						UtilityFunctions::print(r->get_name(), " squad=", r->squad, " guard=", r->guard, " fired=", r->since_fired, " state=", int(r->state), " from_post=", int(flat_dist(r->get_global_position(), r->post)), " alive=", r->alive(), " d=", int(d), " hiding=", r->hiding,
								" suppressed=", r->suppressed, " crouched=", r->is_crouched(), " visible=", visible);
					}
				}
			}
		}
		shot_path_ = "";
		if (bench_seconds_ <= 0) get_tree()->quit();
	}
}

void ZamaGame::update_perf(double delta) {
	perf_timer_ -= float(delta);
	if (perf_timer_ > 0) return;
	perf_timer_ = 0.5f;
	const AiStats &s = ai_.stats();
	double fps = Engine::get_singleton()->get_frames_per_second();
	// Godot's "process" time also includes waiting for the graphics card, so show
	// the GPU's own time beside it to tell which one holds the frame back.
	double cpu_ms = Performance::get_singleton()->get_monitor(Performance::TIME_PROCESS) * 1000.0 +
			Performance::get_singleton()->get_monitor(Performance::TIME_PHYSICS_PROCESS) * 1000.0;
	double gpu_ms = RenderingServer::get_singleton()->viewport_get_measured_render_time_gpu(get_viewport()->get_viewport_rid());
	uint64_t draws = RenderingServer::get_singleton()->get_rendering_info(RenderingServer::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME);
	perf_line_ = vformat("%d FPS | CPU %.1f ms | GPU %.1f ms | %d%% res | %d draws | robots %d (near %d, mid %d, far %d) | AI %d thinks %d rays | %s%s (F2) ",
			int(fps), cpu_ms, gpu_ms, int(get_viewport()->get_scaling_3d_scale() * 100.0f + 0.5f), int64_t(draws), s.robots_alive, s.near, s.mid, s.far, s.thinks, s.rays, q_->name,
			auto_step_ > 0 ? String(vformat(" auto -%d", auto_step_)) : String());
}

void ZamaGame::finish_bench() {
	if (OS::get_singleton()->get_cmdline_user_args().has("--ai-debug")) {
		// How far each kind strayed from where it started: guards should stay put.
		int g = 0, g_out = 0, h = 0, h_moved = 0;
		float g_max = 0;
		for (Robot *r : ai_.robots()) {
			float d = flat_dist(r->get_global_position(), r->post);
			if (r->guard) { g++; g_out += d > r->guard_radius + 4.0f; g_max = std::max(g_max, d); }
			else { h++; h_moved += d > 40.0f; }
		}
		UtilityFunctions::print("GUARDS ", g, " outside their ground ", g_out, " max from post ", int(g_max), " m | HUNTERS ", h, " moved over 40 m ", h_moved);
	}
	std::vector<float> v = frame_ms_;
	if (v.empty()) return;
	std::sort(v.begin(), v.end());
	double sum = 0;
	for (float f : v) sum += f;
	double avg = sum / v.size();
	float p99 = v[std::min(v.size() - 1, size_t(v.size() * 0.99))];
	String line = vformat("BENCH quality=%s frames=%d avg_ms=%.2f avg_fps=%.1f p99_ms=%.2f low1_fps=%.1f robots=%d gpu=\"%s\"",
			q_->name, int(v.size()), avg, 1000.0 / avg, p99, 1000.0 / p99, robots_total_,
			RenderingServer::get_singleton()->get_video_adapter_name());
	UtilityFunctions::print(line);
	Ref<FileAccess> f = FileAccess::open("user://bench.txt", FileAccess::WRITE);
	if (f.is_valid()) f->store_line(line);
	bench_seconds_ = 0;
	get_tree()->quit();
}

void ZamaGame::set_paused(bool paused) {
	paused_ = paused;
	sound().set_muted(paused);
	if (paused) {
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
		show_message(touch_ui_ ? U("PAUSED · tap to resume") : U("PAUSED · click, Esc or Start to resume"), 1e9f);
	} else {
		show_message("", 0.0f);
	}
}

void ZamaGame::_unhandled_input(const Ref<InputEvent> &event) {
	const bool dead = player_ && player_->is_dead();
	if (event->is_action_pressed("pause")) {
		if (dead) restart();
		else set_paused(!paused_);
		return;
	}
	if (dead && (event->is_action_pressed("jump") || event->is_action_pressed("reload"))) {
		restart();
		return;
	}
	Ref<InputEventKey> k = event;
	if (k.is_valid() && k->is_pressed() && !k->is_echo()) {
		switch (k->get_physical_keycode()) {
			case KEY_ESCAPE:
				if (!dead) set_paused(!paused_);
				break;
			case KEY_F2:
				cycle_quality();
				break;
			case KEY_F3:
				if (hud_) hud_->show_perf = !hud_->show_perf;
				break;
			default:
				break;
		}
	}
	Ref<InputEventMouseButton> mb = event;
	if (paused_ && mb.is_valid() && mb->is_pressed()) set_paused(false);
}

void ZamaGame::restart() {
	get_tree()->reload_current_scene();
}

void ZamaGame::cycle_quality() {
	Quality::save(Quality::next(level_));
	restart();
}

void ZamaGame::show_message(const String &text, float seconds) {
	message_ = text;
	message_timer_ = seconds;
}

void ZamaGame::player_fired(const Vector3 &pos, const Vector3 &eye, const Vector3 &dir) {
	ai_.on_player_fired(pos, eye, dir);
	tanks_.hear(pos);
}

void ZamaGame::player_hit(Object *collider, const Vector3 &pos, float distance, float body_damage, float head_damage) {
	if (Robot *r = Object::cast_to<Robot>(collider)) {
		float height = pos.y - r->get_global_position().y;
		bool head = r->is_head_height(height);
		fx_.spark(pos, false);
		bool killed = r->take_hit(height, head ? head_damage : body_damage);
		sound().impact(head ? 2 : 1);
		if (killed) {
			if (r->is_soldier()) sound().soldier_down(r->chest());
			else sound().robot_down(r->chest());
		}
		ai_.on_robot_hit(r, player_->eye_position(), killed);
		if (killed) {
			// It drops its gun beside it, for the sniper to take.
			r->drop_gun();
			Vector3 side = r->get_global_transform().basis.get_column(0) * 1.4f;
			spawn_pickup(world_->ground(r->get_global_position().x + side.x, r->get_global_position().z + side.z), r->gun_type);
			int left = ai_.stats().robots_alive - 1;
			const char *what = r->is_soldier() ? "SOLDIER DOWN" : "ROBOT DOWN";
			show_message(head ? vformat(U("HEADSHOT · %d m · %d enemies left"), int(distance), left) : vformat(U("%s · %d m · %d left"), what, int(distance), left), 2.5f);
		}
	} else if (Tank *t = tanks_.find(collider)) {
		// Rifle and DMR rounds take a quarter of a tank's armour, carbine rounds much
		// less, SMG rounds and shotgun pellets hardly any.
		fx_.spark(pos, false);
		float armour = body_damage >= 60.0f ? 100.0f : (body_damage >= 30.0f ? 25.0f : 5.0f);
		sound().impact(1);
		if (tanks_.damage(*t, armour, player_->get_global_position())) {
			show_message(vformat(U("TANK DESTROYED · %d m · %d tanks left"), int(distance), tanks_.alive()), 2.5f);
		} else {
			show_message(vformat("Tank hit: %d%% armour left", int(std::max(0.0f, t->health) / 4.0f)), 1.5f);
		}
	} else if (Civilian *c = Object::cast_to<Civilian>(collider)) {
		fx_.spark(pos, true);
		sound().impact(1);
		if (c->is_dog()) sound().bark(pos);
		else sound().scream(pos);
		c->kill();
		civilians_hit_++;
		// Killing an innocent costs half the sniper's power: health and armour.
		player_->lose_power(0.5f);
		show_message(c->is_dog() ? U("You shot a family's dog! You lost half your power") : (c->is_child() ? U("You shot a child! You lost half your power") : U("You shot a civilian! You lost half your power")), 3.5f);
	} else {
		fx_.spark(pos, false);
		sound().impact(0);
	}
}

void ZamaGame::spawn_pickup(const Vector3 &pos, int gun) {
	// Old pickups vanish once there are many, so the scene stays light.
	if (pickups_.size() >= 30) {
		pickups_.front().node->queue_free();
		pickups_.erase(pickups_.begin());
	}
	Node3D *root = memnew(Node3D);
	root->set_name("Pickup");
	add_child(root);
	root->set_global_position(pos + Vector3(0, 0.45f, 0));
	Node3D *item = memnew(Node3D);
	root->add_child(item);
	// The gun itself, 1.5x life size, lying across.
	Node3D *model = build_gun_mesh(Gun(gun), true);
	model->set_scale(Vector3(1.5f, 1.5f, 1.5f));
	model->set_rotation(Vector3(0, 1.5708f, 0));
	item->add_child(model);
	// A faint amber beacon so it can be found in the grass.
	Ref<CylinderMesh> beam;
	beam.instantiate();
	beam->set_top_radius(0.015f);
	beam->set_bottom_radius(0.04f);
	beam->set_height(2.4f);
	beam->set_radial_segments(6);
	MeshInstance3D *bm = memnew(MeshInstance3D);
	bm->set_mesh(beam);
	// Beacon colour by kind: amber carbine, green SMG, red shotgun, blue DMR.
	const Color beacon[GUN_COUNT] = { Color(1.0f, 0.7f, 0.25f), Color(0.4f, 1.0f, 0.4f), Color(1.0f, 0.35f, 0.3f), Color(0.4f, 0.7f, 1.0f) };
	bm->set_material_override(Materials::glow(beacon[std::clamp(gun, 0, GUN_COUNT - 1)], 2.5f));
	bm->set_position(Vector3(0, 1.0f, 0));
	bm->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	root->add_child(bm);
	pickups_.push_back({ root, item, pos + Vector3(0, 0.45f, 0), 0.0f, gun });
}

void ZamaGame::step_pickups(float delta) {
	if (pickups_.empty() || !player_) return;
	Vector3 feet = player_->get_global_position();
	for (size_t i = 0; i < pickups_.size();) {
		Pickup &p = pickups_[i];
		p.age += delta;
		p.item->rotate_y(delta * 1.8f);
		p.item->set_position(Vector3(0, std::sin(p.age * 2.6f) * 0.05f, 0));
		// Walking up to a fallen enemy's gun takes it.
		if (p.age > 0.8f && !player_->is_dead() && flat_dist(p.pos, feet) < 2.0f && std::abs(p.pos.y - feet.y - 0.6f) < 1.6f) {
			String got = player_->take_gun(Gun(p.gun));
			sound().pickup(true);
			if (player_->add_medkit()) got += U(" · +1 MEDKIT");
			show_message(got, 2.6f);
			p.node->queue_free();
			pickups_.erase(pickups_.begin() + i);
			continue;
		}
		i++;
	}
}

// ---- Traps and gifts ----

void ZamaGame::step_traps() {
	if (!player_ || player_->is_dead() || player_->fell_in_trap()) return;
	world_->set_traps_revealed(player_->boost_time(Player::BOOST_TRAPS) > 0);
	if (player_->god_mode || !player_->is_on_floor()) return;
	if (const Trap *t = world_->trap_at(player_->get_global_position())) {
		player_->fall_in_trap(t->pos);
		sound().scream(t->pos + Vector3(0, 1.0f, 0));
		show_message("SPIKE TRAP!", 2.0f);
	}
}

namespace {
struct GiftInfo { const char *name; const char *effect; Color box; };
const GiftInfo GIFTS[] = {
	{ "FIRST AID", "full health", Color(0.8f, 0.12f, 0.12f) },
	{ "MEDKITS", "+2 medkits", Color(0.92f, 0.92f, 0.9f) },
	{ "AMMO CRATE", "rounds for every gun", Color(0.36f, 0.42f, 0.2f) },
	{ "ARMOUR VEST", "full armour", Color(0.3f, 0.45f, 0.7f) },
	{ "DOUBLE DAMAGE", "every shot hits twice as hard for 60 s", Color(0.95f, 0.45f, 0.08f) },
	{ "SWIFT BOOTS", "run 35% faster for 60 s", Color(0.15f, 0.75f, 0.8f) },
	{ "IRON SKIN", "enemy hits do half damage for 45 s", Color(0.5f, 0.25f, 0.7f) },
	{ "TRAP FINDER", "every spike trap glows red for 90 s", Color(0.95f, 0.8f, 0.15f) },
};
} // namespace

void ZamaGame::spawn_gifts() {
	// A different gift in each house: the kinds in a shuffled order, so every
	// room holds something else (more houses than kinds repeat from the start).
	Rng rng(seed_ ^ 0x61F7ull);
	std::vector<int> order;
	for (int k = 0; k < GIFT_KINDS; k++) order.push_back(k);
	for (int i = GIFT_KINDS - 1; i > 0; i--) std::swap(order[i], order[rng.range_i(0, i)]);
	const auto &houses = world_->houses();
	for (size_t hi = 0; hi < houses.size(); hi++) {
		const House &h = houses[hi];
		Basis b(Vector3(0, 1, 0), h.yaw);
		// In a back corner of the room, away from the door.
		Vector3 pos = h.center + b.xform(Vector3(rng.chance(0.5f) ? 2.4f : -2.4f, 0.16f, -2.1f));
		int kind = order[hi % GIFT_KINDS];
		const GiftInfo &info = GIFTS[kind];

		Node3D *root = memnew(Node3D);
		root->set_name(vformat("Gift_%d", int(hi)));
		add_child(root);
		root->set_global_position(pos);
		Node3D *item = memnew(Node3D);
		root->add_child(item);
		auto box = [&](const Vector3 &size, const Vector3 &at, const Ref<Material> &mat, float yaw = 0.0f) {
			Ref<BoxMesh> m;
			m.instantiate();
			m->set_size(size);
			MeshInstance3D *mi = memnew(MeshInstance3D);
			mi->set_mesh(m);
			mi->set_material_override(mat);
			mi->set_position(at);
			mi->set_rotation(Vector3(0, yaw, 0.0f));
			item->add_child(mi);
		};
		// A wrapped present: coloured box, glowing gold ribbons and a bow.
		Ref<Material> ribbon = Materials::glow(Color(1.0f, 0.82f, 0.3f), 1.4f);
		box(Vector3(0.5f, 0.42f, 0.5f), Vector3(0, 0.21f, 0), Materials::solid(info.box, 0.55f));
		box(Vector3(0.53f, 0.44f, 0.09f), Vector3(0, 0.21f, 0), ribbon);
		box(Vector3(0.09f, 0.44f, 0.53f), Vector3(0, 0.21f, 0), ribbon);
		box(Vector3(0.2f, 0.08f, 0.07f), Vector3(-0.08f, 0.46f, 0), ribbon, 0.5f);
		box(Vector3(0.2f, 0.08f, 0.07f), Vector3(0.08f, 0.46f, 0), ribbon, -0.5f);
		// A soft light so it can be seen in the dim room.
		OmniLight3D *light = memnew(OmniLight3D);
		light->set_color(info.box.lerp(Color(1, 0.9f, 0.6f), 0.5f));
		light->set_param(Light3D::PARAM_ENERGY, 0.8f);
		light->set_param(Light3D::PARAM_RANGE, 2.5f);
		light->set_position(Vector3(0, 0.8f, 0));
		root->add_child(light);
		gifts_.push_back({ root, item, pos, kind, rng.range(0.0f, 6.0f) });
	}
}

void ZamaGame::step_gifts(float delta) {
	if (gifts_.empty() || !player_) return;
	Vector3 feet = player_->get_global_position();
	for (Gift &g : gifts_) {
		if (!g.node) continue;
		g.age += delta;
		g.item->rotate_y(delta * 0.9f);
		g.item->set_position(Vector3(0, 0.06f + std::sin(g.age * 2.2f) * 0.04f, 0));
		if (player_->is_dead() || flat_dist(g.pos, feet) > 1.4f || std::abs(g.pos.y - feet.y) > 1.6f) continue;
		Player *p = player_;
		switch (g.kind) {
			case GIFT_FIRST_AID: p->heal_full(); break;
			case GIFT_MEDKITS: p->add_medkits(2); break;
			case GIFT_AMMO: p->refill_ammo(); break;
			case GIFT_ARMOR: p->fill_armor(); break;
			case GIFT_DAMAGE: p->boost(Player::BOOST_DAMAGE, 60.0f); break;
			case GIFT_SPEED: p->boost(Player::BOOST_SPEED, 60.0f); break;
			case GIFT_SKIN: p->boost(Player::BOOST_SKIN, 45.0f); break;
			case GIFT_TRAPS: p->boost(Player::BOOST_TRAPS, 90.0f); break;
			default: break;
		}
		sound().pickup(true);
		show_message(vformat(U("GIFT: %s · %s"), GIFTS[g.kind].name, GIFTS[g.kind].effect), 3.5f);
		g.node->queue_free();
		g.node = nullptr;
	}
}

} // namespace zama
