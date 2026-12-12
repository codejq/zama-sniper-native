#include "progress.h"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

const char *PROFILE_PATH = "user://profile.cfg";

const UpgradeInfo UPGRADES[UP_COUNT] = {
	{ "damage", "Match Ammunition", "+12% damage on every gun", 3, { 300, 700, 1300 }, 1 },
	{ "zoom", "12x Scope", "adds a 12x zoom step to the rifle", 1, { 900, 0, 0 }, 4 },
	{ "mag", "Extended Magazine", "+3 rifle rounds per magazine", 2, { 350, 800, 0 }, 2 },
	{ "reload", "Speed Loader", "rifle reloads 18% faster", 2, { 300, 750, 0 }, 2 },
	{ "health", "Conditioning", "+30 maximum health", 3, { 400, 850, 1500 }, 1 },
	{ "armor", "Plate Carrier", "start every mission with +35 armour", 2, { 450, 1000, 0 }, 3 },
	{ "grenades", "Grenade Pouch", "+1 grenade per mission", 2, { 350, 800, 0 }, 2 },
	{ "medkits", "Field Medic", "+1 medkit per mission", 2, { 300, 700, 0 }, 1 },
	{ "vehicle", "Reinforced Chassis", "vehicles take 30% less damage", 2, { 400, 900, 0 }, 3 },
};

const Achievement ACHIEVEMENTS[] = {
	{ "first_blood", "First Blood", "Get your first kill" },
	{ "sharpshooter", "Sharpshooter", "Land 100 headshots in total" },
	{ "eagle_eye", "Eagle Eye", "Make a kill from 300 m or more" },
	{ "road_warrior", "Road Warrior", "Get 25 kills from vehicles" },
	{ "silent_blade", "Silent Blade", "Make 25 knife takedowns" },
	{ "tank_buster", "Tank Buster", "Destroy 10 tanks" },
	{ "guardian", "Guardian", "Finish a mission without harming a civilian" },
	{ "untouchable", "Untouchable", "Finish a mission taking under 50 damage" },
	{ "speed_runner", "Speed Runner", "Beat a mission's par time" },
	{ "combo_master", "Combo Master", "Reach a x5 combo" },
	{ "triple", "Triple Threat", "Three kills within two seconds" },
	{ "grenadier", "Grenadier", "Three kills with one grenade" },
	{ "flawless", "Flawless", "Earn all three stars on a mission" },
	{ "perfectionist", "Perfectionist", "Earn all 21 stars" },
	{ "world_traveler", "World Traveller", "Finish all seven missions" },
	{ "veteran", "Veteran", "Reach rank 10" },
	{ "legend", "Legend", "Reach rank 30" },
	{ "fully_loaded", "Fully Loaded", "Buy every Armoury upgrade to its top level" },
	{ "headhunter", "Headhunter", "Take down 10 commanders" },
	{ "saboteur", "Saboteur", "Finish Marsh Delta" },
	{ "courier", "Courier", "Finish Autumn Highlands" },
	{ "survivor", "Survivor", "Finish Ash Wastes" },
	{ "warlord_slayer", "Warlord Slayer", "Defeat the Warlord" },
	{ "marksman", "Marksman", "Finish a mission with 70% accuracy (10 shots or more)" },
	{ "dedicated", "Dedicated", "Play seven days in a row" },
};
constexpr int ACH_COUNT = int(sizeof(ACHIEVEMENTS) / sizeof(ACHIEVEMENTS[0]));
enum {
	A_FIRST, A_SHARP, A_EAGLE, A_ROAD, A_BLADE, A_TANKS, A_GUARDIAN, A_UNTOUCH, A_SPEED, A_COMBO, A_TRIPLE, A_GRENADIER,
	A_FLAWLESS, A_PERFECT, A_TRAVELER, A_VETERAN, A_LEGEND, A_LOADED, A_HEADHUNTER, A_SABOTEUR, A_COURIER, A_SURVIVOR,
	A_WARLORD, A_MARKSMAN, A_DEDICATED
};

const char *RANKS[Profile::MAX_RANK] = {
	"Recruit", "Private", "Private First Class", "Lance Corporal", "Corporal", "Sergeant", "Staff Sergeant",
	"Gunnery Sergeant", "Master Sergeant", "First Sergeant", "Sergeant Major", "Warrant Officer", "Chief Warrant Officer",
	"Second Lieutenant", "First Lieutenant", "Captain", "Senior Captain", "Major", "Senior Major", "Lieutenant Colonel",
	"Colonel", "Senior Colonel", "Brigadier", "Major General", "Lieutenant General", "General", "Field Marshal",
	"Ghost", "Phantom", "Legend",
};

