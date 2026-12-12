#include "levels.h"

#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <godot_cpp/variant/string.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

namespace {

LevelDef make_levels(int i) {
	LevelDef l{};
	WorldStyle s;   // defaults: Green Valley
	switch (i) {
		default:
		case 0: {
			l.name = "Green Valley";
			l.region = "Operation Daybreak";
			l.briefing = "Robots have taken the valley village. Clear every robot, soldier and tank. A jeep waits by the start road.";
			s.hdr_sky = true;
			l.objective = Objective::Eliminate;
			l.objective_count = 0;
			l.enemies = 0.6f; l.soldier_share = 0.35f; l.tanks = 2; l.civilians = 1.0f; l.traps = 20;
			l.jeeps = 1; l.bikes = 0; l.trucks = 0;
			l.par_seconds = 540; l.bonus = Bonus::NoCivilians; l.bonus_value = 0;
			l.seed = 1; l.unlock_rank = 1;
			break;
		}
		case 1: {
			l.name = "Dust Ridge";
			l.region = "Operation Sandstorm";
			l.briefing = "An armoured column is crossing the desert ridge. Destroy every tank before it reaches the pass. Rifle rounds barely scratch armour: use grenades, the DMR or the jeep's machine gun.";
			s.hill_height = 24.0f; s.hill_freq = 0.0036f; s.ridge = 0.65f; s.lake_radius = 22.0f;
			s.grass_tint = Color(0.95f, 0.82f, 0.55f); s.rock_tint = Color(1.1f, 0.88f, 0.68f);
			s.dirt_tint = Color(1.15f, 0.92f, 0.7f); s.sand_tint = Color(1.15f, 0.98f, 0.78f);
			s.sand_cover = 0.85f;
			s.tree_density = 0.12f; s.fir_share = 0.0f;
			s.leaf_tint = Color(0.9f, 0.95f, 0.55f); s.bark_tint = Color(0.95f, 0.8f, 0.6f);
			s.grass = 0.25f; s.grass_root = Color(0.32f, 0.26f, 0.12f); s.grass_tip = Color(0.78f, 0.68f, 0.38f);
			s.rocks = 2.2f;
			s.houses = 8; s.wall_tint = Color(1.0f, 0.82f, 0.6f); s.roof_tint = Color(0.85f, 0.7f, 0.55f);
			s.sky_top = Color(0.28f, 0.48f, 0.78f); s.sky_horizon = Color(0.92f, 0.82f, 0.66f);
			s.ground_color = Color(0.55f, 0.42f, 0.3f);
			s.sun_elevation = 58.0f; s.sun_azimuth = 50.0f; s.sun_color = Color(1.0f, 0.92f, 0.78f); s.sun_energy = 2.0f;
			s.fog_color = Color(0.9f, 0.78f, 0.6f); s.fog = 1.4f; s.exposure = 1.0f; s.saturation = 1.0f; s.contrast = 1.06f;
			s.weather = Weather::Dust;
			l.objective = Objective::DestroyTanks;
			l.objective_count = 0;
			l.enemies = 0.45f; l.soldier_share = 0.6f; l.tanks = 6; l.civilians = 0.5f; l.traps = 14;
			l.jeeps = 2; l.bikes = 1; l.trucks = 0;
			l.par_seconds = 480; l.bonus = Bonus::VehicleKills; l.bonus_value = 3;
			l.seed = 211; l.unlock_rank = 2;
			break;
		}
		case 2: {
			l.name = "Frost Pass";
			l.region = "Operation White Fang";
			l.briefing = "Three enemy commanders are meeting in the mountain hamlet. They wear gold crests. Take all three down; the rest is optional.";
			s.hill_height = 30.0f; s.hill_freq = 0.0048f; s.ridge = 0.45f; s.lake_radius = 30.0f;
			s.grass_tint = Color(0.62f, 0.72f, 0.6f); s.rock_tint = Color(0.82f, 0.86f, 0.95f);
			s.dirt_tint = Color(0.8f, 0.8f, 0.85f);
			s.snow = 0.9f;
			s.tree_density = 0.9f; s.fir_share = 0.95f;
			s.fir_tint = Color(0.62f, 0.78f, 0.76f); s.bark_tint = Color(0.65f, 0.62f, 0.6f);
			s.grass = 0.2f; s.grass_root = Color(0.5f, 0.55f, 0.55f); s.grass_tip = Color(0.85f, 0.9f, 0.92f);
			s.houses = 10; s.wall_tint = Color(0.82f, 0.72f, 0.62f); s.roof_tint = Color(0.75f, 0.78f, 0.85f);
			s.sky_top = Color(0.42f, 0.52f, 0.66f); s.sky_horizon = Color(0.82f, 0.86f, 0.9f);
			s.ground_color = Color(0.7f, 0.72f, 0.75f);
			s.sun_elevation = 22.0f; s.sun_azimuth = -40.0f; s.sun_color = Color(0.95f, 0.96f, 1.0f); s.sun_energy = 1.2f;
			s.fog_color = Color(0.8f, 0.84f, 0.9f); s.fog = 2.2f; s.ambient = 1.2f; s.saturation = 0.9f;
			s.weather = Weather::Snow; s.volumetric = 0.015f;
			l.objective = Objective::Assassinate;
			l.objective_count = 3;
			l.enemies = 0.6f; l.soldier_share = 0.55f; l.tanks = 1; l.civilians = 0.6f; l.traps = 16;
			l.jeeps = 0; l.bikes = 2; l.trucks = 0;
			l.par_seconds = 420; l.bonus = Bonus::Headshots; l.bonus_value = 3;
			l.seed = 337; l.unlock_rank = 3;
			break;
		}
		case 3: {
			l.name = "Marsh Delta";
			l.region = "Operation Black Water";
			l.briefing = "The enemy refuels in the delta. Blow up the four fuel depots: shoot their tanks, throw a grenade, or plant a charge up close (E).";
			s.hill_height = 9.0f; s.hill_freq = 0.0052f; s.lake_radius = 34.0f; s.extra_lakes = 6;
			s.grass_tint = Color(0.5f, 0.68f, 0.38f); s.dirt_tint = Color(0.7f, 0.65f, 0.55f); s.rock_tint = Color(0.75f, 0.8f, 0.72f);
			s.dirt_cover = 0.35f;
			s.tree_density = 1.35f; s.fir_share = 0.1f;
			s.leaf_tint = Color(0.62f, 0.8f, 0.55f); s.bark_tint = Color(0.6f, 0.58f, 0.52f);
			s.grass = 1.4f; s.grass_root = Color(0.06f, 0.12f, 0.05f); s.grass_tip = Color(0.36f, 0.5f, 0.2f);
			s.houses = 9; s.wall_tint = Color(0.75f, 0.72f, 0.65f); s.roof_tint = Color(0.6f, 0.62f, 0.6f);
			s.sky_top = Color(0.32f, 0.38f, 0.42f); s.sky_horizon = Color(0.6f, 0.66f, 0.62f);
			s.ground_color = Color(0.25f, 0.28f, 0.22f); s.sky_energy = 0.8f;
			s.sun_elevation = 35.0f; s.sun_azimuth = 70.0f; s.sun_color = Color(0.92f, 0.95f, 0.85f); s.sun_energy = 0.9f;
			s.fog_color = Color(0.55f, 0.62f, 0.55f); s.fog = 2.6f; s.ambient = 1.1f; s.saturation = 0.95f; s.contrast = 1.06f;
			s.weather = Weather::Rain; s.volumetric = 0.025f;
			l.objective = Objective::Sabotage;
			l.objective_count = 4;
			l.enemies = 0.65f; l.soldier_share = 0.5f; l.tanks = 1; l.civilians = 0.6f; l.traps = 18;
			l.jeeps = 0; l.bikes = 2; l.trucks = 0;
			l.par_seconds = 480; l.bonus = Bonus::MeleeKills; l.bonus_value = 2;
			l.seed = 4141; l.unlock_rank = 4;
			break;
		}
		case 4: {
			l.name = "Autumn Highlands";
			l.region = "Operation Red Leaf";
			l.briefing = "Our agent hid a case of intel in the village. Find it, then carry it to the green extraction flare. Everyone will be after you once you have it.";
			s.hill_height = 20.0f; s.hill_freq = 0.0044f; s.ridge = 0.2f; s.lake_radius = 36.0f;
			s.grass_tint = Color(0.85f, 0.78f, 0.45f); s.dirt_tint = Color(1.0f, 0.85f, 0.7f);
			s.tree_density = 1.1f; s.fir_share = 0.25f;
			s.leaf_tint = Color(1.25f, 0.62f, 0.25f); s.fir_tint = Color(0.75f, 0.85f, 0.6f); s.bark_tint = Color(0.7f, 0.6f, 0.52f);
			s.grass = 1.0f; s.grass_root = Color(0.2f, 0.16f, 0.06f); s.grass_tip = Color(0.72f, 0.6f, 0.26f);
			s.houses = 12; s.wall_tint = Color(1.0f, 0.92f, 0.82f); s.roof_tint = Color(0.9f, 0.7f, 0.6f);
			s.sky_top = Color(0.3f, 0.36f, 0.6f); s.sky_horizon = Color(1.0f, 0.68f, 0.42f);
			s.ground_color = Color(0.35f, 0.25f, 0.18f);
			s.sun_elevation = 11.0f; s.sun_azimuth = 75.0f; s.sun_color = Color(1.0f, 0.68f, 0.4f); s.sun_energy = 1.7f;
			s.fog_color = Color(0.95f, 0.7f, 0.5f); s.fog = 1.3f; s.saturation = 1.15f; s.contrast = 1.07f;
			s.weather = Weather::Leaves;
			l.objective = Objective::Extract;
			l.objective_count = 1;
			l.enemies = 0.75f; l.soldier_share = 0.55f; l.tanks = 2; l.civilians = 1.0f; l.traps = 20;
			l.jeeps = 2; l.bikes = 1; l.trucks = 0;
			l.par_seconds = 360; l.bonus = Bonus::LowDamage; l.bonus_value = 100;
			l.seed = 5150; l.unlock_rank = 6;
			break;
		}
		case 5: {
			l.name = "Ash Wastes";
			l.region = "Operation Cinder";
			l.briefing = "Your drop ship is down in the volcanic wastes. Survive the hunter waves until the rescue flare is lit, then reach it. The lava lake kills.";
			s.hill_height = 26.0f; s.hill_freq = 0.0046f; s.ridge = 0.8f; s.lake_radius = 44.0f; s.lava = true;
			s.grass_tint = Color(0.45f, 0.42f, 0.38f); s.rock_tint = Color(0.48f, 0.44f, 0.42f);
			s.dirt_tint = Color(0.5f, 0.42f, 0.38f); s.sand_tint = Color(0.35f, 0.3f, 0.28f);
			s.rock_cover = 0.75f;
			s.tree_density = 0.3f; s.fir_share = 0.0f;
			s.leaf_tint = Color(0.18f, 0.16f, 0.14f); s.bark_tint = Color(0.25f, 0.22f, 0.2f);
			s.grass = 0.0f; s.rocks = 2.5f;
			s.houses = 6; s.wall_tint = Color(0.5f, 0.46f, 0.44f); s.roof_tint = Color(0.45f, 0.4f, 0.4f);
			s.sky_top = Color(0.12f, 0.08f, 0.08f); s.sky_horizon = Color(0.55f, 0.24f, 0.12f);
			s.ground_color = Color(0.22f, 0.11f, 0.07f); s.sky_energy = 1.5f;
			s.sun_elevation = 18.0f; s.sun_azimuth = -60.0f; s.sun_color = Color(1.0f, 0.62f, 0.42f); s.sun_energy = 2.0f;
			s.fog_color = Color(0.5f, 0.26f, 0.16f); s.fog = 1.5f; s.ambient = 2.2f; s.exposure = 1.35f; s.saturation = 1.05f; s.contrast = 1.1f;
			s.weather = Weather::Ash; s.volumetric = 0.02f;
			l.objective = Objective::Survive;
			l.objective_count = 210;   // seconds
			l.enemies = 0.35f; l.soldier_share = 0.5f; l.tanks = 2; l.civilians = 0.0f; l.traps = 16;
			l.jeeps = 1; l.bikes = 0; l.trucks = 1;
			l.par_seconds = 330; l.bonus = Bonus::Accuracy; l.bonus_value = 45;
			l.seed = 6066; l.unlock_rank = 8;
			break;
		}
		case 6: {
			l.name = "Iron Citadel";
			l.region = "Operation Last Light";
			l.briefing = "The Warlord, a giant command mech, holds the occupied city. Bring it down. Its armour shrugs off light rounds: aim for the glowing core and use everything you have.";
			s.hill_height = 10.0f; s.hill_freq = 0.004f; s.lake_radius = 32.0f;
			s.grass_tint = Color(0.4f, 0.5f, 0.4f); s.rock_tint = Color(0.7f, 0.72f, 0.78f); s.dirt_tint = Color(0.6f, 0.6f, 0.62f);
			s.tree_density = 0.6f; s.fir_share = -1.0f;
			s.fir_tint = Color(0.55f, 0.7f, 0.65f); s.leaf_tint = Color(0.6f, 0.75f, 0.65f);
			s.grass = 0.7f; s.grass_root = Color(0.04f, 0.07f, 0.05f); s.grass_tip = Color(0.25f, 0.33f, 0.22f);
			s.houses = 30; s.town = true; s.wall_tint = Color(0.8f, 0.8f, 0.85f); s.roof_tint = Color(0.6f, 0.62f, 0.7f); s.lit_windows = true;
			s.sky_top = Color(0.03f, 0.05f, 0.11f); s.sky_horizon = Color(0.17f, 0.2f, 0.32f);
			s.ground_color = Color(0.06f, 0.06f, 0.08f); s.sky_energy = 0.9f;
			s.sun_elevation = 40.0f; s.sun_azimuth = 120.0f; s.sun_color = Color(0.62f, 0.72f, 1.0f); s.sun_energy = 1.0f;
			s.fog_color = Color(0.14f, 0.17f, 0.27f); s.fog = 1.3f; s.ambient = 3.5f; s.exposure = 1.7f; s.saturation = 1.0f; s.contrast = 1.08f;
			s.weather = Weather::Rain; s.volumetric = 0.02f;
			l.objective = Objective::Boss;
			l.objective_count = 1;
			l.enemies = 0.55f; l.soldier_share = 0.6f; l.tanks = 2; l.civilians = 0.5f; l.traps = 10;
			l.jeeps = 2; l.bikes = 1; l.trucks = 1;
			l.par_seconds = 600; l.bonus = Bonus::LongShot; l.bonus_value = 200;
			l.seed = 7777; l.unlock_rank = 10;
			break;
		}
	}
	l.style = s;
	return l;
}

const LevelDef *table() {
	static LevelDef levels[LEVEL_COUNT];
	static bool init = false;
	if (!init) {
		for (int i = 0; i < LEVEL_COUNT; i++) levels[i] = make_levels(i);
		init = true;
	}
	return levels;
}

int g_current = 0;

} // namespace

