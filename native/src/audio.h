// Procedural sound, ported from the browser game (world/src/core/audio.ts): every
// sound is synthesised, so the game ships no audio files. One AudioStreamGenerator
// is filled from _process; the listener is the camera, so sounds are panned, fade
// and dull with distance, and reach the listener at the speed of sound.
//
// Two kinds of voice: the old live ones (filtered noise bursts and sliding tones,
// used for voices, UI and the background wind) and pre-rendered one-shots for the
// action sounds (gunshots, explosions, impacts, the knife, grenades, vehicles).
// The one-shots are built once at start-up from simple physical models: a muzzle
// blast is an N-shaped pressure wave, then a decaying broadband roar and a low
// thump; an explosion adds a long rumble and falling debris. Action sounds also go
// through a small outdoor reverb and a hill echo, set per world. The wind and
// leaves stay dry and exactly as they were.
#pragma once

#include <godot_cpp/classes/audio_stream_generator_playback.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

namespace zama {

class Sound {
public:
	enum class Filter { Low, High, Band };
	enum class Wave { Sine, Triangle, Saw, Square };
	// The pre-rendered one-shots (see audio_bank.cpp).
	enum class Sfx {
		Rifle, Carbine, Smg, Shotgun, Dmr, HeavyMg,
		Bolt, MagOut, MagIn, Charge, Pump,
		BulletCrack, Explosion, Cannon, Rocket,
		ImpactFlesh, ImpactMetal, ImpactArmour, ImpactDirt, Ricochet,
		KnifeSwing, KnifeFlesh, KnifeMetal, GrenadePin, GrenadeBounce,
		Door, Starter, Crash,
		COUNT
	};
	enum class EngineKind { Jeep = 0, Bike, Truck };

	struct Biquad {
		float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
		void set(Filter type, float freq, float q, float rate);
		float run(float x) {
			float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
			x2 = x1; x1 = x; y2 = y1; y1 = y;
			return y;
		}
	};

	void setup(godot::Node *parent);
	// Fills the output for this frame. `time` drives the wind.
	void update(float time);
	void set_listener(const godot::Transform3D &camera) { listener_ = camera; }
	void set_muted(bool m) { muted_ = m; }
	// The space the action sounds ring in: reverb 0..1, echo 0..1 and the delay of
	// the first echo off the hills (seconds).
	void set_space(float reverb, float echo, float echo_delay);
	// Drops the engine reference before Godot shuts down.
	void clear() { playback_.unref(); voices_.clear(); engine_ = EngineState(); }
	// Debug: plays every action sound and a drive offline into a WAV file and prints
	// peak and loudness per sound (--sound-test=PATH). No audio device needed.
	void render_test(const godot::String &path);

	// ---- The player ----
	void rifle_shot();
	void bolt();
	void reload(float seconds);
	void dry_fire();
	void gun_shot(int gun);   // Gun: 0 carbine, 1 SMG, 2 shotgun, 3 DMR
	void footstep(float loud);
	void jump_land();
	void hurt();
	void pickup(bool important);
	// 0 the ground or a wall, 1 a body, 2 a head. metal: a robot, a tank or a depot.
	void impact(int kind, bool metal = false);
	void knife_swing();
	void knife_hit(bool metal);
	void grenade_throw();

	// ---- The world, at a position (panned, quieter, duller and later with distance) ----
	void enemy_shot(const godot::Vector3 &at);
	void bullet_snap();
	void cannon(const godot::Vector3 &at);
	void explosion(const godot::Vector3 &at);
	void rocket_launch(const godot::Vector3 &at);
	void grenade_bounce(const godot::Vector3 &at, float strength);
	void armour_hit(const godot::Vector3 &at);
	void robot_alert(const godot::Vector3 &at);
	void robot_down(const godot::Vector3 &at);
	void soldier_down(const godot::Vector3 &at);
	void bark(const godot::Vector3 &at);
	void scream(const godot::Vector3 &at);
	void chatter(const godot::Vector3 &at, bool female);

