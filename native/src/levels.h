// The campaign: seven worlds, each with its own land, weather, enemies and mission.
// A level is a table entry: the same generator (world.cpp), AI and systems build
// every world from it, so a new level is data, not code.
#pragma once

#include <godot_cpp/variant/color.hpp>

#include <cstdint>

namespace zama {

constexpr int LEVEL_COUNT = 7;

// What the player must do to finish a level.
enum class Objective {
	Eliminate,      // every robot, soldier and tank
	DestroyTanks,   // the armoured column
	Assassinate,    // marked commanders (gold-crested elites)
	Sabotage,       // blow up enemy installations (fuel tanks, radar masts)
	Extract,        // take the intel case, then reach the extraction flare
	Survive,        // hold out while reinforcements hunt you, then extract
	Boss,           // bring down the Warlord, a giant command mech
};

// The third star's extra challenge.
enum class Bonus { Accuracy, Headshots, NoCivilians, VehicleKills, MeleeKills, LongShot, LowDamage };

enum class Weather { None, Dust, Snow, Rain, Leaves, Ash, Fireflies };

struct WorldStyle {
	// Terrain shape.
	float hill_height = 16.0f;    // main noise amplitude (m)
	float hill_freq = 0.0042f;    // main noise frequency
	float detail_height = 0.8f;
	float ridge = 0.0f;           // 0 rolling hills .. 1 sharp ridges and canyons
	float lake_radius = 38.0f;    // 0: no lake
	int extra_lakes = 0;          // more ponds (marsh)
	bool lava = false;            // the lake glows: molten rock
	// Ground: a tint per layer and how much of each extra cover.
	godot::Color grass_tint = godot::Color(0.68f, 0.9f, 0.5f);
	godot::Color rock_tint = godot::Color(1, 1, 1);
	godot::Color dirt_tint = godot::Color(1, 1, 1);
	godot::Color sand_tint = godot::Color(1, 1, 1);
	float snow = 0.0f;            // 0..1 snow on flat ground
	float sand_cover = 0.0f;      // desert: sand takes over the grass
	float rock_cover = 0.0f;      // wasteland: bare rock everywhere
	float dirt_cover = 0.0f;      // mud and bare earth (marsh)
	// Vegetation.
	float tree_density = 1.0f;
	float fir_share = -1.0f;      // -1: firs on high ground; else this share of firs
	godot::Color fir_tint = godot::Color(0.85f, 0.95f, 0.85f);
	godot::Color leaf_tint = godot::Color(0.95f, 1.0f, 0.9f);
	godot::Color bark_tint = godot::Color(1, 1, 1);
	float grass = 1.0f;           // multiplier on the preset's grass
	godot::Color grass_root = godot::Color(0.10f, 0.16f, 0.05f);
	godot::Color grass_tip = godot::Color(0.48f, 0.58f, 0.24f);
	float rocks = 1.0f;
	// Settlement.
	int houses = 10;
	bool town = false;            // houses on a street grid (city) instead of a ring
	godot::Color wall_tint = godot::Color(1.0f, 0.96f, 0.9f);
	godot::Color roof_tint = godot::Color(1, 1, 1);
	bool lit_windows = false;     // windows glow (night)
	// Sky, sun and air.
	bool hdr_sky = false;         // the photo sky (Green Valley) or a procedural one
	godot::Color sky_top = godot::Color(0.25f, 0.45f, 0.8f);
	godot::Color sky_horizon = godot::Color(0.7f, 0.78f, 0.88f);
	godot::Color ground_color = godot::Color(0.3f, 0.28f, 0.25f);
	float sky_energy = 1.0f;
	float sun_elevation = 48.0f;  // degrees
	float sun_azimuth = 35.0f;    // degrees from the start view (north), towards the right
	godot::Color sun_color = godot::Color(1.0f, 0.95f, 0.86f);
	float sun_energy = 1.6f;
	godot::Color fog_color = godot::Color(0.68f, 0.76f, 0.86f);
	float fog = 1.0f;             // multiplier on fog density
	float ambient = 1.0f;
	float exposure = 1.0f;
	float saturation = 1.08f;
	float contrast = 1.04f;
	Weather weather = Weather::None;
	float volumetric = 0.0f;      // Ultra only: volumetric fog density
};

struct LevelDef {
	const char *name;
	const char *region;           // a short subtitle
	const char *briefing;
	WorldStyle style;
	Objective objective;
	int objective_count;          // commanders, installations, or seconds to survive
	float enemies;                // multiplier on the preset's enemy count
	float soldier_share;          // of the enemies, how many are human soldiers (0..1)
	int tanks;
	float civilians;              // multiplier
	int traps;
	int jeeps, bikes, trucks;     // vehicles placed in the world
	float par_seconds;            // finish faster for the second star
	Bonus bonus;
	float bonus_value;
	uint64_t seed;
	int unlock_rank;              // rank needed to deploy (besides finishing the one before)
};

class Levels {
public:
	static const LevelDef &get(int index);
	static int count() { return LEVEL_COUNT; }
	// The level being played or shown (set before the world is built).
	static int current_index();
	static void set_current(int index);
	static const LevelDef &current() { return get(current_index()); }
	static const WorldStyle &style() { return current().style; }
	static const char *objective_name(Objective o);
	static godot::String bonus_text(const LevelDef &l);
};

} // namespace zama