const LevelDef &Levels::get(int index) {
	return table()[std::clamp(index, 0, LEVEL_COUNT - 1)];
}

int Levels::current_index() { return g_current; }
void Levels::set_current(int index) { g_current = std::clamp(index, 0, LEVEL_COUNT - 1); }

const char *Levels::objective_name(Objective o) {
	switch (o) {
		case Objective::Eliminate: return "Eliminate";
		case Objective::DestroyTanks: return "Destroy the column";
		case Objective::Assassinate: return "Assassinate";
		case Objective::Sabotage: return "Sabotage";
		case Objective::Extract: return "Extract the intel";
		case Objective::Survive: return "Survive";
		case Objective::Boss: return "Defeat the Warlord";
	}
	return "";
}

String Levels::bonus_text(const LevelDef &l) {
	switch (l.bonus) {
		case Bonus::Accuracy: return vformat("Finish with %d%% accuracy or better", int(l.bonus_value));
		case Bonus::Headshots: return vformat("Land %d headshots", int(l.bonus_value));
		case Bonus::NoCivilians: return "Harm no civilians";
		case Bonus::VehicleKills: return vformat("Get %d kills from a vehicle", int(l.bonus_value));
		case Bonus::MeleeKills: return vformat("Get %d knife takedowns", int(l.bonus_value));
		case Bonus::LongShot: return vformat("Make a %d m kill shot", int(l.bonus_value));
		case Bonus::LowDamage: return vformat("Take under %d damage", int(l.bonus_value));
	}
	return "";
}

} // namespace zama
