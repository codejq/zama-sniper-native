#include "game.h"
#include "audio.h"
#include "winkeys.h"

#include "actors.h"
#include "hud.h"
#include "loading.h"
#include "levels.h"
#include "menu.h"
#include "player.h"
#include "progress.h"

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
			QualityLevel ql;
			if (Quality::parse(v, &ql)) forced_quality_ = int(ql);
		} else if (a.begins_with("--max-fps=")) {
			Engine::get_singleton()->set_max_fps(v.to_int());   // pretend to be a slow machine
		} else if (a == "--no-auto") {
			auto_quality_ = false;
		} else if (a.begins_with("--seed=")) {
			seed_ = uint64_t(v.to_int());
			seed_set_ = true;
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
		} else if (a.begins_with("--win-at=")) {
			win_at_ = v.to_float();   // debug: win the mission at this time (tests the results screen)
		} else if (a.begins_with("--grenade-at=")) {
			grenade_at_ = v.to_float();   // debug: throw a grenade at this time
		} else if (a.begins_with("--melee-at=")) {
			melee_at_ = v.to_float();   // debug: knife attack at this time
		} else if (a.begins_with("--fire-at=")) {
			fire_at_ = v.to_float();
		} else if (a.begins_with("--level=")) {
			cli_level_ = std::clamp(int(v.to_int()) - 1, 0, LEVEL_COUNT - 1);
		} else if (a == "--menu") {
			cli_menu_ = true;
		} else if (a.begins_with("--menu-page=")) {
			cli_menu_ = true;   // debug / screenshots: open the menu on page N (0-4)
			cli_menu_page_ = std::clamp(int(v.to_int()), 0, 4);
		} else if (a == "--at-vehicle") {
			at_vehicle_ = true;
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
	// Close combat: knife (F, mouse back button, right stick click) and grenade
	// (G, mouse forward button, left bumper).
	key("melee", KEY_F); mouse("melee", MOUSE_BUTTON_XBUTTON1); pad("melee", JOY_BUTTON_RIGHT_STICK);
	key("grenade", KEY_G); mouse("grenade", MOUSE_BUTTON_XBUTTON2); pad("grenade", JOY_BUTTON_LEFT_SHOULDER);
	key("missile", KEY_X); pad("missile", JOY_BUTTON_PADDLE1);
	key("menu", KEY_M);
	key("medkit", KEY_H); pad("medkit", JOY_BUTTON_DPAD_LEFT);
	key("auto_aim", KEY_T);
	key("next_target", KEY_TAB); mouse("next_target", MOUSE_BUTTON_MIDDLE);
	key("view", KEY_V); pad("view", JOY_BUTTON_MISC1);
	key("interact", KEY_ENTER); key("interact", KEY_KP_ENTER); key("interact", KEY_E); pad("interact", JOY_BUTTON_DPAD_RIGHT);
	// Body.
	key("sprint", KEY_SHIFT); pad("sprint", JOY_BUTTON_LEFT_STICK);   // also holds breath while scoped
	action("hold_breath");   // the left stick click (sprint) holds breath while scoped
	key("jump", KEY_SPACE); pad("jump", JOY_BUTTON_A);
	key("crouch", KEY_C); pad("crouch", JOY_BUTTON_B);
	key("prone", KEY_Z); pad("prone", JOY_BUTTON_BACK);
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
		env_->set_glow_enabled(q_->glow && s < 6);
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
	if (auto_slow_ >= 4.0f && q_->tier > 0 && forced_quality_ < 0 && run_time_ < 60.0f) {
		Quality::save(Quality::lighter(level_));
		UtilityFunctions::print("Auto quality: too slow on ", q_->name, ", switching to a lighter preset");
		restart();
	}
}

