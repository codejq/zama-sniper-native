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
	build_bank(rate_);
	reverb_.init(rate_);
	engine_ = EngineState();
}

// ---- Reverb and echo for the action sounds ----
// A small Schroeder reverb (8 damped combs, 4 all-passes, as in Freeverb) for the
// air around the shot, and a stereo hill echo: a long low-passed delay with a
// little feedback, so a rifle shot rolls away across the valley.

void Sound::Reverb::init(float rate) {
	const int combs[8] = { 1116, 1188, 1277, 1356, 1139, 1211, 1300, 1379 };   // 4 left, 4 right
	const int aps[4] = { 556, 441, 579, 464 };
	float k = rate / 44100.0f;
	for (int i = 0; i < 8; i++) { comb[i].assign(size_t(combs[i] * k), 0.0f); comb_i[i] = 0; comb_z[i] = 0; }
	for (int i = 0; i < 4; i++) { ap[i].assign(size_t(aps[i] * k), 0.0f); ap_i[i] = 0; }
	echo_l.assign(size_t(rate * 1.6f), 0.0f);
	echo_r.assign(size_t(rate * 1.6f), 0.0f);
	echo_i = 0;
	if (echo_dl <= 0) { echo_dl = int(rate * 0.42f); echo_dr = int(rate * 0.57f); }
}

void Sound::Reverb::run(float in, float &l, float &r) {
	if (comb[0].empty()) return;
	float x = in * 0.015f;
	float out[2] = { 0, 0 };
	for (int c = 0; c < 8; c++) {
		std::vector<float> &b = comb[c];
		float y = b[comb_i[c]];
		comb_z[c] = y * (1.0f - damp) + comb_z[c] * damp;
		b[comb_i[c]] = x + comb_z[c] * room;
		if (++comb_i[c] >= int(b.size())) comb_i[c] = 0;
		out[c / 4] += y;
	}
	for (int side = 0; side < 2; side++) {
		for (int a = side * 2; a < side * 2 + 2; a++) {
			std::vector<float> &b = ap[a];
			float bo = b[ap_i[a]];
			float y = -out[side] + bo;
			b[ap_i[a]] = out[side] + bo * 0.5f;
			if (++ap_i[a] >= int(b.size())) ap_i[a] = 0;
			out[side] = y;
		}
	}
	// Hill echo: each repeat duller and quieter, bouncing between the sides.
	int n = int(echo_l.size());
	int il = echo_i - echo_dl, ir = echo_i - echo_dr;
	if (il < 0) il += n;
	if (ir < 0) ir += n;
	float el = echo_l[il], er = echo_r[ir];
	echo_zl += (el - echo_zl) * 0.25f;
	echo_zr += (er - echo_zr) * 0.25f;
	echo_l[echo_i] = in * 0.5f + echo_zr * 0.38f;
	echo_r[echo_i] = in * 0.5f + echo_zl * 0.38f;
	if (++echo_i >= n) echo_i = 0;
	l += out[0] * wet + echo_zl * echo;
	r += out[1] * wet + echo_zr * echo;
}

void Sound::set_space(float reverb, float echo, float echo_delay) {
	reverb_.room = 0.70f + 0.18f * std::clamp(reverb, 0.0f, 1.0f);
	reverb_.wet = 0.18f + 0.3f * std::clamp(reverb, 0.0f, 1.0f);
	reverb_.echo = 0.55f * std::clamp(echo, 0.0f, 1.0f);
	echo_delay = std::clamp(echo_delay, 0.12f, 0.9f);
	reverb_.echo_dl = int(rate_ * echo_delay);
	reverb_.echo_dr = int(rate_ * echo_delay * 1.37f);
}

void Sound::play(Sfx s, float gain, float pitch, float pan, float delay, float cutoff, float send) {
	if (gain <= 0.001f) return;
	Voice v;
	v.noise = false;
	v.sample = &sfx_take(s, std::rand() % sfx_takes(s));
	if (v.sample->size() < 2) return;
	v.delay = int(delay * rate_);
	v.gain = gain;
	v.step = std::max(0.25f, pitch);
	v.length = int(float(v.sample->size()) / v.step) + 1;
	v.lp_a = cutoff > 0 ? 1.0f - std::exp(-PI2 * std::min(cutoff, rate_ * 0.45f) / rate_) : 1.0f;
	v.send = send;
	push(v, pan);
}

