// Root node of the game. The scene file only contains this node; everything else
// (world, player, robots, HUD) is built in code from a seed and the quality preset.
//
// Command line (after "--"):
//   --quality=low|medium|high   override the saved/detected quality for this run
//   --seed=N                    world seed (default 1)
//   --bench=SECONDS             autopilot benchmark, prints FPS stats and quits
//   --shot=PATH.png             save a screenshot after --shot-delay seconds and quit
//   --shot-delay=SECONDS        default 5
//   --spawn=village             start 45 m from the village, facing it (screenshots)
//   --scope                     start scoped in
//   --spawn=tank                start 30 m from the first tank, facing it
//   --level=N                   play mission N (1-7) straight away, skipping the menu
//   --menu                      open the main menu (default when no other option is given)
//   --at-vehicle                start in the first vehicle (screenshots)
//   --menu-page=N               open the menu on page N (0 main .. 4 settings)
#pragma once

#include "ai_director.h"
#include "common.h"
#include "effects.h"
#include "flyers.h"
#include "mission.h"
#include "progress.h"
#include "quality.h"
#include "tanks.h"
#include "vehicles.h"
#include "world.h"

#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node3d.hpp>

#include <memory>
#include <vector>

namespace zama {

class Player;
class Hud;
class TouchControls;
class Menu;
class LoadingScreen;

// What made a kill (for score, medals and the run's stats).
enum KillCause { KILL_RIFLE = 0, KILL_GUN, KILL_MELEE, KILL_GRENADE, KILL_VEHICLE, KILL_EXPLOSION };

// A score or medal that floats up from where it was earned.
struct Popup {
	godot::String text;
	godot::Vector3 pos;
	godot::Color color;
	float age = 0;
	bool screen = false;   // a medal: centre of the screen instead of in the world
};

class ZamaGame : public godot::Node3D {
	GDCLASS(ZamaGame, godot::Node3D)

public:
	void _ready() override;
	void _exit_tree() override;
	void _physics_process(double delta) override;
	void _process(double delta) override;
	void _unhandled_input(const godot::Ref<godot::InputEvent> &event) override;
	void _notification(int what);

	// Called by the player.
	void player_fired(const godot::Vector3 &pos, const godot::Vector3 &eye, const godot::Vector3 &dir);
	// A round hit something; `distance` is how far it flew.
	void player_hit(godot::Object *collider, const godot::Vector3 &pos, float distance, float body_damage, float head_damage);
	Effects &effects() { return fx_; }
	void show_message(const godot::String &text, float seconds);

	// Read by the HUD.
	Player *player() const { return player_; }
	TouchState &touch() { return touch_; }
	const AiStats &ai_stats() const { return ai_.stats(); }
	const QualityPreset &quality() const { return *q_; }
	const godot::String &message() const { return message_; }
	const godot::String &perf_line() const { return perf_line_; }
	int robots_total() const { return robots_total_; }
	const Tanks &tanks() const { return tanks_; }
	const AiDirector &ai() const { return ai_; }
	const World &world() const { return *world_; }
	int civilians_hit() const { return civilians_hit_; }
	bool touch_ui() const { return touch_.active; }
	void restart();
	// Shows the loading screen, then reloads the scene into `level` (-1: the menu).
	void reload_with_loading(int level);
	bool paused() const { return paused_; }
	void set_paused(bool paused);
	void cycle_quality();
	void quit_to_menu();
	void start_level(int index);
	bool in_menu() const { return menu_mode_; }

