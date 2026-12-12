// The action sounds, rendered once at start-up from simple physical models.
// Nothing here is recorded or downloaded: every sample is synthesised below, so
// the game still ships no audio files.
//
// A gunshot is built the way it sounds outdoors from behind the gun:
//   - the muzzle blast: an N-shaped pressure wave a millisecond or two long,
//   - a broadband roar of hot gas that dies in a few hundredths of a second,
//   - a low thump (the chest punch), sliding down in pitch,
//   - a short tail of low rumble; the reverb and hill echo add the rest live.
// Explosions add a long rolling rumble and debris pattering down. Metal hits ring
// with inharmonic partials; flesh hits are dull low thuds with a wet click.
#include "audio.h"

#include <algorithm>
#include <cmath>

namespace zama {

namespace {

constexpr float PI2 = 6.28318531f;
using Sfx = Sound::Sfx;
using Filter = Sound::Filter;
constexpr int TAKES = 3;

std::vector<float> g_bank[int(Sfx::COUNT)][TAKES];
bool g_built = false;

struct Rand {
	uint32_t s;
	explicit Rand(uint32_t seed) : s(seed * 2654435761u + 12345u) {}
	float noise() { s = s * 1664525u + 1013904223u; return float(s >> 8) / 8388608.0f - 1.0f; }
	float uni() { return (noise() + 1.0f) * 0.5f; }
	float range(float a, float b) { return a + (b - a) * uni(); }
};

// A sample being built: t in seconds, mixing helpers.
struct Buf {
	std::vector<float> d;
	float rate;
	Buf(float seconds, float r) : d(size_t(seconds * r), 0.0f), rate(r) {}
	int n() const { return int(d.size()); }
	int at(float t) const { return std::clamp(int(t * rate), 0, n()); }