void Sound::play_at(Sfx s, const Vector3 &at, float gain, float reference, float pitch, float send) {
	float d = distance_to(at);
	float g = gain / (1.0f + std::max(0.0f, d - 2.0f) / reference);
	if (g < 0.004f) return;
	// Air soaks up the high end: a far shot is a dull thud, a near one a crack.
	float cutoff = d < 6.0f ? 0.0f : std::clamp(18000.0f * std::exp(-d / 70.0f), 500.0f, 18000.0f);
	float delay = std::min(0.7f, d / 343.0f);
	float wet = std::clamp(send + d / 220.0f, 0.0f, 0.9f);
	play(s, g, pitch, pan_of(at), delay, cutoff, wet);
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
	if (playback_.is_null() && !capture_) return;
	int frames = capture_ ? capture_frames_ : playback_->get_frames_available();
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
	const bool engine_live = engine_.on || engine_.level > 0.0005f;
	if (engine_live) {
		// Filters follow the revs once a buffer: the exhaust note rises with rpm.
		EngineState &e = engine_;
		float rn = std::clamp((e.rpm - 700.0f) / 5000.0f, 0.0f, 1.0f);
		float base = e.kind == EngineKind::Truck ? 70.0f : (e.kind == EngineKind::Bike ? 140.0f : 95.0f);
		e.exhaust.set(Filter::Band, base * (1.0f + rn * 1.6f), e.kind == EngineKind::Truck ? 2.2f : 3.0f, rate_);
		e.body.set(Filter::Low, base * 3.0f * (1.0f + rn * 1.4f), 0.8f, rate_);
		e.mech.set(Filter::Band, e.kind == EngineKind::Truck ? 520.0f : 760.0f * (1.0f + rn * 0.5f), 1.6f, rate_);
		e.intake.set(Filter::Band, 1400.0f + rn * 1600.0f, 0.8f, rate_);
		e.gravel.set(Filter::Band, 900.0f, 0.6f, rate_);
		e.roll.set(Filter::Low, 160.0f + e.speed * 6.0f, 0.7f, rate_);
		e.rush.set(Filter::Band, 700.0f + e.speed * 25.0f, 0.5f, rate_);
	}
	for (int i = 0; i < frames; i++) {
		float l = 0, r = 0;
		float n = noise(wind_seed_);
		float wv = wind_.run(n) * wind_gain + leaves_.run(n) * leaf_gain;
		l += wv;
		r += wv;
		float send = 0;
		if (engine_live) {
			float es = engine_sample(noise(engine_.seed));
			l += es;
			r += es;
		}
		for (Voice &v : voices_) {
			if (v.delay > 0) { v.delay--; continue; }
			if (v.age >= v.length) continue;
			if (v.sample) {
				const std::vector<float> &d = *v.sample;
				int i0 = int(v.pos);
				if (i0 + 1 >= int(d.size())) { v.age = v.length; continue; }
				float f = v.pos - float(i0);
				float s = d[i0] + (d[i0 + 1] - d[i0]) * f;
				v.pos += v.step;
				v.lp_z += (s - v.lp_z) * v.lp_a;
				s = v.lp_z * v.gain;
				l += s * v.pan_l;
				r += s * v.pan_r;
				send += s * v.send;
				v.age++;
				continue;
			}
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
		reverb_.run(send, l, r);
		// Master level and a soft compressor/limiter, like the browser game's.
		l *= 0.7f * comp_;
		r *= 0.7f * comp_;
		float peak = std::max(std::abs(l), std::abs(r));
		if (peak > 0.8f) comp_ = std::max(0.25f, comp_ * 0.995f);
		else comp_ = std::min(1.0f, comp_ + 0.00002f);
		if (muted_) l = r = 0;
		w[i] = Vector2(std::tanh(l), std::tanh(r));
	}
	if (capture_) capture_->append_array(out);
	else playback_->push_buffer(out);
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
// Small random pitch and level changes keep repeated shots from sounding canned.

namespace {
float vary(float amount) { return 1.0f + (frand() * 2.0f - 1.0f) * amount; }
} // namespace

void Sound::rifle_shot() {
	play(Sfx::Rifle, 1.0f * vary(0.05f), vary(0.03f), 0, 0, 0, 0.55f);
}

void Sound::bolt() { play(Sfx::Bolt, 0.42f, vary(0.03f), 0.15f, 0.12f, 0, 0.05f); }

void Sound::reload(float seconds) {
	play(Sfx::MagOut, 0.4f, vary(0.03f), 0.2f, 0.1f * seconds, 0, 0.04f);
	play(Sfx::MagIn, 0.5f, vary(0.03f), 0.2f, 0.55f * seconds, 0, 0.04f);
	play(Sfx::Charge, 0.45f, vary(0.03f), 0.15f, 0.8f * seconds, 0, 0.04f);
}

void Sound::dry_fire() { burst(0.03f, 0.3f, 4200, 6); }

void Sound::gun_shot(int gun) {
	switch (gun) {
		case 0: play(Sfx::Carbine, 0.85f * vary(0.06f), vary(0.03f), 0, 0, 0, 0.45f); break;
		case 1: play(Sfx::Smg, 0.7f * vary(0.08f), vary(0.04f), 0, 0, 0, 0.35f); break;
		case 2:
			play(Sfx::Shotgun, 1.0f * vary(0.05f), vary(0.03f), 0, 0, 0, 0.55f);
			play(Sfx::Pump, 0.45f, vary(0.03f), 0.1f, 0.34f, 0, 0.05f);
			break;
		default: play(Sfx::Dmr, 0.95f * vary(0.05f), vary(0.03f), 0, 0, 0, 0.5f); break;
	}
}

void Sound::knife_swing() { play(Sfx::KnifeSwing, 0.35f * vary(0.1f), vary(0.08f), 0.1f, 0, 0, 0.02f); }

void Sound::knife_hit(bool metal) { play(metal ? Sfx::KnifeMetal : Sfx::KnifeFlesh, 0.6f, vary(0.05f), 0, 0, 0, 0.05f); }

void Sound::grenade_throw() { play(Sfx::GrenadePin, 0.4f, vary(0.04f), 0.2f, 0, 0, 0.03f); }

void Sound::vehicle_gun() { play(Sfx::HeavyMg, 0.8f * vary(0.06f), vary(0.04f), 0, 0, 0, 0.45f); }

void Sound::door() { play(Sfx::Door, 0.5f, vary(0.04f), -0.2f, 0, 0, 0.05f); }

void Sound::starter() { play(Sfx::Starter, 0.35f, vary(0.03f), 0, 0.12f, 0, 0.02f); }

void Sound::crash(float strength) {
	float k = std::clamp(strength, 0.2f, 1.5f);
	play(Sfx::Crash, 0.55f * k, vary(0.06f) * (1.1f - 0.15f * k), 0, 0, 0, 0.25f);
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

void Sound::impact(int kind, bool metal) {
	if (kind == 0) {
		play(Sfx::ImpactDirt, 0.32f * vary(0.15f), vary(0.08f), 0, 0, 0, 0.12f);
		if (frand() < 0.22f) play(Sfx::Ricochet, 0.22f, vary(0.1f), frand() * 1.4f - 0.7f, 0.01f, 0, 0.25f);
		return;
	}
	// The hit is heard where the round lands, but kept close (it is the feedback that
	// the shot connected).
	if (metal) play(Sfx::ImpactMetal, (kind == 2 ? 0.55f : 0.45f) * vary(0.1f), (kind == 2 ? 1.15f : 1.0f) * vary(0.06f), 0, 0.02f, 0, 0.15f);
	else play(Sfx::ImpactFlesh, (kind == 2 ? 0.6f : 0.5f) * vary(0.1f), (kind == 2 ? 1.2f : 1.0f) * vary(0.06f), 0, 0.02f, 0, 0.08f);
	if (kind == 2) burst(0.012f, 0.25f, 3800, 1.5f, Filter::High, 0.02f);   // the sharper smack of a headshot
}

// ---- The world ----

void Sound::enemy_shot(const Vector3 &at) {
	if (distance_to(at) > 260.0f) return;   // gunfire far across the valley is not heard
	play_at(Sfx::Carbine, at, 0.9f, 14.0f, vary(0.05f), 0.4f);
}

void Sound::bullet_snap() { play(Sfx::BulletCrack, 0.55f * vary(0.15f), vary(0.08f), frand() * 1.2f - 0.6f, 0, 0, 0.05f); }

void Sound::cannon(const Vector3 &at) { play_at(Sfx::Cannon, at, 1.1f, 25.0f, vary(0.04f), 0.5f); }

void Sound::explosion(const Vector3 &at) { play_at(Sfx::Explosion, at, 1.2f, 22.0f, vary(0.06f), 0.55f); }

void Sound::rocket_launch(const Vector3 &at) { play_at(Sfx::Rocket, at, 0.8f, 18.0f, vary(0.05f), 0.4f); }

void Sound::grenade_bounce(const Vector3 &at, float strength) {
	play_at(Sfx::GrenadeBounce, at, 0.45f * std::clamp(strength, 0.1f, 1.0f), 6.0f, vary(0.08f), 0.1f);
}

void Sound::armour_hit(const Vector3 &at) { play_at(Sfx::ImpactArmour, at, 0.7f, 20.0f, vary(0.05f), 0.25f); }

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
	play_at(Sfx::ImpactArmour, at, 0.35f, 12.0f, 0.75f * vary(0.05f), 0.2f);   // the frame hits the ground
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

// ---- Vehicles ----
// The engine is modelled as its firing pulses: each cylinder firing is a kick into
// two resonances (the exhaust pipe and the block), so the note is lumpy, rises and
// hardens with revs and load, and a gear change drops it. Under it: tyres rolling,
// gravel when the tyres slide, and the wind of speed.

void Sound::set_engine(bool on, EngineKind kind, float rpm, float load, float speed, float slip) {
	engine_.on = on;
	if (on) {
		engine_.kind = kind;
		engine_.rpm = rpm;
		engine_.load = std::clamp(load, 0.0f, 1.0f);
		engine_.speed = std::abs(speed);
		engine_.slip = std::abs(slip);
	} else {
		engine_.rpm = std::max(0.0f, engine_.rpm - 40.0f);
		engine_.load = 0;
		engine_.speed *= 0.95f;
		engine_.slip = 0;
	}
}

float Sound::engine_sample(float n) {
	EngineState &e = engine_;
	float target = e.on && !muted_ ? 1.0f : 0.0f;
	e.level += (target - e.level) * (target > e.level ? 0.00012f : 0.00006f);
	if (e.level < 0.0005f && !e.on) return 0.0f;
	int cylinders = e.kind == EngineKind::Bike ? 1 : (e.kind == EngineKind::Truck ? 6 : 4);
	float fire = std::max(1.0f, e.rpm / 60.0f * float(cylinders) * 0.5f);
	float kick = 0;
	e.phase += fire / rate_;
	if (e.phase >= 1.0f) {
		e.phase -= 1.0f;
		// Each firing a little different; a diesel knocks harder and more unevenly.
		float rough = e.kind == EngineKind::Truck ? 0.35f : (e.kind == EngineKind::Bike ? 0.25f : 0.15f);
		e.jitter = 1.0f + (frand() * 2.0f - 1.0f) * rough;
		kick = (0.45f + 0.55f * e.load) * e.jitter * 60.0f;
	}
	e.saw = e.phase * 2.0f - 1.0f;
	float rn = std::clamp((e.rpm - 700.0f) / 5000.0f, 0.0f, 1.0f);
	float ex = e.exhaust.run(kick + n * 0.6f * e.load);
	float mech = e.mech.run(kick * 0.4f + n * 0.25f) * (0.3f + rn);
	float body = e.body.run(e.saw * e.jitter) * (0.25f + 0.25f * e.load);
	float intake = e.intake.run(n) * e.load * (0.15f + rn * 0.5f);
	float engine = (ex * 0.55f + mech * 0.18f + body * 0.5f + intake * 0.4f) * (0.55f + 0.45f * e.load);
	// Tyres and air.
	float sp = std::min(1.0f, e.speed / 28.0f);
	float roll = e.roll.run(n) * sp * 1.2f;
	float slide = std::min(1.0f, e.slip / 6.0f);
	float gravel = e.gravel.run(n * (0.6f + 0.8f * (frand() < 0.08f ? 1.0f : 0.0f))) * slide * 0.9f;
	float rush = e.rush.run(n) * sp * sp * 0.25f;
	return (engine * 0.32f + roll + gravel + rush) * e.level;
}

} // namespace zama