	// Close combat, explosions and the score (combat.cpp).
	void melee_attack(const godot::Vector3 &pos, const godot::Vector3 &fwd);
	void throw_grenade(const godot::Vector3 &from, const godot::Vector3 &vel);
	// The sniper's missile: flies straight from `from` along `dir` and explodes on impact.
	void player_missile(const godot::Vector3 &from, const godot::Vector3 &dir);
	// A round of the sniper's from `a` to `b` (where it hit the world, or its end):
	// true if a bird or drone took it first (`b` becomes where).
	bool bullet_vs_flyers(const godot::Vector3 &a, godot::Vector3 &b, float damage);
	const Flyers &flyers() const { return flyers_; }
	void enemy_rocket(const godot::Vector3 &from, const godot::Vector3 &to);
	// A blast at `at`: hurts everything within `radius` (players' own blasts hurt them less).
	void explosion(const godot::Vector3 &at, float radius, float damage, bool by_player, KillCause cause);
	void player_hurt(float amount);
	float vehicle_absorb(float amount);
	void on_kill(Robot *r, KillCause cause, bool head, float distance);
	void on_tank_kill(KillCause cause, float distance);
	void on_civilian_hit(Civilian *c, const godot::String &how);
	void add_score(int points, const godot::Vector3 &where, const godot::Color &color);
	void medal(const godot::String &text, int points);
	void set_hit_cause(KillCause c) { hit_cause_ = c; hit_cause_set_ = true; }
	void clear_hit_cause() { hit_cause_set_ = false; }

	// Read by the HUD.
	const RunStats &run() const { return run_; }
	int combo() const { return combo_; }
	float combo_left() const { return combo_timer_; }
	const std::vector<Popup> &popups() const { return popups_; }
	const Mission &mission() const { return mission_; }
	const Vehicles &vehicles() const { return vehicles_; }
	Vehicles &vehicles() { return vehicles_; }
	Tanks &tanks_mut() { return tanks_; }
	AiDirector &ai_mut() { return ai_; }
	float recon_time() const { return recon_time_; }
	const godot::String &medal_text() const { return medal_text_; }
	float medal_timer() const { return medal_timer_; }
	int level_index() const { return level_index_; }
	bool mission_over() const { return ended_; }
	bool mission_won() const { return ended_ && won_; }
	void skip_to_results() { if (ended_ && won_ && end_timer_ > 0) end_timer_ = 0.01f; }
	float hit_marker() const { return hit_marker_; }
	bool hit_marker_kill() const { return hit_marker_kill_; }

protected:
	static void _bind_methods() {}

private:
	void parse_args();
	void setup_input();
	void setup_rendering();
	void setup_environment();
	void update_perf(double delta);
	// Keeps the frame rate up on slow graphics cards: lowers the 3D resolution
	// (FSR upscaled) and the effects that cost the most and show the least, and
	// raises them again when there is time to spare.
	void step_auto_quality(double delta);
	void apply_auto_step(int step);
	void finish_bench();
	// Weapons dropped by fallen robots and soldiers: walk up to one to take it.
	void spawn_pickup(const godot::Vector3 &pos, int gun);
	void step_pickups(float delta);
	struct Pickup {
		godot::Node3D *node = nullptr, *item = nullptr;
		godot::Vector3 pos;
		float age = 0;
		int gun = 0;   // which Gun it is
	};
	std::vector<Pickup> pickups_;
	// Gifts: one in every house, each a different kind.
	enum GiftKind { GIFT_FIRST_AID = 0, GIFT_MEDKITS, GIFT_AMMO, GIFT_ARMOR, GIFT_DAMAGE, GIFT_SPEED, GIFT_SKIN, GIFT_TRAPS, GIFT_KINDS };
	struct Gift {
		godot::Node3D *node = nullptr, *item = nullptr;
		godot::Vector3 pos;
		int kind = 0;
		float age = 0;
	};
	std::vector<Gift> gifts_;
	void spawn_gifts();
	void step_gifts(float delta);
	void step_traps();
	// Missions, scoring and close combat (combat.cpp).
	void apply_loadout();
	void setup_weather();
	void step_combat(float delta);
	void step_projectiles(float delta);
	void end_mission(bool won, const godot::String &text);
	void killstreak_reward();
	void build_menu();
	struct Projectile {
		godot::MeshInstance3D *mesh = nullptr;
		godot::Vector3 pos, vel, from, to;
		float age = 0, fuse = 0, flight = 0;
		bool rocket = false;     // flies from `from` to `to` (else a bouncing grenade)
		bool missile = false;    // the sniper's missile: flies straight along `vel`
		bool friendly = false;   // the player's (airstrike) or an enemy's
	};
	std::vector<Projectile> projectiles_;
	std::vector<Popup> popups_;
	RunStats run_;
	Mission mission_;
	Vehicles vehicles_;
	Flyers flyers_;
	Menu *menu_ = nullptr;
	LoadingScreen *loading_ = nullptr;
	bool reload_pending_ = false;
	bool menu_mode_ = false;
	int level_index_ = 0;
	int combo_ = 1, multi_ = 0, streak_ = 0, rewards_ = 0;
	float combo_timer_ = 0, multi_timer_ = 0, recon_time_ = 0;
	godot::String medal_text_;
	float medal_timer_ = 0, end_timer_ = -1, hit_marker_ = 0;
	bool hit_marker_kill_ = false;
	KillCause hit_cause_ = KILL_RIFLE;
	bool hit_cause_set_ = false;
	bool won_ = false;