// Daily orders: goals a normal session can reach.
const DailyOrder DAILY_POOL[] = {
	{ DailyKind::Headshots, 10, 300, 120 },
	{ DailyKind::Knife, 4, 300, 120 },
	{ DailyKind::Tanks, 2, 350, 140 },
	{ DailyKind::LongShot, 150, 300, 120 },
	{ DailyKind::VehicleKills, 6, 300, 120 },
	{ DailyKind::Missions, 2, 400, 160 },
	{ DailyKind::Combo, 4, 300, 120 },
	{ DailyKind::Kills, 40, 350, 140 },
	{ DailyKind::Grenades, 4, 300, 120 },
	{ DailyKind::Clean, 1, 350, 140 },
};
constexpr int DAILY_POOL_COUNT = int(sizeof(DAILY_POOL) / sizeof(DAILY_POOL[0]));

String today() {
	Dictionary d = Time::get_singleton()->get_date_dict_from_system();
	return vformat("%04d-%02d-%02d", int(d["year"]), int(d["month"]), int(d["day"]));
}

// Days since 1970 for a YYYY-MM-DD string (to tell "yesterday" for the streak).
int64_t day_number(const String &date) {
	if (date.length() < 10) return -1;
	Dictionary d;
	d["year"] = date.substr(0, 4).to_int();
	d["month"] = date.substr(5, 2).to_int();
	d["day"] = date.substr(8, 2).to_int();
	d["hour"] = 12;
	d["minute"] = 0;
	d["second"] = 0;
	return Time::get_singleton()->get_unix_time_from_datetime_dict(d) / 86400;
}

} // namespace

const UpgradeInfo &upgrade_info(int id) { return UPGRADES[std::clamp(id, 0, UP_COUNT - 1)]; }
int achievement_count() { return ACH_COUNT; }
const Achievement &achievement(int i) { return ACHIEVEMENTS[std::clamp(i, 0, ACH_COUNT - 1)]; }

Session::Mode Session::mode = Session::Mode::Menu;
int Session::level = 0;
bool Session::from_cli = false;
int Session::menu_page = 0;
MissionResult Session::last_result;
RunStats Session::last_run;
bool Session::has_result = false;
int Session::last_level = 0;

Profile &Profile::get() {
	static Profile p;
	if (!p.loaded_) p.load();
	return p;
}

void Profile::reset() {
	Profile fresh;
	fresh.loaded_ = true;
	*this = fresh;
	achievements_.assign(ACH_COUNT, '0');
	refresh_daily();
	save();
}

void Profile::load() {
	loaded_ = true;
	achievements_.assign(ACH_COUNT, '0');
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	if (cfg->load(PROFILE_PATH) == OK) {
		xp = int64_t(cfg->get_value("career", "xp", 0));
		credits = int64_t(cfg->get_value("career", "credits", 0));
		missions_won = int(cfg->get_value("career", "missions_won", 0));
		missions_played = int(cfg->get_value("career", "missions_played", 0));
		total_kills = int64_t(cfg->get_value("career", "kills", 0));
		total_headshots = int64_t(cfg->get_value("career", "headshots", 0));
		total_tanks = int64_t(cfg->get_value("career", "tanks", 0));
		total_vehicle_kills = int64_t(cfg->get_value("career", "vehicle_kills", 0));
		total_knife = int64_t(cfg->get_value("career", "knife", 0));
		total_commanders = int64_t(cfg->get_value("career", "commanders", 0));
		longest_shot = float(cfg->get_value("career", "longest", 0.0));
		tutorial_done = bool(cfg->get_value("career", "tutorial_done", false));
		for (int i = 0; i < UP_COUNT; i++)
			upgrades[i] = std::clamp(int(cfg->get_value("armoury", UPGRADES[i].key, 0)), 0, UPGRADES[i].max_level);
		for (int l = 0; l < LEVEL_COUNT; l++) {
			String k = vformat("level_%d", l + 1);
			stars_[l] = int(cfg->get_value(k, "stars", 0)) & 7;
			best_score[l] = int(cfg->get_value(k, "best_score", 0));
			best_time[l] = float(cfg->get_value(k, "best_time", 0.0));
		}
		String a = cfg->get_value("career", "achievements", "");
		for (int i = 0; i < ACH_COUNT && i < a.length(); i++) achievements_[i] = a[i] == '1' ? '1' : '0';
		daily_date_ = cfg->get_value("daily", "date", "");
		for (int i = 0; i < 3; i++) {
			daily_progress_[i] = int(cfg->get_value("daily", vformat("progress_%d", i), 0));
			daily_done_[i] = bool(cfg->get_value("daily", vformat("done_%d", i), false));
		}
		last_day_ = cfg->get_value("daily", "last_day", "");
		streak_ = int(cfg->get_value("daily", "streak", 0));
	}
	refresh_daily();
}

