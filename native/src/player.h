// First-person sniper, played like Zama Sniper: Open World.
//  * Body: stand / crouch / prone stances, walk and sprint with stamina, jump.
//  * Rifle: bolt action, 5-round magazine plus reserve, 4x / 8x scope with sway
//    that holding your breath steadies, real bullets that drop (zeroed at 100 m).
//  * Arms: a gloved first-person body holds the rifle (see FpArms in player.cpp).
//  * Body: in third person (V) the whole sniper is drawn, animated, holding the rifle.
//  * Auto-aim (T): the sniper picks the most dangerous enemy in sight (never through
//    a civilian), turns onto it and lays the shot off for drop and movement, so the
//    player only fires. Tab or the middle mouse button picks the next target.
//    A drone that is attacking him is snapped onto too (see scan_targets).
// Input: the browser game's keys (arrows + Ctrl, or WASD + mouse), gamepads
// (see docs/PLAN.md "Controls") and the on-screen touch controls.
#pragma once

#include "common.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <algorithm>
#include <vector>

namespace zama {

class ZamaGame;

enum class Stance { Stand = 0, Crouch = 1, Prone = 2 };

struct RifleState {
	// Quick-cycling: a round every 0.3 s while the trigger is held, 10 to a magazine.
	static constexpr int MAG = 10;
	static constexpr float BOLT = 0.3f, RELOAD = 1.5f;
	int mag = MAG;            // magazine size (the Extended Magazine upgrade adds to it)
	float reload_total = RELOAD;
	int magazine = MAG, reserve = 40;
	float cooldown = 0, reload_time = 0;
	float aim = 0;            // 0 = hip, 1 = looking through the scope
	int zoom_index = 0;       // into ZOOMS
	int zoom_levels = 2;      // 4x and 8x (a 12x upgrade would make it 3)
	float breath = 100.0f;
	bool holding_breath = false;
	float resupply_timer = 0;
	bool reloading() const { return reload_time > 0; }
	float zoom() const;
};

// Guns taken from fallen enemies (robots carry the carbine; soldiers any of the
// four). Each has its own magazine, rate, damage and spread; the player keeps every
// type picked up and switches between them (2-5, Q, wheel).
enum class Gun { Carbine = 0, Smg, Shotgun, Marksman };
constexpr int GUN_COUNT = 4;
struct GunSpec {
	const char *name;
	int mag;
	float fire, reload, damage, head_damage, speed, spread, hip_spread, zoom;
	int pellets;            // shotgun: several pellets per shot
	bool automatic;         // fires while the trigger is held
	int pickup_rounds;
	float kick;             // recoil per shot (radians)
};
const GunSpec &gun_spec(Gun g);
// A gun's box model (origin on the bore at the receiver, -Z forward); `flash`, if
// given, receives its hidden muzzle flash.
godot::Node3D *build_gun_mesh(Gun g, bool shadows, godot::MeshInstance3D **flash = nullptr);

// The state of one picked-up gun.
struct CarbineState {
	Gun type = Gun::Carbine;
	bool owned = false;
	int magazine = 0, reserve = 0;
	float cooldown = 0, reload_time = 0, aim = 0, heat = 0, since_shot = 99;
	const GunSpec &spec() const { return gun_spec(type); }
	bool reloading() const { return reload_time > 0; }
	float spread() const { return spec().spread + (1.0f - aim) * spec().hip_spread + heat * 0.018f; }
};

enum class Weapon { Rifle, Carbine };

// Armour from robot plates soaks up this share of each hit while it lasts.
constexpr float MAX_ARMOR = 100.0f, ARMOR_ABSORB = 0.6f, ARMOR_PER_PICKUP = 25.0f;
// The sniper is tougher than in the browser game: 200 health that comes back on
// its own after a few seconds out of fire, and medkits (H) that heal 80 over 3 s.
constexpr float MAX_HEALTH = 200.0f, MEDKIT_HEAL = 80.0f, MEDKIT_TIME = 3.0f;
constexpr int MAX_MEDKITS = 5, START_MEDKITS = 3;
constexpr int START_MISSILES = 6, MAX_MISSILES = 10;

class Player : public godot::CharacterBody3D {
	GDCLASS(Player, godot::CharacterBody3D)

public:
	void setup(ZamaGame *game, TouchState *touch, float view_distance);

	void _unhandled_input(const godot::Ref<godot::InputEvent> &event) override;
	// Called by the game from its own physics step (keeps update order explicit).
	void step(double delta);

