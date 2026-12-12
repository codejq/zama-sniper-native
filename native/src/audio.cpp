#include "audio.h"

#include <godot_cpp/classes/audio_stream_generator.hpp>
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace godot;

namespace zama {

namespace {
constexpr float PI2 = 6.28318531f;
constexpr int MAX_VOICES = 160;
float frand() { return float(std::rand()) / float(RAND_MAX); }
inline float noise(uint32_t &s) {
	s = s * 1664525u + 1013904223u;
	return float(s >> 8) / 8388608.0f - 1.0f;
}
} // namespace

Sound &sound() {
	static Sound s;
	return s;
}

void Sound::Biquad::set(Filter type, float freq, float q, float rate) {
	freq = std::clamp(freq, 20.0f, rate * 0.45f);
	q = std::max(0.1f, q);
	float w0 = PI2 * freq / rate, c = std::cos(w0), alpha = std::sin(w0) / (2.0f * q);
	float a0 = 1.0f + alpha;
	switch (type) {
		case Filter::Low: b0 = (1 - c) * 0.5f; b1 = 1 - c; b2 = (1 - c) * 0.5f; break;
		case Filter::High: b0 = (1 + c) * 0.5f; b1 = -(1 + c); b2 = (1 + c) * 0.5f; break;
		case Filter::Band: b0 = alpha; b1 = 0; b2 = -alpha; break;
	}
	b0 /= a0; b1 /= a0; b2 /= a0;
	a1 = -2.0f * c / a0;
	a2 = (1.0f - alpha) / a0;
}

void Sound::setup(Node *parent) {
	Ref<AudioStreamGenerator> gen;
	gen.instantiate();
	gen->set_mix_rate(rate_);
	gen->set_buffer_length(0.12f);
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_name("Sound");
	player->set_stream(gen);
	player->set_process_mode(Node::PROCESS_MODE_ALWAYS);
	parent->add_child(player);
	player->play();
	playback_ = player->get_stream_playback();
	voices_.clear();
	voices_.reserve(MAX_VOICES);
	wind_.set(Filter::Low, 600.0f, 0.7f, rate_);
	leaves_.set(Filter::Band, 3200.0f, 0.9f, rate_);
}

void Sound::push(Voice &v, float pan) {
	pan = std::clamp(pan, -1.0f, 1.0f);
	// Equal-power pan.
	float a = (pan + 1.0f) * 0.25f * 3.14159265f;
	v.pan_l = std::cos(a) * 1.414f;
	v.pan_r = std::sin(a) * 1.414f;
	if (int(voices_.size()) >= MAX_VOICES) voices_.erase(voices_.begin());
	voices_.push_back(v);
}

void Sound::burst(float duration, float gain, float frequency, float q, Filter type, float delay, float pan, float decay) {
	if (gain <= 0.001f || duration <= 0) return;
	Voice v;
	v.noise = true;
	v.delay = int(delay * rate_);
	float fall = duration * decay;
	v.length = int((duration + 0.05f) * rate_);
	v.gain = gain;
	v.env = gain;
	v.k = std::exp(std::log(0.0001f / gain) / std::max(1.0f, fall * rate_));
	v.filter.set(type, frequency, type == Filter::Band ? q : std::max(0.5f, q), rate_);
	v.seed = uint32_t(std::rand()) * 2654435761u + 1u;
	push(v, pan);
}

void Sound::tone(float frequency, float duration, float gain, Wave wave, float slide_to, float delay, float pan) {
	if (gain <= 0.001f || duration <= 0) return;
	Voice v;
	v.noise = false;
	v.delay = int(delay * rate_);
	v.length = int((duration + 0.02f) * rate_);
	v.gain = gain;
	v.env = gain;
	v.k = std::exp(std::log(0.0001f / gain) / std::max(1.0f, duration * rate_));
	v.wave = wave;
	v.freq = frequency;
	v.slide = slide_to > 0 ? std::pow(slide_to / frequency, 1.0f / std::max(1.0f, duration * rate_)) : 1.0f;
	push(v, pan);
}

void Sound::update(float time) {
	if (playback_.is_null()) return;
	int frames = playback_->get_frames_available();
	if (frames <= 0) return;
	wind_time_ = time;
	// Wind colour and strength wander slowly; gusts come and go.
	float cutoff = 450.0f + std::sin(time * 0.21f) * 180.0f + std::sin(time * 0.53f) * 90.0f;
	wind_.set(Filter::Low, cutoff, 0.7f, rate_);
	float gust = 0.5f + 0.5f * std::sin(time * 0.13f) * std::sin(time * 0.31f + 1.0f);
	float wind_gain = 0.10f + 0.10f * gust;
	float leaf_gain = 0.006f + 0.012f * gust;

	PackedVector2Array out;
	out.resize(frames);
	Vector2 *w = out.ptrw();
	for (int i = 0; i < frames; i++) {
		float l = 0, r = 0;
		float n = noise(wind_seed_);
		float wv = wind_.run(n) * wind_gain + leaves_.run(n) * leaf_gain;
		l += wv;
		r += wv;
		for (Voice &v : voices_) {
			if (v.delay > 0) { v.delay--; continue; }
			if (v.age >= v.length) continue;
			float env = v.env;
			v.env *= v.k;
			float s;
			if (v.noise) {
				s = v.filter.run(noise(v.seed));
			} else {
				v.phase += v.freq / rate_;
				v.phase -= std::floor(v.phase);
				v.freq *= v.slide;
				switch (v.wave) {
					case Wave::Sine: s = std::sin(v.phase * PI2); break;
					case Wave::Triangle: s = 4.0f * std::abs(v.phase - 0.5f) - 1.0f; break;
					case Wave::Saw: s = 2.0f * v.phase - 1.0f; break;
					default: s = v.phase < 0.5f ? 1.0f : -1.0f; break;
				}
			}
			s *= env;
			l += s * v.pan_l;
			r += s * v.pan_r;
			v.age++;
		}
		// Master level and a soft compressor/limiter, like the browser game's.
		l *= 0.7f * comp_;
		r *= 0.7f * comp_;
		float peak = std::max(std::abs(l), std::abs(r));
		if (peak > 0.8f) comp_ = std::max(0.25f, comp_ * 0.995f);
		else comp_ = std::min(1.0f, comp_ + 0.00002f);
		if (muted_) l = r = 0;
		w[i] = Vector2(std::tanh(l), std::tanh(r));
	}
	playback_->push_buffer(out);
	voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const Voice &v) { return v.delay <= 0 && v.age >= v.length; }), voices_.end());
}