void Profile::save() {
	Ref<ConfigFile> cfg;
	cfg.instantiate();
	cfg->set_value("career", "xp", xp);
	cfg->set_value("career", "credits", credits);
	cfg->set_value("career", "missions_won", missions_won);
	cfg->set_value("career", "missions_played", missions_played);
	cfg->set_value("career", "kills", total_kills);
	cfg->set_value("career", "headshots", total_headshots);
	cfg->set_value("career", "tanks", total_tanks);
	cfg->set_value("career", "vehicle_kills", total_vehicle_kills);
	cfg->set_value("career", "knife", total_knife);
	cfg->set_value("career", "commanders", total_commanders);
	cfg->set_value("career", "longest", longest_shot);
	cfg->set_value("career", "tutorial_done", tutorial_done);
	cfg->set_value("career", "achievements", String(achievements_.c_str()));
	for (int i = 0; i < UP_COUNT; i++) cfg->set_value("armoury", UPGRADES[i].key, upgrades[i]);
	for (int l = 0; l < LEVEL_COUNT; l++) {
		String k = vformat("level_%d", l + 1);
		cfg->set_value(k, "stars", stars_[l]);
		cfg->set_value(k, "best_score", best_score[l]);
		cfg->set_value(k, "best_time", best_time[l]);
	}
	cfg->set_value("daily", "date", daily_date_);
	for (int i = 0; i < 3; i++) {
		cfg->set_value("daily", vformat("progress_%d", i), daily_progress_[i]);
		cfg->set_value("daily", vformat("done_%d", i), daily_done_[i]);
	}
	cfg->set_value("daily", "last_day", last_day_);
	cfg->set_value("daily", "streak", streak_);
	cfg->save(PROFILE_PATH);
}

int Profile::xp_for_rank(int r) {
	r = std::clamp(r, 1, MAX_RANK);
	int n = r - 1;
	return 250 * n + 55 * n * n;
}

int Profile::rank() const {
	int r = 1;
	while (r < MAX_RANK && xp >= xp_for_rank(r + 1)) r++;
	return r;
}

const char *Profile::rank_name(int r) { return RANKS[std::clamp(r, 1, MAX_RANK) - 1]; }

float Profile::rank_progress() const {
	int r = rank();
	if (r >= MAX_RANK) return 1.0f;
	float a = float(xp_for_rank(r)), b = float(xp_for_rank(r + 1));
	return std::clamp((float(xp) - a) / (b - a), 0.0f, 1.0f);
}

bool Profile::level_unlocked(int level) const {
	if (level <= 0) return true;
	if (level >= LEVEL_COUNT) return false;
	return (stars_[level - 1] & 1) && rank() >= Levels::get(level).unlock_rank;
}

String Profile::lock_reason(int level) const {
	if (level_unlocked(level)) return "";
	if (!(stars_[level - 1] & 1)) return vformat("Finish %s first", Levels::get(level - 1).name);
	return vformat("Reach rank %d (%s)", Levels::get(level).unlock_rank, rank_name(Levels::get(level).unlock_rank));
}

int Profile::total_stars() const {
	int n = 0;
	for (int l = 0; l < LEVEL_COUNT; l++) n += star_count(stars_[l]);
	return n;
}

int Profile::next_cost(int up) const {
	const UpgradeInfo &u = upgrade_info(up);
	int lvl = upgrades[up];
	return lvl >= u.max_level ? 0 : u.cost[lvl];
}

bool Profile::can_buy(int up) const {
	const UpgradeInfo &u = upgrade_info(up);
	return upgrades[up] < u.max_level && credits >= next_cost(up) && rank() >= u.rank;
}

bool Profile::buy(int up) {
	if (!can_buy(up)) return false;
	credits -= next_cost(up);
	upgrades[up]++;
	bool all = true;
	for (int i = 0; i < UP_COUNT; i++) all = all && upgrades[i] >= upgrade_info(i).max_level;
	if (all) unlock(A_LOADED, nullptr);
	save();
	return true;
}

