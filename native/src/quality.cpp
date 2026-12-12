#include "quality.h"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rendering_device.hpp>
#include <godot_cpp/classes/rendering_server.hpp>

using namespace godot;

namespace zama {

static const QualityPreset PRESETS[3] = {
	// level               name      scale  shadows dist  atlas view   trees  dens  msaa robots civ rays grass dens  detail ssao splits
	{ QualityLevel::Low,    "Low",    0.7f,  false,  0.f,   0,    280.f, 130.f, 0.5f,  0,  30,   16,  8,  0.f,  0.0f, false, false, 2 },
	{ QualityLevel::Medium, "Medium", 0.85f, true,   50.f,  2048, 420.f, 200.f, 0.8f,  2,  50,   24,  16, 32.f, 1.2f, true,  false, 2 },
	{ QualityLevel::High,   "High",   1.0f,  true,   110.f, 4096, 600.f, 300.f, 1.0f,  2,  70,   32,  32, 55.f, 2.6f, true,  true,  4 },
};

static const char *SETTINGS_PATH = "user://settings.cfg";

const QualityPreset &Quality::preset(QualityLevel level) {
	return PRESETS[int(level)];
}

QualityLevel Quality::next(QualityLevel level) {
	return QualityLevel((int(level) + 1) % 3);
}

void Quality::save(QualityLevel level) {
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	cfg->load(SETTINGS_PATH); // keep other keys if the file exists
	cfg->set_value("graphics", "quality", int(level));
	cfg->save(SETTINGS_PATH);
}

QualityLevel Quality::load_or_detect(String *reason) {
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	if (cfg->load(SETTINGS_PATH) == OK && cfg->has_section_key("graphics", "quality")) {
		int v = int(cfg->get_value("graphics", "quality"));
		if (v >= 0 && v <= 2) {
			if (reason) *reason = "saved setting";
			return QualityLevel(v);
		}
	}

	// First run: guess from the device. Phones start Low unless the GPU is a known fast one;
	// desktops start High unless the GPU is integrated.
	RenderingServer *rs = RenderingServer::get_singleton();
	String gpu = rs->get_video_adapter_name().to_lower();
	bool mobile = OS::get_singleton()->has_feature("mobile");
	QualityLevel level;
	if (mobile) {
		bool fast = gpu.contains("adreno (tm) 7") || gpu.contains("adreno (tm) 8") || gpu.contains("mali-g7") ||
				gpu.contains("immortalis") || gpu.contains("apple");
		level = fast ? QualityLevel::Medium : QualityLevel::Low;
	} else {
		bool integrated = rs->get_video_adapter_type() == RenderingDevice::DEVICE_TYPE_INTEGRATED_GPU ||
				gpu.contains("intel") || gpu.contains("uhd");
		level = integrated ? QualityLevel::Medium : QualityLevel::High;
	}
	if (reason) *reason = String("detected from GPU \"") + rs->get_video_adapter_name() + "\"";
	save(level);
	return level;
}

} // namespace zama