void ZamaGame::setup_environment() {
	const WorldStyle &st = Levels::style();
	// Sky: Green Valley uses a CC0 HDR photo of a partly cloudy sky (Poly Haven),
	// which also lights the scene. Every other world has its own procedural sky,
	// coloured for its land and time of day.
	Ref<Sky> sky;
	sky.instantiate();
	Ref<Texture2D> hdr;
	if (st.hdr_sky) hdr = ResourceLoader::get_singleton()->load("res://assets/sky/sky.hdr");
	const bool photo = hdr.is_valid();
	const float sky_turn = 1.5708f;
	Vector3 to_sun;
	if (photo) {
		Ref<PanoramaSkyMaterial> pano;
		pano.instantiate();
		pano->set_panorama(hdr);
		pano->set_energy_multiplier(st.sky_energy);
		sky->set_material(pano);
		// The sun's direction in the HDR image (its brightest pixel, measured once
		// offline). The sky is turned so the sun lights the valley from behind the
		// player's right shoulder at the start.
		const Vector3 sun_in_image(0.3767f, 0.7420f, -0.5546f);
		to_sun = Basis(Vector3(0, 1, 0), sky_turn).inverse().xform(sun_in_image).normalized();
	} else {
		if (st.hdr_sky) UtilityFunctions::push_warning("assets/sky/sky.hdr missing: run tools/fetch_assets.py");
		Ref<ProceduralSkyMaterial> sky_mat;
		sky_mat.instantiate();
		sky_mat->set_sky_top_color(st.sky_top);
		sky_mat->set_sky_horizon_color(st.sky_horizon);
		sky_mat->set_ground_horizon_color(st.sky_horizon.lerp(st.ground_color, 0.4f));
		sky_mat->set_ground_bottom_color(st.ground_color);
		sky_mat->set_sky_curve(0.12f);
		sky_mat->set_energy_multiplier(st.sky_energy);
		sky_mat->set_sun_angle_max(st.sun_elevation < 12.0f ? 40.0f : 25.0f);
		sky->set_material(sky_mat);
		float el = Math::deg_to_rad(st.sun_elevation), az = Math::deg_to_rad(st.sun_azimuth);
		// The start view looks along -Z; azimuth turns to the right.
		to_sun = Vector3(std::sin(az) * std::cos(el), std::sin(el), -std::cos(az) * std::cos(el)).normalized();
	}
	sky->set_radiance_size(q_->tier <= 1 ? Sky::RADIANCE_SIZE_32 : Sky::RADIANCE_SIZE_128);
	sky->set_process_mode(Sky::PROCESS_MODE_QUALITY);

	Ref<Environment> env;
	env.instantiate();
	env->set_background(Environment::BG_SKY);
	env->set_sky(sky);
	if (photo) env->set_sky_rotation(Vector3(0, sky_turn, 0));
	env->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
	env->set_ambient_light_sky_contribution(1.0f);
	env->set_ambient_light_energy(st.ambient);
	env->set_reflection_source(Environment::REFLECTION_SOURCE_SKY);
	env->set_tonemapper(Environment::TONE_MAPPER_AGX);
	env->set_tonemap_exposure(st.exposure);
	env->set_tonemap_white(6.0f);
	// Exponential fog that takes its colour from the sky (aerial perspective):
	// distant hills fade into haze instead of popping at the far plane.
	env->set_fog_enabled(true);
	env->set_fog_mode(Environment::FOG_MODE_EXPONENTIAL);
	env->set_fog_light_color(st.fog_color);
	env->set_fog_density(st.fog / q_->view_distance);
	env->set_fog_aerial_perspective(photo ? 0.5f : 0.3f);
	env->set_fog_sky_affect(photo ? 0.0f : 0.25f);
	env->set_fog_sun_scatter(0.15f);
	// Glow on bright highlights (sun glints on water, muzzle flash, lava).
	env->set_glow_enabled(q_->glow);
	env->set_glow_intensity(st.lava ? 0.9f : 0.6f);
	env->set_glow_bloom(0.05f);
	env->set_glow_hdr_bleed_threshold(1.2f);
	// Screen-space ambient occlusion and indirect light (Forward+ only; the
	// compatibility renderer ignores them).
	env->set_ssao_enabled(q_->ssao);
	env->set_ssao_radius(1.2f);
	env->set_ssao_intensity(1.6f);
	env->set_ssil_enabled(q_->ssil);
	if (q_->volumetric_fog && st.volumetric > 0.0f) {
		env->set_volumetric_fog_enabled(true);
		env->set_volumetric_fog_density(st.volumetric);
		env->set_volumetric_fog_albedo(st.fog_color);
		env->set_volumetric_fog_length(160.0f);
	}
	env->set_adjustment_enabled(true);
	env->set_adjustment_saturation(st.saturation);
	env->set_adjustment_contrast(st.contrast);

	env_ = env.ptr();
	WorldEnvironment *we = memnew(WorldEnvironment);
	we->set_name("Environment");
	we->set_environment(env);
	add_child(we);

	sun_ = memnew(DirectionalLight3D);
	sun_->set_name("Sun");
	add_child(sun_);
	sun_->look_at_from_position(Vector3(), -to_sun, std::abs(to_sun.y) > 0.98f ? Vector3(0, 0, 1) : Vector3(0, 1, 0));
	sun_->set_param(Light3D::PARAM_ENERGY, st.sun_energy);
	sun_->set_color(st.sun_color);
	// The photo already shows the sun; a procedural sky draws its own disc.
	sun_->set_sky_mode(photo ? DirectionalLight3D::SKY_MODE_LIGHT_ONLY : DirectionalLight3D::SKY_MODE_LIGHT_AND_SKY);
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
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a.begins_with("--sound-test=")) {
			sound().render_test(a.get_slice("=", 1));
			get_tree()->quit();
			return;
		}
	}
	setup_input();
	// No usable graphics card and Forward+ on a software Vulkan driver: switch to
	// the OpenGL compatibility renderer (much faster on the processor) and restart.
	if (Quality::switch_to_compat_if_software()) {
		get_tree()->quit();   // the engine starts the game again with the new renderer
		return;
	}

	level_ = forced_quality_ >= 0 ? QualityLevel(forced_quality_) : Quality::load_or_detect(&quality_reason_);
	if (forced_quality_ >= 0) quality_reason_ = "command line";
	q_ = &Quality::preset(level_);

	// Menu or mission? The command line decides once, at launch; after that the
	// session (set by the menu, Restart and Quit) does.
	static bool cli_consumed = false;
	if (!cli_consumed) {
		cli_consumed = true;
		bool play = cli_level_ >= 0 || !shot_path_.is_empty() || bench_seconds_ > 0 || spawn_village_ || spawn_robot_ ||
				spawn_civilian_ || spawn_tank_ || at_vehicle_ || !vm_cam_.is_empty() || give_carbine_;
		Session::from_cli = play && !cli_menu_;
		Session::mode = Session::from_cli ? Session::Mode::Play : Session::Mode::Menu;
		Session::level = std::max(0, cli_level_);
		if (cli_menu_page_ >= 0) Session::menu_page = cli_menu_page_;
	} else {
		// After a reload only the screenshot / benchmark switches still apply.
		at_vehicle_ = at_vehicle_ && Session::from_cli;
	}
	if (Session::mode == Session::Mode::Menu) {
		Levels::set_current(Session::has_result ? Session::last_level : Session::level);
		menu_mode_ = true;
		build_menu();
		return;
	}
	level_index_ = std::clamp(Session::level, 0, LEVEL_COUNT - 1);
	Levels::set_current(level_index_);
	const LevelDef &def = Levels::current();
	if (!seed_set_) seed_ = def.seed;
	// The preset's enemy and civilian numbers, scaled for this mission.
	static QualityPreset scaled;
	scaled = *q_;
	// More robots and more soldiers than at first (about 40% more of each).
	int total = std::max(10, int(float(q_->robots) * 1.95f * def.enemies + 0.5f));
	scaled.soldiers = std::min(total - 1, int(float(total) * def.soldier_share + 0.5f) + 1);
	scaled.robots = std::max(def.objective == Objective::Boss ? 1 : 0, total - scaled.soldiers);
	scaled.civilians = int(float(q_->civilians) * def.civilians + 0.5f);
	q_ = &scaled;
	UtilityFunctions::print("Zama Sniper Native: ", def.name, ", quality ", q_->name, " (", quality_reason_, "), seed ", int64_t(seed_));

	// Phones and tablets start with the touch controls; a touchscreen computer shows
	// them on the first touch.
	touch_ui_ = OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->get_cmdline_user_args().has("--touch");
	touch_.active = touch_ui_;

	setup_rendering();
	setup_environment();
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		if (a.begins_with("--auto-step=")) { auto_quality_ = false; apply_auto_step(a.get_slice("=", 1).to_int()); }
	}

	world_ = std::make_unique<World>(seed_, *q_);
	world_->build(this);
	fx_.init(this);
	run_ = RunStats();

	player_ = memnew(Player);
	player_->set_name("Player");
	add_child(player_);
	sound().setup(this);
	{
		// How shots ring in this world: reverb, hill echo, delay of the first echo.
		const float space[LEVEL_COUNT][3] = {
			{ 0.45f, 0.6f, 0.45f },   // Green Valley: open hills
			{ 0.4f, 0.85f, 0.38f },   // Dust Ridge: bare canyon walls
			{ 0.55f, 0.9f, 0.6f },    // Frost Pass: mountains, long echo
			{ 0.35f, 0.3f, 0.5f },    // Marsh Delta: soft, wet, damped
			{ 0.6f, 0.45f, 0.5f },    // Autumn Highlands: forest
			{ 0.4f, 0.7f, 0.42f },    // Ash Wastes: rock
			{ 0.75f, 0.55f, 0.18f },  // Iron Citadel: walls and streets, quick slaps
		};
		const float *sp = space[std::clamp(Levels::current_index(), 0, LEVEL_COUNT - 1)];
		sound().set_space(sp[0], sp[1], sp[2]);
	}
	player_->setup(this, &touch_, q_->view_distance);
	player_->set_global_position(world_->player_start());
	apply_loadout();
	setup_weather();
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
	if (def.tanks > 0) tanks_.spawn(this, *world_, def.tanks, seed_);
	mission_.setup(this, *world_, ai_, tanks_, def, seed_);
	vehicles_.spawn(this, *world_, def, seed_, 0.3f * float(Profile::get().upgrades[UP_VEHICLE]));
	if (at_vehicle_) vehicles_.enter_first(*this, *player_);
	// Birds and drones: more on the stronger presets (each is a handful of small meshes).
	flyers_.spawn(this, *world_, 6 + 2 * std::clamp(q_->tier, 0, 4), seed_);
	{
		// Tests and screenshots: --sky-test lines every bird and drone up ahead;
		// --face-view starts in the view that looks at the sniper's face.
		const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
		if (args.has("--sky-attack")) flyers_.gather(player_->eye_position(), Vector3(-std::sin(player_->yaw()), 0, -std::cos(player_->yaw())), true);
		if (args.has("--sky-shoot")) sky_test_shots_ = 6;
		if (args.has("--drone-aim-test")) drone_aim_test_ = true;   // placed once the player has spawned
		if (args.has("--sky-test")) flyers_.gather(player_->eye_position(), Vector3(-std::sin(player_->yaw()), 0, -std::cos(player_->yaw())));
		if (args.has("--face-view")) player_->debug_face_view();
	}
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
	{
		// Debug: --look-cam=vehicle[:N] or --look-cam=soldier puts a camera beside the
		// mission's vehicle N or the nearest soldier, looking at it (for checking models).
		String look;
		for (const String &a : OS::get_singleton()->get_cmdline_user_args()) if (a.begins_with("--look-cam=")) look = a.get_slice("=", 1);
		Node3D *subject = nullptr;
		Vector3 eye, at;
		if (look.begins_with("vehicle")) {
			int n = look.contains(":") ? int(look.get_slice(":", 1).to_int()) : 0;
			if (n >= 0 && n < int(vehicles_.list().size())) subject = vehicles_.list()[n].body;
			eye = Vector3(4.2f, 2.0f, 4.6f);
			at = Vector3(0, 1.0f, 0);
		} else if (look.begins_with("flyer")) {
			// With --sky-test: flyer N (0 red bird, 1 crow ... 5-9 drones), from the front left.
			int n = look.contains(":") ? int(look.get_slice(":", 1).to_int()) : 0;
			subject = flyers_.node(n);
			float k = flyer_spec(flyers_.kind(n)).span;
			eye = Vector3(-0.9f, 0.55f, -1.2f) * k;
			at = Vector3();
		} else if (look == "soldier") {
			float best = 1e9f;
			for (Robot *r : ai_.robots()) {
				float d = r->get_global_position().distance_to(player_->get_global_position());
				if (r->is_soldier() && d < best) {
					best = d;
					subject = r;
				}
			}
			eye = Vector3(1.3f, 1.65f, 1.9f);
			at = Vector3(0, 1.15f, 0);
		}
		if (subject) {
			Camera3D *cam = memnew(Camera3D);
			subject->add_child(cam);
			cam->set_transform(Transform3D(Basis::looking_at(at - eye, Vector3(0, 1, 0)), eye));
			cam->set_fov(50.0f);
			cam->make_current();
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
	// The performance line is for developers: phones have no F3 to hide it, so it
	// starts off there. --no-perf hides it on a PC too (store screenshots).
	if (OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->get_cmdline_user_args().has("--no-perf")) {
		hud_->show_perf = false;
	}
	// Always there: it shows itself on the first touch (see TouchControls).
	touch_controls_ = memnew(TouchControls);
	touch_controls_->set_name("Touch");
	ui->add_child(touch_controls_);
	touch_controls_->setup(this);
	if (!touch_ui_ && bench_seconds_ <= 0 && shot_path_.is_empty()) {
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
	UtilityFunctions::print(vformat("Mission %d %s: %d robots, %d soldiers, %d tanks, %d vehicles", level_index_ + 1, def.name, robots_total_ - soldiers, soldiers, tanks_.total(), int(vehicles_.list().size())));
	show_message(vformat(U("MISSION %d · %s · %s"), level_index_ + 1, def.name, mission_.short_goal()), 7.0f);
	// The loading screen from the menu stays up over the first frames (shaders are
	// still being compiled then) and fades away.
	if (shot_path_.is_empty() && bench_seconds_ <= 0) {
		CanvasLayer *layer = memnew(CanvasLayer);
		layer->set_layer(100);
		add_child(layer);
		LoadingScreen *fade = memnew(LoadingScreen);
		layer->add_child(fade);
		fade->setup(level_index_, true);
	}
}

void ZamaGame::_physics_process(double delta) {
	if (menu_mode_ || !player_ || paused_) return;
	player_->step(delta);
	vehicles_.step(float(delta), *this, *player_);
	ai_.physics_step(float(delta), *player_, fx_);
	tanks_.step(float(delta), *player_, ai_, *this);
	flyers_.step(float(delta), *this, *player_);
	step_pickups(float(delta));
	step_gifts(float(delta));
	step_traps();
	step_projectiles(float(delta));
	step_combat(float(delta));
	if (grenade_at_ > 0 && run_time_ >= grenade_at_) {
		grenade_at_ = 0;
		Vector3 fwd = -player_->camera()->get_global_transform().basis.get_column(2);
		throw_grenade(player_->eye_position() + fwd * 0.6f, fwd * 16.0f + Vector3(0, 4.0f, 0));
	}
	if (melee_at_ > 0 && run_time_ >= melee_at_) {
		melee_at_ = 0;
		Vector3 fwd = -player_->camera()->get_global_transform().basis.get_column(2);
		fwd.y = 0;
		melee_attack(player_->get_global_position(), fwd.normalized());
	}
	if (win_at_ > 0 && run_time_ >= win_at_) {
		win_at_ = 0;
		shot_skip_career_ = false;
		end_mission(true, "DEBUG WIN");
	}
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

	// Test (--drone-aim-test): auto-aim should turn onto the attacking drone and the
	// shots it lays should bring it down. Logs the target twice a second.
	if (drone_aim_test_ && !drone_aim_placed_ && run_time_ > 0.3f) {
		drone_aim_placed_ = true;
		flyers_.debug_attacker(player_->eye_position(), Vector3(-std::sin(player_->yaw()), 0, -std::cos(player_->yaw())));
	}
	if (drone_aim_test_ && run_time_ > 1.0f && run_time_ < 14.0f) {
		if (run_time_ >= drone_aim_log_) {
			drone_aim_log_ = run_time_ + 0.5f;
			UtilityFunctions::print(vformat("Drone aim test: t %.1f target %d locked %d label '%s' drones down %d", run_time_, int(player_->has_target()), int(player_->on_target()), player_->target_label(), flyers_.drones_down()));
		}
		if (player_->on_target() && run_time_ >= drone_aim_fired_ && run_time_ > 3.0f && flyers_.drones_down() == 0) {
			drone_aim_fired_ = run_time_ + 1.2f;
			player_->debug_fire();
		}
	}

	// Test (--sky-shoot): five rifle shots and a missile at the nearest bird or drone.
	if (sky_test_shots_ == 0 && sky_test_report_ && run_time_ > 11.0f) {
		sky_test_report_ = false;
		UtilityFunctions::print(vformat("Sky test result: score %d, flyers in the air %d, health %d, missiles %d", run_.score, flyers_.alive(), int(player_->health()), player_->missiles()));
	}
	if (sky_test_shots_ > 0 && run_time_ >= 4.0f + float(6 - sky_test_shots_) * 1.0f) {
		sky_test_report_ = true;
		Vector3 at;
		if (flyers_.nearest(player_->eye_position(), at)) {
			// Aim this tick, fire the next (the camera turns in the player's step).
			player_->face(at + Vector3(0, 1.6f - (player_->eye_position().y - player_->get_global_position().y), 0));
			if (!sky_test_aimed_) {
				sky_test_aimed_ = true;
				return;
			}
			if (sky_test_shots_ == 1) player_->debug_missile();
			else player_->debug_fire();
		}
		sky_test_aimed_ = false;
		sky_test_shots_--;
		UtilityFunctions::print(vformat("Sky test: score %d, flyers in the air %d, health %d, missiles %d", run_.score, flyers_.alive(), int(player_->health()), player_->missiles()));
	}

	if (!ended_ && player_->is_dead()) {
		String again = touch_ui_ ? String("Tap to try again.") : String("Press R to try again or M for the menu.");
		end_mission(false, (player_->fell_in_trap() ? String("You fell into a spike trap! ") : String("Mission failed. ")) + again);
	}
}

void ZamaGame::_process(double delta) {
	if (!q_) return;   // quitting to restart on the compatibility renderer
	if (reload_pending_ && loading_ && loading_->shown(3)) {
		loading_ = nullptr;
		get_tree()->reload_current_scene();
		return;
	}
	run_time_ += float(delta);
	if (menu_mode_) {
		// Screenshots of the menu (--menu --shot=...).
		if (!shot_path_.is_empty() && run_time_ > shot_delay_) {
			Ref<Image> img = get_viewport()->get_texture()->get_image();
			if (img.is_valid()) img->save_png(shot_path_);
			UtilityFunctions::print("Screenshot saved to ", shot_path_);
			shot_path_ = "";
			get_tree()->quit();
		}
		return;
	}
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
		show_message(touch_ui_ ? U("KNIFE and GRENADE buttons · DRIVE appears next to a vehicle · gifts are hidden in the houses")
							   : U("F knife · G grenade · E get in a vehicle · gifts are hidden in the houses"), 5.0f);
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
	if (!shot_path_.is_empty() && run_time_ > shot_delay_ && win_at_ <= 0 && !(ended_ && won_ && end_timer_ > 0)) {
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
		show_message(touch_ui_ ? U("PAUSED · tap to resume") : U("PAUSED · click, Esc or Start to resume · M for the menu"), 1e9f);
	} else {
		show_message("", 0.0f);
	}
}

void ZamaGame::_unhandled_input(const Ref<InputEvent> &event) {
	if (menu_mode_ || !q_) return;
	const bool dead = player_ && player_->is_dead();
	if ((paused_ || dead || ended_) && event->is_action_pressed("menu")) {
		quit_to_menu();
		return;
	}
	if (ended_ && won_ && end_timer_ > 0 && (event->is_action_pressed("interact") || event->is_action_pressed("jump"))) {
		end_timer_ = 0.01f;   // skip to the results
		return;
	}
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

// Android's back button (and gesture): pause in a mission, step back in the menu.
void ZamaGame::_notification(int what) {
	if (what != NOTIFICATION_WM_GO_BACK_REQUEST) return;
	if (menu_mode_) {
		if (menu_) menu_->back();
	} else if (q_ && !(player_ && player_->is_dead())) {
		set_paused(!paused_);
	}
}

void ZamaGame::restart() {
	reload_with_loading(level_index_);
}

// The next scene builds on the main thread and holds the screen still for a few
// seconds: put the loading screen up first and reload once it has been drawn.
void ZamaGame::reload_with_loading(int level) {
	if (reload_pending_) return;
	reload_pending_ = true;
	if (!shot_path_.is_empty() || bench_seconds_ > 0) {
		get_tree()->reload_current_scene();
		return;
	}
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(100);
	add_child(layer);
	loading_ = memnew(LoadingScreen);
	layer->add_child(loading_);
	loading_->setup(level, false);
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
	if (!ended_) run_.shots++;
	ai_.on_player_fired(pos, eye, dir);
	tanks_.hear(pos);
}

void ZamaGame::player_hit(Object *collider, const Vector3 &pos, float distance, float body_damage, float head_damage) {
	const KillCause cause = hit_cause_set_ ? hit_cause_ : (player_->weapon() == Weapon::Rifle ? KILL_RIFLE : KILL_GUN);
	if (mission_.hit(collider, pos, body_damage)) {
		// An enemy installation (fuel depot): it takes the round.
		fx_.spark(pos, false);
		sound().impact(1, true);
		run_.hits++;
		hit_marker_ = 0.2f;
		hit_marker_kill_ = false;
		return;
	}
	if (Robot *r = Object::cast_to<Robot>(collider)) {
		run_.hits++;
		float height = pos.y - r->get_global_position().y;
		bool head = r->is_head_height(height);
		fx_.spark(pos, false);
		bool killed = r->take_hit(height, head ? head_damage : body_damage);
		sound().impact(head ? 2 : 1, !r->is_soldier());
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
			on_kill(r, cause, head, distance);
		} else {
			hit_marker_ = 0.2f;
			hit_marker_kill_ = false;
		}
	} else if (Tank *t = tanks_.find(collider)) {
		// Rifle and DMR rounds take a quarter of a tank's armour, carbine rounds much
		// less, SMG rounds and shotgun pellets hardly any.
		fx_.spark(pos, false);
		run_.hits++;
		float armour = body_damage >= 60.0f ? 100.0f : (body_damage >= 30.0f ? 25.0f : 5.0f);
		sound().armour_hit(pos);
		if (tanks_.damage(*t, armour, player_->get_global_position())) {
			show_message(vformat(U("TANK DESTROYED · %d m · %d tanks left"), int(distance), tanks_.alive()), 2.5f);
			on_tank_kill(cause, distance);
		} else {
			show_message(vformat("Tank hit: %d%% armour left", int(std::max(0.0f, t->health) / 4.0f)), 1.5f);
		}
	} else if (Civilian *c = Object::cast_to<Civilian>(collider)) {
		fx_.spark(pos, true);
		sound().impact(1);
		c->kill();
		on_civilian_hit(c, c->is_dog() ? U("You shot a family's dog!") : (c->is_child() ? U("You shot a child!") : U("You shot a civilian!")));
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

namespace zama {

void ZamaGame::build_menu() {
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	CanvasLayer *ui = memnew(CanvasLayer);
	ui->set_name("UI");
	add_child(ui);
	menu_ = memnew(Menu);
	menu_->set_name("Menu");
	ui->add_child(menu_);
	int page = Session::menu_page;
	Session::menu_page = 0;
	if (page == Menu::RESULTS && !Session::has_result) page = Menu::MAIN;
	menu_->setup(this, page);
}

void ZamaGame::start_level(int index) {
	Session::mode = Session::Mode::Play;
	Session::level = std::clamp(index, 0, LEVEL_COUNT - 1);
	Session::from_cli = false;
	get_tree()->reload_current_scene();
}

void ZamaGame::quit_to_menu() {
	if (!ended_ && player_ && shot_path_.is_empty() && bench_seconds_ <= 0) {
		// Leaving early counts as a failed attempt (kills still count for daily orders).
		end_mission(false, "");
	}
	Session::mode = Session::Mode::Menu;
	Session::menu_page = Session::has_result && Session::last_level == level_index_ ? Menu::RESULTS : Menu::MAIN;
	paused_ = false;
	sound().set_muted(false);
	reload_with_loading(-1);
}

} // namespace zama
