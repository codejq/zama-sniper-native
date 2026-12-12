// Procedural sound, ported from the browser game (world/src/core/audio.ts): every
// sound is synthesised from filtered noise bursts and sliding tones, so the game
// ships no audio files. One AudioStreamGenerator is filled from _process; the
// listener is the camera, so sounds are panned and fade with distance.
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

	void setup(godot::Node *parent);
	// Fills the output for this frame. `time` drives the wind.
	void update(float time);
	void set_listener(const godot::Transform3D &camera) { listener_ = camera; }
	void set_muted(bool m) { muted_ = m; }
	// Drops the engine reference before Godot shuts down.
	void clear() { playback_.unref(); voices_.clear(); }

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
	void impact(int kind);    // 0 world, 1 body, 2 headshot

	// ---- The world, at a position (panned, quieter with distance) ----
	void enemy_shot(const godot::Vector3 &at);
	void bullet_snap();
	void cannon(const godot::Vector3 &at);
	void explosion(const godot::Vector3 &at);
	void robot_alert(const godot::Vector3 &at);
	void robot_down(const godot::Vector3 &at);
	void soldier_down(const godot::Vector3 &at);
	void bark(const godot::Vector3 &at);
	void scream(const godot::Vector3 &at);
	void chatter(const godot::Vector3 &at, bool female);

	void burst(float duration, float gain, float frequency, float q = 0.8f, Filter type = Filter::Band, float delay = 0, float pan = 0, float decay = 1);
	void tone(float frequency, float duration, float gain, Wave wave = Wave::Sine, float slide_to = 0, float delay = 0, float pan = 0);

private:
	struct Biquad {
		float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
		void set(Filter type, float freq, float q, float rate);
		float run(float x) {
			float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
			x2 = x1; x1 = x; y2 = y1; y1 = y;
			return y;
		}
	};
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
	};
	float pan_of(const godot::Vector3 &at) const;
	float distance_to(const godot::Vector3 &at) const;
	void push(Voice &v, float pan);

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
};

// The one sound engine (set up by the game).
Sound &sound();

} // namespace zama