	// ---- Vehicles ----
	void vehicle_gun();
	void door();
	void starter();
	void crash(float strength);
	// The driven vehicle's engine, tyres and wind, every frame. on = false lets it die away.
	// rpm in revs per minute, load 0..1 (throttle), speed m/s, slip m/s sideways.
	void set_engine(bool on, EngineKind kind, float rpm, float load, float speed, float slip);

	void burst(float duration, float gain, float frequency, float q = 0.8f, Filter type = Filter::Band, float delay = 0, float pan = 0, float decay = 1);
	void tone(float frequency, float duration, float gain, Wave wave = Wave::Sine, float slide_to = 0, float delay = 0, float pan = 0);
	// A one-shot: gain, playback rate (pitch), pan, delay (s), low-pass cutoff (Hz,
	// 0 = none) and how much goes to the reverb and echo.
	void play(Sfx s, float gain, float pitch = 1.0f, float pan = 0, float delay = 0, float cutoff = 0, float send = 0.25f);

private:
	struct Voice {
		bool noise = true;
		int delay = 0, length = 0, age = 0;
		float gain = 0, k = 1;      // envelope: env *= k each sample, falling to 1e-4 at the end
		float env = 0;
		float pan_l = 1, pan_r = 1;
		Biquad filter;
		uint32_t seed = 1;
		Wave wave = Wave::Sine;
		float freq = 440, slide = 1, phase = 0;   // slide: per-sample frequency factor
		// One-shots.
		const std::vector<float> *sample = nullptr;
		float pos = 0, step = 1, lp_a = 1, lp_z = 0, send = 0;
	};
	struct EngineState {
		bool on = false;
		EngineKind kind = EngineKind::Jeep;
		float rpm = 900, load = 0, speed = 0, slip = 0;
		float level = 0;            // smoothed on/off
		float phase = 0, saw = 0;
		Biquad exhaust, mech, intake, gravel, roll, rush, body;
		uint32_t seed = 777;
		float jitter = 1;
	};
	struct Reverb {
		std::vector<float> comb[8], ap[4], echo_l, echo_r;
		int comb_i[8] = {}, ap_i[4] = {}, echo_i = 0;
		float comb_z[8] = {};
		float room = 0.78f, damp = 0.35f, wet = 0.3f, echo = 0.5f;
		int echo_dl = 0, echo_dr = 0;
		float echo_zl = 0, echo_zr = 0;
		void init(float rate);
		void run(float in, float &l, float &r);
	};
	float pan_of(const godot::Vector3 &at) const;
	float distance_to(const godot::Vector3 &at) const;
	void push(Voice &v, float pan);
	// A one-shot at a world position: delay by the speed of sound, air absorption and
	// distance fall-off; far sounds are mostly reverb.
	void play_at(Sfx s, const godot::Vector3 &at, float gain, float reference, float pitch = 1.0f, float send = 0.3f);
	float engine_sample(float n);
	static void build_bank(float rate);

	godot::Ref<godot::AudioStreamGeneratorPlayback> playback_;
	std::vector<Voice> voices_;
	float rate_ = 44100.0f;
	bool muted_ = false;
	godot::Transform3D listener_;
	// Wind: looped noise through a slowly wandering low-pass, plus leaf hiss.
	Biquad wind_, leaves_;
	uint32_t wind_seed_ = 12345;
	float wind_time_ = 0;
	float comp_ = 1.0f;   // gentle compressor gain
	Reverb reverb_;
	EngineState engine_;
	godot::PackedVector2Array *capture_ = nullptr;   // render_test: mix here, not to the device
	int capture_frames_ = 0;
};

// The one sound engine (set up by the game).
Sound &sound();

// The pre-rendered one-shots: a few takes of each, so repeats differ.
const std::vector<float> &sfx_take(Sound::Sfx s, int take);
int sfx_takes(Sound::Sfx s);

} // namespace zama