	void damage(float amount, const godot::Vector3 &from);
	void face(const godot::Vector3 &point);
	bool is_dead() const { return health_ <= 0.0f; }
	Stance stance() const { return stance_; }
	bool is_crouched() const { return stance_ != Stance::Stand; }
	bool is_moving() const { return godot::Vector2(get_velocity().x, get_velocity().z).length() > 0.4f; }
	bool is_sprinting() const { return sprinting_; }
	bool is_scoped() const { return weapon_ == Weapon::Rifle && rifle_state_.aim > 0.85f; }
	float health() const { return health_; }
	int medkits() const { return medkits_; }
	bool healing() const { return heal_left_ > 0; }
	// A medkit taken from a fallen soldier. Returns false when already carrying the most.
	bool add_medkit() { if (medkits_ >= MAX_MEDKITS) return false; medkits_++; return true; }
	float armor() const { return armor_; }
	// Traps: stepping into a spike pit is a short fall and certain death.
	void fall_in_trap(const godot::Vector3 &pit);
	bool fell_in_trap() const { return trap_time_ >= 0.0f; }
	// Gifts found in the houses.
	enum Boost { BOOST_DAMAGE = 0, BOOST_SPEED, BOOST_SKIN, BOOST_TRAPS, BOOST_COUNT };
	void boost(Boost b, float seconds) { boosts_[b] = std::max(boosts_[b], seconds); }
	float boost_time(int b) const { return boosts_[b]; }
	void heal_full() { health_ = max_health_; heal_left_ = 0; }
	void heal(float amount) { if (!is_dead()) health_ = std::min(max_health_, health_ + amount); }
	float max_health() const { return max_health_; }
	// Armoury upgrades and the level's kit, applied once at the start of a mission.
	struct Loadout {
		float max_health = MAX_HEALTH, start_armor = 0, damage = 1.0f, reload = 1.0f;
		int extra_mag = 0, zoom_levels = 2, grenades = 3, medkits = START_MEDKITS;
	};
	void apply_loadout(const Loadout &l);
	int grenades() const { return grenades_; }
	void add_grenades(int n) { grenades_ = std::min(max_grenades_ + 2, grenades_ + n); }
	float melee_ready() const { return melee_cooldown_; }
	// Driving: the sniper sits in a vehicle; the game moves him with it and the
	// vehicle's own camera and gun take over.
	void set_driving(bool on);
	bool driving() const { return driving_; }
	float yaw() const { return yaw_; }
	float pitch() const { return pitch_; }
	void add_look(float dyaw, float dpitch) { yaw_ += dyaw; pitch_ = std::clamp(pitch_ + dpitch, -1.2f, 0.6f); }
	void fill_armor() { armor_ = MAX_ARMOR; }
	bool add_medkits(int n);
	void refill_ammo();
	// Shooting a civilian: the sniper loses this share of his power (health and armour).
	void lose_power(float share);
	Weapon weapon() const { return weapon_; }
	bool switching() const { return switch_timer_ > 0; }
	const CarbineState &carbine() const { return guns_[gun_]; }   // the picked-up gun in use
	const CarbineState &gun_state(int i) const { return guns_[i]; }
	int gun() const { return gun_; }
	// Takes a carbine off a fallen enemy: the first unlocks the weapon, later ones
	// give its rounds; each comes with armour plates. Returns the line to show.
	godot::String take_gun(Gun g);
	godot::String take_carbine() { return take_gun(Gun::Carbine); }
	float stamina() const { return stamina_; }
	const RifleState &rifle() const { return rifle_state_; }
	int ammo() const { return rifle_state_.magazine; }
	bool reloading() const { return rifle_state_.reloading(); }
	float hurt_flash() const { return hurt_flash_; }
	float last_hit_dir() const { return hurt_dir_; }   // radians relative to view, for the HUD arrow
	godot::Vector3 eye_position() const;
	godot::Vector3 chest_position() const;
	godot::Camera3D *camera() const { return camera_; }
	// Auto-aim: the enemy the sniper is laid on (HUD marks it).
	bool auto_aim() const { return auto_aim_; }
	bool has_target() const { return target_robot_ >= 0 || target_tank_ >= 0 || target_flyer_ >= 0; }
	godot::Vector3 target_point() const { return target_point_; }
	const godot::String &target_label() const { return target_label_; }
	bool on_target() const { return locked_; }
	bool third_person() const { return third_person_; }
	// Face view: the camera in front of the sniper, looking at his face (V cycles
	// behind, face and first person). Moving and aiming work as in the other views.
	bool face_view() const { return face_cam_; }
	// Missiles: a few per mission, fired with X or the MISSILE button.
	int missiles() const { return missiles_; }
	void add_missiles(int n) { missiles_ = std::min(MAX_MISSILES, missiles_ + n); }
	// Gamepad in use most recently (HUD shows pad hints).
	bool using_gamepad() const { return using_pad_; }