float Sound::pan_of(const Vector3 &at) const {
	Vector3 d = at - listener_.origin;
	float len = d.length();
	if (len < 0.01f) return 0;
	return std::clamp((d / len).dot(listener_.basis.get_column(0)), -1.0f, 1.0f) * 0.8f;
}

float Sound::distance_to(const Vector3 &at) const { return (at - listener_.origin).length(); }

// ---- The player ----

void Sound::rifle_shot() {
	burst(0.08f, 1.4f, 2600, 0.5f, Filter::High);
	burst(0.45f, 1.1f, 180, 0.6f, Filter::Low);
	tone(90, 0.35f, 0.8f, Wave::Sine, 40);
	// Rolling echo off the hills.
	for (int e = 1; e <= 3; e++) burst(0.6f, 0.25f / e, 400, 0.5f, Filter::Low, 0.35f * e, e % 2 == 0 ? -0.4f : 0.4f);
}

void Sound::bolt() {
	// The quick bolt: three clicks inside the 0.3 s cycle.
	burst(0.04f, 0.3f, 3200, 4, Filter::Band, 0.08f);
	burst(0.04f, 0.26f, 2400, 4, Filter::Band, 0.16f);
	burst(0.035f, 0.26f, 3600, 5, Filter::Band, 0.24f);
}

