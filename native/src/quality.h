// Quality presets. Picked automatically on first run, saved to user://settings.cfg,
// and cycled in game with F2. Everything that costs GPU or CPU time is driven from here.
//
// Potato is for computers without a graphics card (software rendering such as
// Mesa llvmpipe, SwiftShader, Microsoft Basic Render / WARP): everything is drawn
// by the processor there, so it draws fewer, cheaper pixels and far fewer objects.
#pragma once

#include <godot_cpp/variant/string.hpp>

namespace zama {

// Stored as numbers in settings.cfg; the first three keep their old values.
enum class QualityLevel { Low = 0, Medium = 1, High = 2, Potato = 3, Ultra = 4 };
constexpr int QUALITY_COUNT = 5;

struct QualityPreset {
	QualityLevel level;
	const char *name;
	int tier;                 // 0 Potato, 1 Low, 2 Medium, 3 High, 4 Ultra (for comparisons)
	float render_scale;       // 3D resolution scale (upscaled with FSR 1 where available)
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
	bool glow;                // bloom on bright highlights
	bool ssil;                // screen-space indirect light (Forward+ only)
	bool volumetric_fog;      // light shafts in fog (Forward+ only)
	float weather;            // multiplier on rain / snow / dust particles (0 = none)
	float near_trees;         // radius of detailed trees around the player
	int soldiers = -1;        // set per mission; -1 = from robots
};

class Quality {
public:
	static const QualityPreset &preset(QualityLevel level);
	// Load the saved level, or detect one from the device on first run.
	static QualityLevel load_or_detect(godot::String *reason);
	static void save(QualityLevel level);
	// F2 order: Potato, Low, Medium, High, Ultra, then round again.
	static QualityLevel next(QualityLevel level);
	// One step lighter (Potato stays Potato).
	static QualityLevel lighter(QualityLevel level);
	static QualityLevel from_tier(int tier);
	static bool parse(const godot::String &name, QualityLevel *out);
	// True when the graphics are drawn by the processor (no usable GPU).
	static bool software_renderer();
	// Forward+ on a software Vulkan driver is far slower than the OpenGL
	// compatibility renderer: switch once, remember it, and restart. Returns true
	// if the game is restarting.
	static bool switch_to_compat_if_software();
	static bool compat_renderer();
};

} // namespace zama