	void debug_fire() { if (weapon_ == Weapon::Rifle) fire(); else fire_carbine(); }
	void debug_use_carbine() { weapon_ = Weapon::Carbine; }
	void debug_face_view() { third_person_ = true; face_view_ = true; }
	void debug_missile() { fire_missile(); }
	void debug_use_gun(int g) { gun_ = g; weapon_ = Weapon::Carbine; }
	bool god_mode = false;    // benchmark and screenshot runs
	bool autopilot = false;   // benchmark: walk and turn by itself

protected:
	static void _bind_methods() {}

private:
	struct Bullet {
		godot::Vector3 pos, vel;
		float age = 0;
		float speed = 820.0f, body_damage = 100.0f, head_damage = 150.0f;
	};
	void build_view_model();
	void build_body();
	void step_body(float delta, float speed);
	void step_camera();
	// Auto-aim.
	void scan_targets(bool skip_current);
	void scan_ground_targets(bool skip_current);
	int pick_drone(int prefer, int skip) const;
	bool refresh_target(float delta);
	bool target_alive() const;
	bool aim_solution(godot::Vector3 &dir) const;
	godot::Vector3 shot_direction();
	void fire();
	void fire_carbine();
	void switch_to(Weapon w);
	void select_gun(int g);
	void cycle_weapon(int dir);
	void build_carbine_model();
	void launch(const godot::Vector3 &dir, float speed, float body_damage, float head_damage);
	void step_bullets(float delta);
	void look(float dx, float dy);
	void set_stance(Stance s);
	godot::Vector2 sway(float t) const;

	ZamaGame *game_ = nullptr;
	TouchState *touch_ = nullptr;
	godot::Node3D *head_ = nullptr;
	godot::Camera3D *camera_ = nullptr;
	godot::Node3D *view_model_ = nullptr;   // rifle + arms, follows the camera
	godot::Node3D *rifle_ = nullptr;
	godot::MeshInstance3D *flash_ = nullptr;
	godot::Node3D *carbine_ = nullptr;
	godot::MeshInstance3D *carbine_flash_ = nullptr;
	godot::Ref<godot::CapsuleShape3D> shape_;
	godot::CollisionShape3D *shape_node_ = nullptr;

	RifleState rifle_state_;
	CarbineState guns_[GUN_COUNT];
	int gun_ = 0;
	godot::Node3D *gun_models_[GUN_COUNT] = {};
	godot::MeshInstance3D *gun_flashes_[GUN_COUNT] = {};
	godot::Node3D *body_guns_[GUN_COUNT] = {};
	godot::Node3D *body_sniper_ = nullptr;
	Weapon weapon_ = Weapon::Rifle;
	float switch_timer_ = 0, armor_ = 0;
	std::vector<Bullet> bullets_;
	Stance stance_ = Stance::Stand;
	float yaw_ = 0, pitch_ = 0, recoil_ = 0;
	float health_ = MAX_HEALTH, stamina_ = 100.0f, max_health_ = MAX_HEALTH, damage_mult_ = 1.0f;
	int grenades_ = 3, max_grenades_ = 3;
	float melee_cooldown_ = 0, grenade_cooldown_ = 0, melee_anim_ = 0;
	bool driving_ = false;
	void melee();
	void throw_grenade();
	void fire_missile();
	int missiles_ = START_MISSILES;
	float missile_cooldown_ = 0;
	float boosts_[BOOST_COUNT] = {};    // seconds left of each gift's effect
	float trap_time_ = -1.0f;           // >= 0 while falling into a pit
	godot::Vector3 trap_from_, trap_pit_;
	int medkits_ = START_MEDKITS;
	float heal_left_ = 0;   // health still to come from the medkit in use
	float since_hurt_ = 100.0f, hurt_flash_ = 0, hurt_dir_ = 0;
	float flash_timer_ = 0, eye_height_ = 1.64f, bob_ = 0, time_ = 0;
	bool sprinting_ = false, winded_ = false, scope_toggled_ = false, using_pad_ = false;
	float rshift_down_at_ = -1.0f;   // Right Shift: a quick tap toggles the scope
	bool rshift_moved_ = false;
	int wheel_ = 0;                  // mouse wheel steps since last frame
	float autopilot_time_ = 0;
	godot::Vector3 view_model_rest_;
	float step_dist_ = 0, edge_message_ = 0;
	bool was_on_floor_ = true, was_reloading_ = false;

	// Third-person body.
	bool third_person_ = true;
	bool face_view_ = false;   // the chosen view is the face view
	bool face_cam_ = false;    // the camera is in front of him this frame
	godot::Node3D *body_ = nullptr, *body_rifle_ = nullptr, *body_muzzle_ = nullptr;
	godot::MeshInstance3D *body_flash_ = nullptr;
	godot::Skeleton3D *body_sk_ = nullptr;
	godot::AnimationPlayer *body_anim_ = nullptr;
	godot::StringName body_anim_name_;
	float body_lean_ = 0;   // prone: 0 = upright, 1 = lying

	// Auto-aim.
	bool auto_aim_ = true, locked_ = false;
	float manual_look_ = 0, scan_timer_ = 0;
	int target_robot_ = -1, target_tank_ = -1, target_flyer_ = -1;
	bool target_head_ = false;
	godot::Vector3 target_point_, target_vel_, target_prev_;
	bool target_has_prev_ = false;
	godot::String target_label_;
};

} // namespace zama