	// The N-wave of a supersonic pressure front: up, then a linear fall through zero.
	void nwave(float t0, float ms, float amp) {
		int a = at(t0), len = std::max(2, int(ms * 0.001f * rate));
		for (int i = 0; i < len && a + i < n(); i++) d[a + i] += amp * (1.0f - 2.0f * float(i) / float(len));
	}
	// Filtered noise with an attack and exponential decay. hold: seconds at full level first.
	void noise(Rand &r, float t0, float dur, float amp, Filter type, float freq, float q, float attack, float tau, float hold = 0) {
		Sound::Biquad f;
		f.set(type, freq, q, rate);
		Sound::Biquad f2;
		f2.set(type, freq, q, rate);
		int a = at(t0), len = int(dur * rate);
		for (int i = 0; i < len && a + i < n(); i++) {
			float t = float(i) / rate;
			float env = (attack > 0 ? 1.0f - std::exp(-t / attack) : 1.0f) * (t < hold ? 1.0f : std::exp(-(t - hold) / tau));
			d[a + i] += f2.run(f.run(r.noise())) * env * amp;   // 4th order: steeper, more natural
		}
	}
	// Band noise whose centre slides from f0 to f1 (whooshes, whizzes), with a bell envelope.
	void sweep(Rand &r, float t0, float dur, float amp, float f0, float fmid, float f1, float q) {
		Sound::Biquad f;
		int a = at(t0), len = int(dur * rate);
		for (int i = 0; i < len && a + i < n(); i++) {
			float k = float(i) / float(len);
			float freq = k < 0.5f ? f0 + (fmid - f0) * (k * 2.0f) : fmid + (f1 - fmid) * ((k - 0.5f) * 2.0f);
			if ((i & 31) == 0) f.set(Filter::Band, freq, q, rate);
			float env = std::sin(3.14159f * k);
			d[a + i] += f.run(r.noise()) * env * env * amp;
		}
	}
	// A sine that glides exponentially from f0 to f1, with attack and decay.
	void thump(float t0, float dur, float amp, float f0, float f1, float attack, float tau) {
		int a = at(t0), len = int(dur * rate);
		float ph = 0;
		for (int i = 0; i < len && a + i < n(); i++) {
			float t = float(i) / rate;
			float f = f1 + (f0 - f1) * std::exp(-t / (tau * 0.6f));
			ph += f / rate;
			float env = (1.0f - std::exp(-t / attack)) * std::exp(-t / tau);
			d[a + i] += std::sin(ph * PI2) * env * amp;
		}
	}
	// Inharmonic ringing partials (struck metal).
	void ring(Rand &r, float t0, float amp, float base, const float *ratios, int count, float tau) {
		for (int p = 0; p < count; p++) {
			float f = base * ratios[p] * r.range(0.985f, 1.015f);
			float ta = tau / (1.0f + 0.6f * p);
			float pa = amp / (1.0f + 0.5f * p) * r.range(0.6f, 1.0f);
			int a = at(t0), len = int(ta * 6.0f * rate);
			float ph = r.uni();
			for (int i = 0; i < len && a + i < n(); i++) {
				float t = float(i) / rate;
				ph += f / rate;
				d[a + i] += std::sin(ph * PI2) * pa * std::exp(-t / ta) * (1.0f - std::exp(-t / 0.0004f));
			}
		}
	}
	// A short mechanical click (bolt, latch): a tiny pulse and a bright metallic tick.
	void click(Rand &r, float t0, float amp, float freq) {
		nwave(t0, 0.25f, amp * 0.6f);
		noise(r, t0, 0.03f, amp * 1.5f, Filter::Band, freq, 3.0f, 0.0002f, 0.004f);
		const float ratios[3] = { 1.0f, 1.73f, 2.41f };
		ring(r, t0, amp * 0.25f, freq * 0.9f, ratios, 3, 0.012f);
	}
	// Metal sliding on metal.
	void scrape(Rand &r, float t0, float dur, float amp, float freq) {
		int a = at(t0), len = int(dur * rate);
		Sound::Biquad f;
		f.set(Filter::Band, freq, 2.5f, rate);
		for (int i = 0; i < len && a + i < n(); i++) {
			float k = float(i) / float(len);
			float grit = 0.6f + 0.4f * r.uni();
			d[a + i] += f.run(r.noise()) * amp * std::sin(3.14159f * k) * grit;
		}
	}
	void normalize(float peak = 0.95f) {
		float m = 1e-6f;
		for (float v : d) m = std::max(m, std::abs(v));
		float k = peak / m;
		for (float &v : d) v *= k;
		// Fade the last few milliseconds so nothing clicks off.
		int fade = std::min(n(), int(0.01f * rate));
		for (int i = 0; i < fade; i++) d[n() - 1 - i] *= float(i) / float(fade);
	}
};

struct GunModel {
	float crack_ms, crack;       // muzzle blast N-wave
	float hi, hi_cut, hi_tau;    // broadband roar
	float body, body_cut, body_tau;
	float thump, f0, f1, thump_tau;
	float tail, tail_cut, tail_tau;
	float len;
};

std::vector<float> gun(const GunModel &g, float rate, uint32_t seed) {
	Rand r(seed);
	Buf b(g.len, rate);
	float j = r.range(0.92f, 1.08f);   // each take a little different
	b.nwave(0, g.crack_ms * j, g.crack);
	b.noise(r, 0, 0.25f, g.hi, Filter::High, g.hi_cut * j, 0.7f, 0.0002f, g.hi_tau);
	b.noise(r, 0, 0.5f, g.body, Filter::Low, g.body_cut * j, 0.8f, 0.0006f, g.body_tau);
	b.thump(0, 0.6f, g.thump, g.f0 * j, g.f1 * j, 0.002f, g.thump_tau);
	b.noise(r, 0.004f, g.len - 0.01f, g.tail, Filter::Low, g.tail_cut, 0.7f, 0.02f, g.tail_tau);
	b.normalize();
	return std::move(b.d);
}

std::vector<float> build(Sfx s, float rate, uint32_t seed) {
	Rand r(seed + uint32_t(s) * 977u);
	switch (s) {
		//                       crack       roar              body              thump                 tail               len
		case Sfx::Rifle:   return gun({ 1.6f, 1.0f, 0.9f, 2500, 0.014f, 3.2f, 900, 0.07f, 0.75f, 70, 38, 0.10f, 1.4f, 420, 0.32f, 1.3f }, rate, seed);
		case Sfx::Dmr:     return gun({ 1.4f, 1.0f, 0.9f, 2800, 0.012f, 2.8f, 1100, 0.06f, 0.6f, 78, 42, 0.08f, 1.2f, 480, 0.26f, 1.1f }, rate, seed);
		case Sfx::Carbine: return gun({ 1.1f, 1.0f, 1.0f, 3200, 0.009f, 2.4f, 1500, 0.04f, 0.4f, 95, 55, 0.05f, 0.9f, 600, 0.18f, 0.8f }, rate, seed);
		case Sfx::Smg:     return gun({ 0.8f, 0.9f, 1.0f, 3600, 0.007f, 2.0f, 1800, 0.03f, 0.28f, 110, 70, 0.035f, 0.6f, 700, 0.12f, 0.55f }, rate, seed);
		case Sfx::Shotgun: return gun({ 2.2f, 1.0f, 0.8f, 1800, 0.018f, 4.0f, 650, 0.10f, 1.0f, 52, 30, 0.14f, 1.8f, 320, 0.42f, 1.6f }, rate, seed);
		case Sfx::HeavyMg: return gun({ 1.8f, 1.0f, 0.8f, 2200, 0.013f, 3.4f, 800, 0.06f, 0.9f, 58, 34, 0.08f, 1.0f, 380, 0.16f, 0.8f }, rate, seed);
		case Sfx::Bolt: {
			Buf b(0.4f, rate);
			b.click(r, 0.0f, 0.5f, 2600);                 // handle up
			b.scrape(r, 0.05f, 0.08f, 0.35f, 1700);       // bolt back
			b.click(r, 0.13f, 0.8f, 2100);                // hits the stop, case ejects
			b.noise(r, 0.13f, 0.08f, 1.2f, Filter::Low, 500, 0.8f, 0.001f, 0.012f);
			b.scrape(r, 0.17f, 0.07f, 0.35f, 1900);       // forward, chambers a round
			b.click(r, 0.245f, 0.9f, 2300);
			b.click(r, 0.29f, 0.5f, 3000);                // handle down
			b.normalize(0.8f);
			return std::move(b.d);
		}
		case Sfx::MagOut: {
			Buf b(0.25f, rate);
			b.click(r, 0.0f, 0.7f, 2400);                 // release
			b.scrape(r, 0.02f, 0.09f, 0.4f, 1300);        // slides out
			b.noise(r, 0.11f, 0.08f, 0.8f, Filter::Low, 700, 0.8f, 0.001f, 0.015f);
			b.normalize(0.7f);
			return std::move(b.d);
		}
		case Sfx::MagIn: {
			Buf b(0.25f, rate);
			b.scrape(r, 0.0f, 0.06f, 0.35f, 1400);
			b.click(r, 0.06f, 1.0f, 1900);                // seats with a solid clack
			b.noise(r, 0.06f, 0.1f, 1.4f, Filter::Low, 400, 0.8f, 0.001f, 0.02f);
			b.normalize(0.8f);
			return std::move(b.d);
		}
		case Sfx::Charge: {
			Buf b(0.3f, rate);
			b.scrape(r, 0.0f, 0.07f, 0.4f, 1800);         // pulled back
			b.click(r, 0.07f, 0.6f, 2500);
			b.scrape(r, 0.1f, 0.04f, 0.3f, 2100);         // springs forward
			b.click(r, 0.14f, 1.0f, 2000);
			b.noise(r, 0.14f, 0.06f, 0.9f, Filter::Low, 600, 0.8f, 0.001f, 0.012f);
			b.normalize(0.8f);
			return std::move(b.d);
		}
		case Sfx::Pump: {
			Buf b(0.3f, rate);
			b.scrape(r, 0.0f, 0.07f, 0.5f, 1200);         // back
			b.click(r, 0.07f, 0.9f, 1500);
			b.noise(r, 0.07f, 0.06f, 1.2f, Filter::Low, 450, 0.8f, 0.001f, 0.015f);
			b.scrape(r, 0.12f, 0.06f, 0.5f, 1400);        // forward
			b.click(r, 0.18f, 1.0f, 1700);
			b.noise(r, 0.18f, 0.06f, 1.2f, Filter::Low, 500, 0.8f, 0.001f, 0.015f);
			b.normalize(0.85f);
			return std::move(b.d);
		}
		case Sfx::BulletCrack: {
			// A supersonic round passing close: a sharp crack, then the whizz falling in pitch.
			Buf b(0.35f, rate);
			b.nwave(0, 0.5f, 1.0f);
			b.noise(r, 0, 0.05f, 0.8f, Filter::High, 4000, 0.7f, 0.0001f, 0.004f);
			b.sweep(r, 0.004f, 0.2f, 0.9f, 5200, 3200, 1400, 3.5f);
			b.normalize(0.9f);
			return std::move(b.d);
		}
		case Sfx::Explosion: {
			Buf b(3.4f, rate);
			b.nwave(0, 4.0f * r.range(0.9f, 1.1f), 1.0f);
			b.noise(r, 0, 0.3f, 1.4f, Filter::High, 300, 0.7f, 0.0003f, 0.035f);
			b.noise(r, 0, 2.5f, 9.0f, Filter::Low, 140, 0.7f, 0.004f, 0.45f);            // the boom
			b.thump(0, 1.5f, 1.0f, 46, 22, 0.004f, 0.45f);                               // chest punch
			b.noise(r, 0.05f, 3.3f, 8.0f, Filter::Low, 70, 0.9f, 0.08f, 0.9f);           // rolling rumble
			// Debris and dirt falling back: dense at first, then a few late pieces.
			for (int k = 0; k < 70; k++) {
				float t = 0.15f + std::pow(r.uni(), 1.7f) * 2.4f;
				float a = 0.35f * (1.0f - t / 2.8f) * r.range(0.2f, 1.0f);
				b.noise(r, t, 0.06f, a * 3.0f, Filter::Band, r.range(700, 4200), 2.0f, 0.0004f, r.range(0.006f, 0.02f));
			}
			b.normalize();
			return std::move(b.d);
		}
		case Sfx::Cannon: {
			Buf b(2.4f, rate);
			b.nwave(0, 3.0f, 1.0f);
			b.noise(r, 0, 0.3f, 1.2f, Filter::High, 400, 0.7f, 0.0003f, 0.025f);
			b.noise(r, 0, 1.8f, 8.0f, Filter::Low, 190, 0.7f, 0.003f, 0.3f);
			b.thump(0, 1.0f, 0.9f, 62, 34, 0.003f, 0.28f);
			const float ratios[4] = { 1.0f, 2.19f, 3.38f, 5.1f };
			b.ring(r, 0.002f, 0.12f, 185, ratios, 4, 0.35f);                            // the barrel rings
			b.noise(r, 0.04f, 2.3f, 5.0f, Filter::Low, 80, 0.9f, 0.06f, 0.7f);
			b.normalize();
			return std::move(b.d);
		}
		case Sfx::Rocket: {
			Buf b(1.8f, rate);
			b.nwave(0, 1.5f, 0.6f);
			b.noise(r, 0, 1.7f, 0.9f, Filter::Band, 1600, 0.5f, 0.02f, 0.55f, 0.15f);   // motor hiss
			b.noise(r, 0, 1.7f, 4.0f, Filter::Low, 260, 0.7f, 0.02f, 0.5f, 0.1f);       // roar
			b.normalize(0.9f);
			return std::move(b.d);
		}
		case Sfx::ImpactFlesh: {
			Buf b(0.3f, rate);
			b.noise(r, 0, 0.2f, 6.0f, Filter::Low, 320, 0.8f, 0.0008f, 0.03f);
			b.thump(0, 0.2f, 0.5f, 130, 60, 0.001f, 0.04f);
			b.noise(r, 0.002f, 0.08f, 1.0f, Filter::Band, r.range(900, 1300), 3.0f, 0.0005f, 0.018f);
			b.normalize(0.9f);
			return std::move(b.d);
		}
		case Sfx::ImpactMetal: {
			Buf b(0.5f, rate);
			b.nwave(0, 0.3f, 0.7f);
			const float ratios[5] = { 1.0f, 1.59f, 2.14f, 2.76f, 3.91f };
			b.ring(r, 0, 0.6f, r.range(650, 1100), ratios, 5, 0.12f);
			b.noise(r, 0, 0.06f, 0.8f, Filter::High, 3500, 0.7f, 0.0001f, 0.01f);      // spark crackle
			b.noise(r, 0, 0.15f, 2.0f, Filter::Low, 500, 0.8f, 0.0005f, 0.02f);
			b.normalize(0.9f);
			return std::move(b.d);
		}
		case Sfx::ImpactArmour: {
			Buf b(1.0f, rate);
			b.nwave(0, 0.5f, 0.8f);
			const float ratios[5] = { 1.0f, 1.47f, 2.09f, 2.92f, 4.2f };
			b.ring(r, 0, 0.5f, r.range(240, 330), ratios, 5, 0.32f);
			b.noise(r, 0, 0.3f, 4.0f, Filter::Low, 260, 0.8f, 0.0008f, 0.05f);
			b.noise(r, 0, 0.08f, 0.7f, Filter::High, 3000, 0.7f, 0.0001f, 0.012f);
			b.normalize(0.9f);
			return std::move(b.d);
		}
		case Sfx::ImpactDirt: {
			Buf b(0.35f, rate);
			b.noise(r, 0, 0.2f, 4.0f, Filter::Low, 700, 0.8f, 0.0005f, 0.03f);
			b.noise(r, 0, 0.05f, 0.5f, Filter::High, 3000, 0.7f, 0.0001f, 0.006f);
			for (int k = 0; k < 8; k++) b.noise(r, 0.02f + r.uni() * 0.2f, 0.03f, 0.6f * r.uni(), Filter::Band, r.range(1500, 4500), 2.0f, 0.0003f, 0.005f);
			b.normalize(0.85f);
			return std::move(b.d);
		}
		case Sfx::Ricochet: {
			Buf b(0.8f, rate);
			b.click(r, 0, 0.6f, 3200);
			// The deformed round spins away: a whine falling in pitch with a wobble.
			float ph = 0, f0 = r.range(2800, 3600), f1 = r.range(1100, 1600);
			int len = int(0.65f * rate);
			for (int i = 0; i < len && i < b.n(); i++) {
				float t = float(i) / rate, k = t / 0.65f;
				float f = f0 + (f1 - f0) * k + std::sin(t * 70.0f) * 60.0f;
				ph += f / rate;
				float env = (1.0f - std::exp(-t / 0.01f)) * std::exp(-t / 0.22f);
				b.d[i] += std::sin(ph * PI2) * env * 0.5f;
			}
			b.sweep(r, 0.0f, 0.5f, 0.25f, 4000, 2600, 1500, 5.0f);
			b.normalize(0.8f);
			return std::move(b.d);
		}
		case Sfx::KnifeSwing: {
			Buf b(0.3f, rate);
			b.sweep(r, 0, 0.24f, 1.0f, 450, 2400, 700, 1.2f);
			b.normalize(0.7f);
			return std::move(b.d);
		}
		case Sfx::KnifeFlesh: {
			Buf b(0.4f, rate);
			b.sweep(r, 0, 0.12f, 0.5f, 600, 2000, 900, 1.2f);
			b.noise(r, 0.1f, 0.25f, 6.0f, Filter::Low, 300, 0.8f, 0.001f, 0.04f);
			b.noise(r, 0.1f, 0.2f, 1.2f, Filter::Band, 750, 2.0f, 0.002f, 0.06f);
			b.normalize(0.85f);
			return std::move(b.d);
		}
		case Sfx::KnifeMetal: {
			Buf b(0.45f, rate);
			b.sweep(r, 0, 0.12f, 0.5f, 600, 2000, 900, 1.2f);
			b.scrape(r, 0.1f, 0.12f, 0.6f, 3200);
			const float ratios[3] = { 1.0f, 1.61f, 2.37f };
			b.ring(r, 0.1f, 0.4f, 1750, ratios, 3, 0.1f);
			b.normalize(0.85f);
			return std::move(b.d);
		}
		case Sfx::GrenadePin: {
			Buf b(0.7f, rate);
			const float ratios[2] = { 1.0f, 1.6f };
			b.click(r, 0, 0.6f, 3300);                    // pin out
			b.ring(r, 0, 0.2f, 3200, ratios, 2, 0.03f);
			b.click(r, 0.22f, 0.5f, 2600);                // spoon flies off
			b.ring(r, 0.22f, 0.35f, 2350, ratios, 2, 0.12f);
			b.sweep(r, 0.3f, 0.25f, 0.5f, 400, 1400, 500, 1.0f);   // the throw
			b.normalize(0.75f);
			return std::move(b.d);
		}
		case Sfx::GrenadeBounce: {
			Buf b(0.25f, rate);
			b.noise(r, 0, 0.12f, 3.0f, Filter::Low, 500, 0.8f, 0.0005f, 0.02f);
			const float ratios[2] = { 1.0f, 1.62f };
			b.ring(r, 0, 0.3f, r.range(1900, 2300), ratios, 2, 0.04f);
			b.normalize(0.8f);
			return std::move(b.d);
		}
		case Sfx::Door: {
			Buf b(0.35f, rate);
			b.noise(r, 0, 0.25f, 7.0f, Filter::Low, 220, 0.8f, 0.001f, 0.05f);
			b.click(r, 0.015f, 0.6f, 1600);
			const float ratios[3] = { 1.0f, 1.53f, 2.3f };
			b.ring(r, 0.01f, 0.08f, 420, ratios, 3, 0.07f);
			b.normalize(0.85f);
			return std::move(b.d);
		}
		case Sfx::Starter: {
			// The starter motor cranks the engine: a whirring motor and the compression
			// strokes chugging against it.
			Buf b(0.75f, rate);
			float ph = 0, crank = 0;
			Sound::Biquad lp;
			lp.set(Filter::Low, 900, 0.7f, rate);
			for (int i = 0; i < int(0.7f * rate) && i < b.n(); i++) {
				float t = float(i) / rate;
				ph += (300.0f + 30.0f * std::sin(t * 9.0f)) / rate;
				crank += 11.0f / rate;
				float chug = 0.55f + 0.45f * std::sin(crank * PI2);
				float motor = (2.0f * (ph - std::floor(ph)) - 1.0f) * 0.25f;
				float env = std::min(1.0f, t / 0.03f) * (t > 0.6f ? std::max(0.0f, 1.0f - (t - 0.6f) / 0.1f) : 1.0f);
				b.d[i] += lp.run(motor + r.noise() * 0.15f) * chug * env;
			}
			b.normalize(0.6f);
			return std::move(b.d);
		}
		case Sfx::Crash: {
			Buf b(1.4f, rate);
			b.nwave(0, 1.5f, 0.8f);
			b.noise(r, 0, 0.5f, 8.0f, Filter::Low, 260, 0.8f, 0.001f, 0.09f);
			b.noise(r, 0, 0.6f, 1.2f, Filter::Band, 1200, 0.6f, 0.001f, 0.08f);
			const float ratios[6] = { 1.0f, 1.38f, 2.03f, 2.71f, 3.6f, 4.9f };
			b.ring(r, 0, 0.4f, r.range(280, 380), ratios, 6, 0.3f);
			for (int k = 0; k < 14; k++) {   // bits of glass and trim
				const float g[2] = { 1.0f, 1.43f };
				b.ring(r, 0.03f + r.uni() * 0.45f, 0.05f * r.uni(), r.range(2800, 6500), g, 2, 0.03f);
			}
			b.normalize(0.95f);
			return std::move(b.d);
		}
		case Sfx::COUNT: break;
	}
	return std::vector<float>(1, 0.0f);
}

} // namespace

void Sound::build_bank(float rate) {
	if (g_built) return;
	for (int s = 0; s < int(Sfx::COUNT); s++)
		for (int t = 0; t < TAKES; t++) g_bank[s][t] = build(Sfx(s), rate, uint32_t(1 + t * 7919 + s * 104729));
	g_built = true;
}

const std::vector<float> &sfx_take(Sound::Sfx s, int take) { return g_bank[std::clamp(int(s), 0, int(Sfx::COUNT) - 1)][std::clamp(take, 0, TAKES - 1)]; }
int sfx_takes(Sound::Sfx) { return TAKES; }

} // namespace zama
