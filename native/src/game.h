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
#pragma once

#include "ai_director.h"
#include "common.h"
#include "effects.h"
#include "quality.h"
#include "tanks.h"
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

class ZamaGame : public godot::Node3D {
	GDCLASS(ZamaGame, godot::Node3D)

public:
	void _ready() override;
	void _exit_tree() override;
	void _physics_process(double delta) override;
	void _process(double delta) override;
	void _unhandled_input(const godot::Ref<godot::InputEvent> &event) override;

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
	bool touch_ui() const { return touch_ui_; }
	void restart();
	bool paused() const { return paused_; }
	void set_paused(bool paused);
	void cycle_quality();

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
	bool give_carbine_ = false;   // debug: start with the carbine in hand   // debug: fire one shot at this time (seconds)
};

} // namespace zama
