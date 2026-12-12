// Career progress: everything the player earns by playing, saved to
// user://profile.cfg. Rank (XP), credits for the Armoury, stars per mission,
// achievements, daily orders and the daily login streak.
//
// Only play earns anything: there is nothing to buy with real money, no random
// boxes and no gambling. Every reward is known before it is earned.
#pragma once

#include "levels.h"

#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace zama {

// Armoury upgrades, bought with credits earned in missions.
enum UpgradeId { UP_DAMAGE = 0, UP_ZOOM, UP_MAG, UP_RELOAD, UP_HEALTH, UP_ARMOR, UP_GRENADES, UP_MEDKITS, UP_VEHICLE, UP_COUNT };
struct UpgradeInfo {
	const char *key;
	const char *name;
	const char *effect;    // per level
	int max_level;
	int cost[3];
	int rank;              // rank needed to buy the first level
};
const UpgradeInfo &upgrade_info(int id);

// What happened in one mission, tracked as it is played.
struct RunStats {
	int kills = 0, headshots = 0, shots = 0, hits = 0;
	int robots = 0, soldiers = 0, tanks = 0, commanders = 0;
	int civilians_hurt = 0, vehicle_kills = 0, melee_kills = 0, grenade_kills = 0;
	int best_combo = 1, multi_kills = 0, best_multi = 0, stealth_kills = 0, long_shots = 0;
	float longest = 0, damage_taken = 0, time = 0;
	int score = 0;
	float accuracy() const { return shots > 0 ? 100.0f * float(hits) / float(shots) : 0.0f; }
};

struct Achievement { const char *key, *name, *desc; };
int achievement_count();
const Achievement &achievement(int i);

// A daily order: a small goal with a known reward, picked from the date.
enum class DailyKind { Headshots, Knife, Tanks, LongShot, VehicleKills, Missions, Combo, Kills, Grenades, Clean };
struct DailyOrder { DailyKind kind; int goal; int xp; int credits; };

struct MissionResult {
	bool completed = false;
	int stars = 0;              // 0..3 this run
	bool star_time = false, star_bonus = false;
	int xp = 0, credits = 0;
	int rank_before = 1, rank_after = 1;
	std::vector<int> new_achievements;
	std::vector<godot::String> notes;   // daily orders finished, records set
	bool new_best = false;
};

class Profile {
public:
	static Profile &get();
	void load();
	void save();
	void reset();

	// Rank: 1..MAX_RANK from XP.
	static constexpr int MAX_RANK = 30;
	int rank() const;
	static int xp_for_rank(int rank);
	static const char *rank_name(int rank);
	float rank_progress() const;   // 0..1 to the next rank

	bool level_unlocked(int level) const;
	godot::String lock_reason(int level) const;
	int total_stars() const;
	int stars(int level) const { return star_count(stars_[level]); }
	static int star_count(int mask) { return (mask & 1) + ((mask >> 1) & 1) + ((mask >> 2) & 1); }

	bool can_buy(int up) const;
	int next_cost(int up) const;
	bool buy(int up);

	// Daily orders for today (by the local date) and the login streak.
	void refresh_daily();
	const DailyOrder &daily(int i) const { return daily_[i]; }
	int daily_progress(int i) const { return daily_progress_[i]; }
	bool daily_done(int i) const { return daily_done_[i]; }
	static godot::String daily_text(const DailyOrder &d);
	int streak() const { return streak_; }
	int streak_bonus_today() const { return streak_bonus_; }   // credits granted on today's first visit (0 later)

	// The mission ended: credit XP, credits, stars, records, achievements, orders.
	MissionResult finish_mission(int level, const RunStats &run, bool completed);
	// Earned in the field without finishing (kills still count for daily orders).

	bool has_achievement(int i) const;
	void unlock(int i, MissionResult *into);

	int64_t xp = 0;
	int64_t credits = 0;
	int upgrades[UP_COUNT] = {};
	int stars_[LEVEL_COUNT] = {};        // bit 0 complete, 1 under par, 2 bonus
	int best_score[LEVEL_COUNT] = {};
	float best_time[LEVEL_COUNT] = {};
	int missions_won = 0, missions_played = 0;
	int64_t total_kills = 0, total_headshots = 0, total_tanks = 0, total_vehicle_kills = 0, total_knife = 0, total_commanders = 0;
	float longest_shot = 0;
	int quality_seen = 0;
	bool tutorial_done = false;

private:
	std::string achievements_;   // one char per achievement: '1' unlocked
	godot::String daily_date_;
	DailyOrder daily_[3]{};
	int daily_progress_[3] = {};
	bool daily_done_[3] = {};
	godot::String last_day_;
	int streak_ = 0, streak_bonus_ = 0;
	bool loaded_ = false;
};

// Which screen the game opens on after a reload, and which mission to build.
struct Session {
	enum class Mode { Menu, Play };
	static Mode mode;
	static int level;
	static bool from_cli;       // --level / --shot / --bench: straight into play
	static int menu_page;       // where the menu opens (0 main, 1 results)
	static MissionResult last_result;
	static RunStats last_run;
	static bool has_result;
	static int last_level;
};

} // namespace zama
