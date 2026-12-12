#include "quality.h"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

// Indexed by QualityLevel's number.
static const QualityPreset PRESETS[QUALITY_COUNT] = {
	// level               name      tier scale  shadows dist   atlas view   trees  dens  msaa robots civ rays grass dens  detail ssao  splits glow  ssil   vol    weather near
	{ QualityLevel::Low,    "Low",    1,   0.7f,  false,  0.f,   0,    280.f, 130.f, 0.5f,  0,  30,   16,  8,  0.f,  0.0f, false, false, 2,    true, false, false, 0.5f, 32.f },
	{ QualityLevel::Medium, "Medium", 2,   0.85f, true,   50.f,  2048, 420.f, 200.f, 0.8f,  2,  50,   24,  16, 32.f, 1.2f, true,  false, 2,    true, false, false, 0.8f, 50.f },
	{ QualityLevel::High,   "High",   3,   1.0f,  true,   110.f, 4096, 600.f, 300.f, 1.0f,  2,  70,   32,  32, 55.f, 2.6f, true,  true,  4,    true, false, false, 1.0f, 70.f },
	{ QualityLevel::Potato, "Potato", 0,   0.6f,  false,  0.f,   0,    220.f, 110.f, 0.35f, 0,  22,   8,   6,  0.f,  0.0f, false, false, 2,    false, false, false, 0.25f, 22.f },
	{ QualityLevel::Ultra,  "Ultra",  4,   1.0f,  true,   160.f, 8192, 720.f, 380.f, 1.0f,  4,  80,   36,  40, 75.f, 3.2f, true,  true,  4,    true, true,  true,  1.3f, 95.f },
};

static const char *SETTINGS_PATH = "user://settings.cfg";

const QualityPreset &Quality::preset(QualityLevel level) {
	return PRESETS[std::clamp(int(level), 0, QUALITY_COUNT - 1)];
}

QualityLevel Quality::from_tier(int tier) {
	for (const QualityPreset &p : PRESETS)
		if (p.tier == std::clamp(tier, 0, QUALITY_COUNT - 1)) return p.level;
	return QualityLevel::Medium;
}

QualityLevel Quality::next(QualityLevel level) {
	return from_tier((preset(level).tier + 1) % QUALITY_COUNT);
}

QualityLevel Quality::lighter(QualityLevel level) {
	return from_tier(std::max(0, preset(level).tier - 1));
}

bool Quality::parse(const String &name, QualityLevel *out) {
	String n = name.to_lower();
	for (const QualityPreset &p : PRESETS) {
		if (n == String(p.name).to_lower()) {
			*out = p.level;
			return true;
		}
	}
	return false;
}

void Quality::save(QualityLevel level) {
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	cfg->load(SETTINGS_PATH); // keep other keys if the file exists
	cfg->set_value("graphics", "quality", int(level));
	cfg->save(SETTINGS_PATH);
}

bool Quality::compat_renderer() {
	return RenderingServer::get_singleton()->get_current_rendering_method() == "gl_compatibility";
}

bool Quality::software_renderer() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs->get_video_adapter_type() == RenderingDevice::DEVICE_TYPE_CPU) return true;
	String gpu = rs->get_video_adapter_name().to_lower() + " " + rs->get_video_adapter_vendor().to_lower();
	const char *soft[] = { "llvmpipe", "softpipe", "swiftshader", "lavapipe", "microsoft basic render", "gdi generic", "warp",
		"software rasterizer", "mesa offscreen" };
	for (const char *s : soft)
		if (gpu.contains(s)) return true;
	return false;
}

bool Quality::switch_to_compat_if_software() {
	if (compat_renderer() || !software_renderer()) return false;
	OS *os = OS::get_singleton();
	PackedStringArray user = os->get_cmdline_user_args();
	if (user.has("--no-renderer-switch") || user.has("--renderer-restarted")) return false;
	UtilityFunctions::print("Software graphics on Forward+ (", RenderingServer::get_singleton()->get_video_adapter_name(),
			"): restarting with the compatibility renderer");
	// An exported game reads override.cfg beside the executable at start-up, so the
	// next launches go straight to the light renderer.
	if (!os->has_feature("editor")) {
		String path = os->get_executable_path().get_base_dir().path_join("override.cfg");
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_line("[rendering]");
			f->store_line("renderer/rendering_method=\"gl_compatibility\"");
			f->store_line("renderer/rendering_method.mobile=\"gl_compatibility\"");
		}
	}
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	cfg->load(SETTINGS_PATH);
	cfg->set_value("graphics", "quality", int(QualityLevel::Potato));
	cfg->save(SETTINGS_PATH);
	PackedStringArray args = os->get_cmdline_args();
	PackedStringArray restart;
	restart.push_back("--rendering-method");
	restart.push_back("gl_compatibility");
	bool user_part = false;
	for (int i = 0; i < args.size(); i++) {
		if (args[i] == "--rendering-method" || args[i] == "--rendering-driver") { i++; continue; }
		if (args[i] == "--") user_part = true;
		restart.push_back(args[i]);
	}
	if (!user_part) restart.push_back("--");
	restart.push_back("--renderer-restarted");
	os->set_restart_on_exit(true, restart);
	return true;
}

QualityLevel Quality::load_or_detect(String *reason) {
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	const bool soft = software_renderer();
	if (cfg->load(SETTINGS_PATH) == OK && cfg->has_section_key("graphics", "quality")) {
		int v = int(cfg->get_value("graphics", "quality"));
		if (v >= 0 && v < QUALITY_COUNT) {
			if (reason) *reason = "saved setting";
			return QualityLevel(v);
		}
	}

	// First run: guess from the device. Without a graphics card, Potato. Phones start
	// Low unless the GPU is a known fast one; desktops start High unless the GPU is
	// integrated (or the old OpenGL renderer had to be used).
	RenderingServer *rs = RenderingServer::get_singleton();
	String gpu = rs->get_video_adapter_name().to_lower();
	bool mobile = OS::get_singleton()->has_feature("mobile");
	QualityLevel level;
	if (soft) {
		level = QualityLevel::Potato;
	} else if (mobile) {
		bool fast = gpu.contains("adreno (tm) 7") || gpu.contains("adreno (tm) 8") || gpu.contains("mali-g7") ||
				gpu.contains("immortalis") || gpu.contains("apple");
		level = fast ? QualityLevel::Medium : QualityLevel::Low;
	} else if (compat_renderer()) {
		level = QualityLevel::Low;
	} else {
		bool integrated = rs->get_video_adapter_type() == RenderingDevice::DEVICE_TYPE_INTEGRATED_GPU ||
				gpu.contains("intel") || gpu.contains("uhd");
		level = integrated ? QualityLevel::Medium : QualityLevel::High;
	}
	if (reason) *reason = String("detected from GPU \"") + rs->get_video_adapter_name() + "\"" + (soft ? " (software rendering)" : "");
	save(level);
	return level;
}

} // namespace zama