	const QualityPreset *q_ = nullptr;
	QualityLevel level_ = QualityLevel::Medium;
	godot::String quality_reason_;
	uint64_t seed_ = 1;

	std::unique_ptr<World> world_;
	AiDirector ai_;
	Tanks tanks_;
	Effects fx_;
	TouchState touch_;
	Player *player_ = nullptr;
	Hud *hud_ = nullptr;
	TouchControls *touch_controls_ = nullptr;
	godot::DirectionalLight3D *sun_ = nullptr;
	godot::Environment *env_ = nullptr;
	bool touch_ui_ = false;

	godot::String message_;
	float message_timer_ = 0;
	float chatter_timer_ = 1.0f;
	bool hint_shown_ = false;
	float hud_alpha_ = 1.0f;   // the HUD fades out while the sniper moves
	godot::String perf_line_;
	float perf_timer_ = 0;
	bool auto_quality_ = true;
	int auto_step_ = 0;               // 0 = the preset as is; higher = lighter
	float auto_time_ = 0, auto_calm_ = 0, auto_slow_ = 0, auto_gpu_ = 0;
	int auto_frames_ = 0, auto_gpu_samples_ = 0;
	float frame_ms_avg_ = 0, gpu_ms_ = 0;
	int robots_total_ = 0, civilians_hit_ = 0;
	bool ended_ = false;

	// Benchmark / screenshot.
	float bench_seconds_ = 0, run_time_ = 0;
	std::vector<float> frame_ms_;
	godot::String shot_path_;
	float shot_delay_ = 5.0f;
	int forced_quality_ = -1;
	bool paused_ = false;
	godot::String vm_cam_;
	bool spawn_village_ = false, spawn_robot_ = false, spawn_civilian_ = false, start_scoped_ = false, spawn_soldier_ = false, spawn_tank_ = false;
	int civilian_index_ = 0;
	float fire_at_ = 0;
	int cli_level_ = -1, cli_menu_page_ = -1;
	float win_at_ = 0, grenade_at_ = 0, melee_at_ = 0;
	bool shot_skip_career_ = true;   // screenshots and benchmarks leave the career alone
	bool cli_menu_ = false, at_vehicle_ = false, seed_set_ = false;
	int sky_test_shots_ = 0;   // --sky-shoot
	bool sky_test_report_ = false, sky_test_aimed_ = false;
	bool drone_aim_test_ = false, drone_aim_placed_ = false;   // --drone-aim-test
	float drone_aim_log_ = 0, drone_aim_fired_ = 0;
	bool give_carbine_ = false;   // debug: start with the carbine in hand   // debug: fire one shot at this time (seconds)
};

} // namespace zama