bool Profile::has_achievement(int i) const {
	return i >= 0 && i < int(achievements_.size()) && achievements_[i] == '1';
}

void Profile::unlock(int i, MissionResult *into) {
	if (i < 0 || i >= ACH_COUNT || has_achievement(i)) return;
	achievements_[i] = '1';
	credits += 100;   // every achievement pays the same small, known bonus
	if (into) into->new_achievements.push_back(i);
}

void Profile::refresh_daily() {
	String t = today();
	// Login streak: consecutive days with at least one visit.
	streak_bonus_ = 0;
	if (last_day_ != t) {
		int64_t prev = day_number(last_day_), now = day_number(t);
		streak_ = (prev >= 0 && now - prev == 1) ? streak_ + 1 : 1;
		last_day_ = t;
		streak_bonus_ = 50 * std::min(streak_, 7);
		credits += streak_bonus_;
		if (streak_ >= 7) unlock(A_DEDICATED, nullptr);
	}
	if (daily_date_ != t) {
		daily_date_ = t;
		// Three different orders, picked from the date so they are the same all day.
		uint64_t h = 1469598103934665603ull;
		for (int i = 0; i < t.length(); i++) h = (h ^ uint64_t(t[i])) * 1099511628211ull;
		int picked[3] = { -1, -1, -1 };
		for (int i = 0; i < 3; i++) {
			int k;
			do {
				h ^= h << 13; h ^= h >> 7; h ^= h << 17;
				k = int(h % DAILY_POOL_COUNT);
			} while (k == picked[0] || k == picked[1]);
			picked[i] = k;
			daily_[i] = DAILY_POOL[k];
			daily_progress_[i] = 0;
			daily_done_[i] = false;
		}
	} else {
		// Orders are stored by progress only: rebuild their kinds from the date.
		uint64_t h = 1469598103934665603ull;
		for (int i = 0; i < t.length(); i++) h = (h ^ uint64_t(t[i])) * 1099511628211ull;
		int picked[3] = { -1, -1, -1 };
		for (int i = 0; i < 3; i++) {
			int k;
			do {
				h ^= h << 13; h ^= h >> 7; h ^= h << 17;
				k = int(h % DAILY_POOL_COUNT);
			} while (k == picked[0] || k == picked[1]);
			picked[i] = k;
			daily_[i] = DAILY_POOL[k];
		}
	}
	if (loaded_) save();
}

String Profile::daily_text(const DailyOrder &d) {
	switch (d.kind) {
		case DailyKind::Headshots: return vformat("Land %d headshots", d.goal);
		case DailyKind::Knife: return vformat("Make %d knife takedowns", d.goal);
		case DailyKind::Tanks: return vformat("Destroy %d tanks", d.goal);
		case DailyKind::LongShot: return vformat("Make a %d m kill shot", d.goal);
		case DailyKind::VehicleKills: return vformat("Get %d kills from a vehicle", d.goal);
		case DailyKind::Missions: return vformat("Finish %d missions", d.goal);
		case DailyKind::Combo: return vformat("Reach a x%d combo", d.goal);
		case DailyKind::Kills: return vformat("Get %d kills", d.goal);
		case DailyKind::Grenades: return vformat("Get %d grenade kills", d.goal);
		case DailyKind::Clean: return "Finish a mission without harming a civilian";
	}
	return "";
}