void Sound::reload(float seconds) {
	const float at[4] = { 0.08f, 0.33f, 0.55f, 0.85f };
	const float f[4] = { 2600, 1800, 3000, 2200 };
	for (int i = 0; i < 4; i++) burst(0.06f, 0.35f, f[i], 4, Filter::Band, at[i] * seconds);
}

void Sound::dry_fire() { burst(0.03f, 0.3f, 4200, 6); }

void Sound::gun_shot(int gun) {
	switch (gun) {
		case 0: // carbine: a short, sharp crack
			burst(0.05f, 0.9f, 3200, 0.6f, Filter::High);
			burst(0.16f, 0.6f, 420, 0.8f, Filter::Low);
			burst(0.4f, 0.08f, 400, 0.5f, Filter::Low, 0.3f, 0.3f);
			break;
		case 1: // SMG: lighter, snappier
			burst(0.035f, 0.7f, 3800, 0.6f, Filter::High);
			burst(0.1f, 0.45f, 600, 0.8f, Filter::Low);
			break;
		case 2: // shotgun: a big low boom, echo, then the pump racked
			burst(0.07f, 1.3f, 1800, 0.5f, Filter::High);
			burst(0.6f, 1.4f, 140, 0.6f, Filter::Low);
			tone(70, 0.45f, 0.9f, Wave::Sine, 35);
			for (int e = 1; e <= 2; e++) burst(0.6f, 0.25f / e, 300, 0.5f, Filter::Low, 0.35f * e, e % 2 == 0 ? -0.4f : 0.4f);
			burst(0.06f, 0.35f, 1400, 3, Filter::Band, 0.32f);
			burst(0.06f, 0.4f, 1900, 3, Filter::Band, 0.48f);
			break;
		default: // DMR: like the rifle, a little lighter
			burst(0.07f, 1.2f, 2800, 0.5f, Filter::High);
			burst(0.35f, 0.9f, 220, 0.6f, Filter::Low);
			tone(100, 0.28f, 0.6f, Wave::Sine, 45);
			for (int e = 1; e <= 2; e++) burst(0.5f, 0.2f / e, 400, 0.5f, Filter::Low, 0.35f * e, e % 2 == 0 ? -0.4f : 0.4f);
			break;
	}
}

void Sound::footstep(float loud) {
	// Grass: a soft brushed thud.
	burst(0.08f, 0.16f * loud, 1100 * (0.85f + frand() * 0.3f), 0.7f);
	burst(0.06f, 0.12f * loud, 260, 0.7f, Filter::Low);
}

void Sound::jump_land() { burst(0.12f, 0.3f, 400, 0.7f, Filter::Low); }

void Sound::hurt() {
	tone(160, 0.25f, 0.45f, Wave::Sine, 70);
	burst(0.15f, 0.3f, 300, 0.7f, Filter::Low);
}

void Sound::pickup(bool important) {
	tone(660, 0.12f, 0.2f, Wave::Triangle);
	tone(important ? 1320 : 990, 0.25f, 0.2f, Wave::Triangle, 0, 0.1f);
}

void Sound::impact(int kind) {
	if (kind == 0) {
		burst(0.12f, 0.25f, 1200, 1);
		return;
	}
	tone(kind == 2 ? 1400 : 900, 0.12f, 0.25f, Wave::Triangle, kind == 2 ? 2200 : 600);
	burst(0.1f, 0.3f, 4000, 2);
}

// ---- The world ----

void Sound::enemy_shot(const Vector3 &at) {
	float d = distance_to(at), gain = 0.9f - d / 130.0f;
	if (gain <= 0.02f) return;   // gunfire far across the valley is not heard
	float pan = pan_of(at);
	burst(0.05f, gain * 0.7f, 3000, 0.6f, Filter::High, 0, pan);
	burst(0.18f, gain * 0.6f, 500, 0.8f, Filter::Low, 0, pan);
	burst(0.45f, gain * 0.12f, 380, 0.5f, Filter::Low, 0.25f + d / 340.0f, -pan);
}

