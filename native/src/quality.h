// Quality presets. Picked automatically on first run, saved to user://settings.cfg,
// and cycled in game with F2. Everything that costs GPU or CPU time is driven from here.
#pragma once

#include <godot_cpp/variant/string.hpp>

namespace zama {

enum class QualityLevel { Low = 0, Medium = 1, High = 2 };

struct QualityPreset {
	QualityLevel level;
	const char *name;
	float render_scale;       // 3D resolution scale (upscaled with FSR 1)
	bool shadows;             // sun shadows on/off
	float shadow_distance;    // metres
	int shadow_atlas;         // shadow map size
	float view_distance;      // camera far plane and fog end
	float tree_distance;      // trees disappear beyond this
	float tree_density;       // 0..1 multiplier on the number of trees
	int msaa;                 // 0, 2 or 4
	int robots;               // enemies spawned in the world
	int civilians;
	int ai_rays_per_frame;    // line-of-sight raycast budget
	float grass_distance;     // 0 = no grass
	float grass_density;      // clumps per square metre
	bool terrain_detail;      // two-scale textures + normal maps on the ground
	bool ssao;                // ambient occlusion (desktop Forward+ renderer only)
	int shadow_splits;        // 2 or 4 cascades
};

class Quality {
public:
	static const QualityPreset &preset(QualityLevel level);
	// Load the saved level, or detect one from the device on first run.
	static QualityLevel load_or_detect(godot::String *reason);
	static void save(QualityLevel level);
	static QualityLevel next(QualityLevel level);
};

} // namespace zama