MissionResult Profile::finish_mission(int level, const RunStats &run, bool completed) {
	refresh_daily();
	MissionResult r;
	r.completed = completed;
	r.rank_before = rank();
	const LevelDef &def = Levels::get(level);
	missions_played++;

	if (completed) {
		missions_won++;
		r.star_time = run.time <= def.par_seconds;
		switch (def.bonus) {
			case Bonus::Accuracy: r.star_bonus = run.shots >= 10 && run.accuracy() >= def.bonus_value; break;
			case Bonus::Headshots: r.star_bonus = run.headshots >= int(def.bonus_value); break;
			case Bonus::NoCivilians: r.star_bonus = run.civilians_hurt == 0; break;
			case Bonus::VehicleKills: r.star_bonus = run.vehicle_kills >= int(def.bonus_value); break;
			case Bonus::MeleeKills: r.star_bonus = run.melee_kills >= int(def.bonus_value); break;
			case Bonus::LongShot: r.star_bonus = run.longest >= def.bonus_value; break;
			case Bonus::LowDamage: r.star_bonus = run.damage_taken < def.bonus_value; break;
		}
		int mask = 1 | (r.star_time ? 2 : 0) | (r.star_bonus ? 4 : 0);
		r.stars = star_count(mask);
		stars_[level] |= mask;
		if (run.score > best_score[level]) {
			if (best_score[level] > 0) r.notes.push_back(vformat("New best score on %s", def.name));
			best_score[level] = run.score;
			r.new_best = true;
		}
		if (best_time[level] <= 0 || run.time < best_time[level]) best_time[level] = run.time;
		r.xp = run.score / 8 + 400 + 150 * r.stars;
		r.credits = run.score / 30 + 100 + 50 * r.stars;
	} else {
		// A failed mission still pays for what was done, so no attempt is wasted.
		r.xp = run.score / 12;
		r.credits = run.score / 50;
	}
	xp += r.xp;
	credits += r.credits;

	total_kills += run.kills;
	total_headshots += run.headshots;
	total_tanks += run.tanks;
	total_vehicle_kills += run.vehicle_kills;
	total_knife += run.melee_kills;
	total_commanders += run.commanders;
	longest_shot = std::max(longest_shot, run.longest);

	// Daily orders.
	for (int i = 0; i < 3; i++) {
		if (daily_done_[i]) continue;
		const DailyOrder &d = daily_[i];
		int add = 0;
		switch (d.kind) {
			case DailyKind::Headshots: add = run.headshots; break;
			case DailyKind::Knife: add = run.melee_kills; break;
			case DailyKind::Tanks: add = run.tanks; break;
			case DailyKind::LongShot: daily_progress_[i] = std::max(daily_progress_[i], int(run.longest)); break;
			case DailyKind::VehicleKills: add = run.vehicle_kills; break;
			case DailyKind::Missions: add = completed ? 1 : 0; break;
			case DailyKind::Combo: daily_progress_[i] = std::max(daily_progress_[i], run.best_combo); break;
			case DailyKind::Kills: add = run.kills; break;
			case DailyKind::Grenades: add = run.grenade_kills; break;
			case DailyKind::Clean: add = (completed && run.civilians_hurt == 0) ? 1 : 0; break;
		}
		daily_progress_[i] += add;
		if (daily_progress_[i] >= d.goal) {
			daily_progress_[i] = d.goal;
			daily_done_[i] = true;
			xp += d.xp;
			credits += d.credits;
			r.xp += d.xp;
			r.credits += d.credits;
			r.notes.push_back(vformat("Daily order done: %s (+%d XP, +%d credits)", daily_text(d), d.xp, d.credits));
		}
	}

	// Achievements.
	if (total_kills > 0) unlock(A_FIRST, &r);
	if (total_headshots >= 100) unlock(A_SHARP, &r);
	if (run.longest >= 300) unlock(A_EAGLE, &r);
	if (total_vehicle_kills >= 25) unlock(A_ROAD, &r);
	if (total_knife >= 25) unlock(A_BLADE, &r);
	if (total_tanks >= 10) unlock(A_TANKS, &r);
	if (run.best_combo >= 5) unlock(A_COMBO, &r);
	if (run.best_multi >= 3) unlock(A_TRIPLE, &r);
	if (total_commanders >= 10) unlock(A_HEADHUNTER, &r);
	if (completed) {
		if (run.civilians_hurt == 0) unlock(A_GUARDIAN, &r);
		if (run.damage_taken < 50) unlock(A_UNTOUCH, &r);
		if (r.star_time) unlock(A_SPEED, &r);
		if (r.stars == 3) unlock(A_FLAWLESS, &r);
		if (run.shots >= 10 && run.accuracy() >= 70) unlock(A_MARKSMAN, &r);
		if (def.objective == Objective::Sabotage) unlock(A_SABOTEUR, &r);
		if (def.objective == Objective::Extract) unlock(A_COURIER, &r);
		if (def.objective == Objective::Survive) unlock(A_SURVIVOR, &r);
		if (def.objective == Objective::Boss) unlock(A_WARLORD, &r);
		bool all = true;
		for (int l = 0; l < LEVEL_COUNT; l++) all = all && (stars_[l] & 1);
		if (all) unlock(A_TRAVELER, &r);
		if (total_stars() >= LEVEL_COUNT * 3) unlock(A_PERFECT, &r);
	}
	r.rank_after = rank();
	if (r.rank_after >= 10) unlock(A_VETERAN, &r);
	if (r.rank_after >= MAX_RANK) unlock(A_LEGEND, &r);
	save();
	return r;
}

} // namespace zama