void Sound::bullet_snap() { burst(0.05f, 0.5f, 5000, 1.5f); }

void Sound::cannon(const Vector3 &at) {
	float d = distance_to(at), gain = std::max(0.15f, 1.2f - d / 150.0f), pan = pan_of(at);
	burst(0.9f, gain * 1.2f, 90, 0.5f, Filter::Low, 0, pan);
	tone(55, 0.8f, gain * 0.7f, Wave::Sine, 30, 0, pan);
}

void Sound::explosion(const Vector3 &at) {
	float d = distance_to(at), gain = std::max(0.1f, 1.3f - d / 120.0f), pan = pan_of(at);
	burst(1.2f, gain * 1.3f, 140, 0.4f, Filter::Low, 0, pan);
	burst(0.3f, gain * 0.6f, 1800, 0.5f, Filter::Band, 0, pan);
}

void Sound::robot_alert(const Vector3 &at) {
	float d = distance_to(at), gain = 0.22f - d / 400.0f;
	if (gain <= 0.02f) return;
	float pan = pan_of(at);
	tone(880, 0.12f, gain, Wave::Square, 880, 0, pan);
	tone(660, 0.18f, gain, Wave::Square, 660, 0.14f, pan);
}

void Sound::robot_down(const Vector3 &at) {
	float pan = pan_of(at);
	tone(420, 0.8f, 0.3f, Wave::Saw, 50, 0, pan);
	burst(0.4f, 0.3f, 600, 0.7f, Filter::Low, 0.5f, pan);
}

void Sound::soldier_down(const Vector3 &at) {
	float d = distance_to(at), gain = 0.35f - d / 200.0f;
	if (gain <= 0.02f) return;
	float pan = pan_of(at);
	tone(190 + frand() * 40, 0.35f, gain, Wave::Triangle, 110, 0, pan);   // a groan
	burst(0.25f, gain * 0.8f, 300, 0.7f, Filter::Low, 0.45f, pan);         // falling
}

void Sound::bark(const Vector3 &at) {
	float d = distance_to(at), gain = 0.45f - d / 100.0f;
	if (gain <= 0.02f) return;
	float pan = pan_of(at);
	for (float delay : { 0.0f, 0.22f }) {
		tone(520, 0.1f, gain * 0.5f, Wave::Saw, 300, delay, pan);
		burst(0.08f, gain * 0.4f, 900, 2, Filter::Band, delay, pan);
	}
}

void Sound::scream(const Vector3 &at) {
	float d = distance_to(at), gain = 0.45f - d / 70.0f;
	if (gain <= 0.02f) return;
	tone(700 + frand() * 300, 0.6f, gain, Wave::Triangle, 1100, 0, pan_of(at));
}

// People talking: a murmur of voiced syllables with a little breath between them.
void Sound::chatter(const Vector3 &at, bool female) {
	float d = distance_to(at), gain = 0.16f * (1.0f - d / 24.0f);
	if (gain <= 0.01f) return;
	float pan = pan_of(at);
	float base = female ? 210.0f + frand() * 40.0f : 120.0f + frand() * 30.0f;
	float t = 0;
	int syllables = 3 + std::rand() % 5;
	for (int i = 0; i < syllables; i++) {
		float len = 0.08f + frand() * 0.1f;
		float f = base * (0.9f + frand() * 0.3f);
		float to = f * (frand() < 0.5f ? 0.85f : 1.12f);
		tone(f, len, gain, Wave::Triangle, to, t, pan);
		tone(f * 2.0f, len * 0.8f, gain * 0.3f, Wave::Sine, to * 2.0f, t, pan);             // brighter overtone
		burst(len, gain * 0.5f, 700 + frand() * 900, 3, Filter::Band, t, pan);                  // vowel colour
		if (frand() < 0.4f) burst(0.04f, gain * 0.5f, 2500 + frand() * 2000, 2, Filter::Band, t, pan);   // consonant
		t += len + 0.03f + (frand() < 0.25f ? 0.15f : 0.0f);
	}
}

} // namespace zama
