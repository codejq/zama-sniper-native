// Offline check of the action sounds (--sound-test=PATH): renders a fixed script
// of shots, impacts, explosions and a drive through the real mixer into a WAV file
// and prints each sound's peak and loudness, so levels can be checked on a machine
// with no speakers (or in CI).
#include "audio.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

using namespace godot;

namespace zama {

void Sound::render_test(const String &path) {
	voices_.clear();
	voices_.reserve(160);
	wind_.set(Filter::Low, 600.0f, 0.7f, rate_);
	leaves_.set(Filter::Band, 3200.0f, 0.9f, rate_);
	build_bank(rate_);
	reverb_.init(rate_);
	engine_ = EngineState();
	set_space(0.45f, 0.6f, 0.45f);
	listener_ = Transform3D();

	struct Item {
		const char *name;
		float length;
		std::function<void(float)> run;   // called every block with the time into the item
	};
	auto once = [](std::function<void()> f) {
		auto done = std::make_shared<bool>(false);
		return [f, done](float) { if (!*done) { *done = true; f(); } };
	};
	auto drive = [this](EngineKind k, float redline, int gears) {
		return [this, k, redline, gears](float t) {
			// Pull away through the gears, then lift off and coast.
			float speed = std::min(t, 5.0f) * 4.5f;
			float top = 24.0f / gears;
			int g = std::min(gears, 1 + int(speed / top));
			float in = std::fmod(speed, top) / top;
			bool on = t < 6.5f;
			set_engine(on, k, 850.0f + (redline - 850.0f) * (t < 5.0f ? 0.25f + 0.75f * in : 0.4f), t < 5.0f ? 1.0f : 0.0f, speed, 0);
			(void)g;
		};
	};
	std::vector<Item> script = {
		{ "wind only (background)", 3.0f, [](float) {} },
		{ "sniper rifle", 3.0f, once([this] { rifle_shot(); }) },
		{ "carbine", 2.0f, once([this] { gun_shot(0); }) },
		{ "smg burst", 2.0f, [this](float t) { static int n = 0; if (t < 0.01f) n = 0; if (n < 6 && t >= n * 0.075f) { gun_shot(1); n++; } } },
		{ "shotgun", 2.5f, once([this] { gun_shot(2); }) },
		{ "dmr", 2.5f, once([this] { gun_shot(3); }) },
		{ "vehicle gun burst", 2.5f, [this](float t) { static int n = 0; if (t < 0.01f) n = 0; if (n < 8 && t >= n * 0.085f) { vehicle_gun(); n++; } } },
		{ "reload", 2.5f, once([this] { reload(2.0f); }) },
		{ "impact dirt", 1.2f, once([this] { impact(0); }) },
		{ "impact flesh", 1.2f, once([this] { impact(1, false); }) },
		{ "impact head", 1.2f, once([this] { impact(2, false); }) },
		{ "impact metal", 1.2f, once([this] { impact(1, true); }) },
		{ "knife swing", 1.0f, once([this] { knife_swing(); }) },
		{ "knife flesh", 1.2f, once([this] { knife_swing(); knife_hit(false); }) },
		{ "knife metal", 1.2f, once([this] { knife_swing(); knife_hit(true); }) },
		{ "grenade throw + bounces", 2.5f, [this](float t) { static int n = 0; if (t < 0.01f) n = 0; if (n == 0) { grenade_throw(); n++; } else if (n < 4 && t >= 0.6f + (n - 1) * 0.35f) { grenade_bounce(Vector3(0, 0, -8), 1.0f / n); n++; } } },
		{ "explosion 15 m", 4.0f, once([this] { explosion(Vector3(4, 0, -15)); }) },
		{ "explosion 200 m", 4.0f, once([this] { explosion(Vector3(-60, 0, -190)); }) },
		{ "tank cannon 100 m", 3.5f, once([this] { cannon(Vector3(50, 0, -90)); }) },
		{ "rocket launch 60 m", 2.5f, once([this] { rocket_launch(Vector3(-30, 0, -52)); }) },
		{ "enemy shot 80 m", 2.0f, once([this] { enemy_shot(Vector3(20, 0, -78)); }) },
		{ "bullet snap", 1.0f, once([this] { bullet_snap(); }) },
		{ "armour hit", 1.5f, once([this] { armour_hit(Vector3(0, 0, -20)); }) },
		{ "door + starter", 2.5f, once([this] { door(); starter(); }) },
		{ "crash light", 1.5f, once([this] { crash(0.3f); }) },
		{ "crash hard", 2.0f, once([this] { crash(1.0f); }) },
		{ "jeep drive", 8.0f, drive(EngineKind::Jeep, 5200.0f, 4) },
		{ "quad drive", 8.0f, drive(EngineKind::Bike, 8800.0f, 5) },
		{ "truck drive", 8.0f, drive(EngineKind::Truck, 3600.0f, 6) },
		{ "jeep skid", 3.5f, [this](float t) { set_engine(t < 2.5f, EngineKind::Jeep, 3000.0f, 0.3f, 15.0f, t < 2.0f ? 9.0f : 0.0f); } },
	};

	PackedVector2Array out;
	capture_ = &out;
	const int block = 512;
	capture_frames_ = block;
	float time = 0;
	std::vector<int> starts;
	for (Item &it : script) {
		starts.push_back(out.size());
		for (float t = 0; t < it.length; t += float(block) / rate_) {
			it.run(t);
			update(time);
			time += float(block) / rate_;
		}
	}
	starts.push_back(out.size());
	capture_ = nullptr;

	// Levels per item.
	auto db = [](double x) { return x > 1e-9 ? 20.0 * std::log10(x) : -180.0; };
	int total_hot = 0;
	for (size_t i = 0; i < script.size(); i++) {
		double peak = 0, sum = 0, loud = 0;
		int hot = 0, n = starts[i + 1] - starts[i];
		// Loudest 50 ms window (a short-term loudness, roughly what the ear judges).
		const int win = int(rate_ * 0.05f);
		std::vector<double> sq(n);
		for (int k = 0; k < n; k++) {
			Vector2 s = out[starts[i] + k];
			double a = std::max(std::abs(s.x), std::abs(s.y));
			peak = std::max(peak, a);
			if (a > 0.97) hot++;
			sq[k] = 0.5 * (double(s.x) * s.x + double(s.y) * s.y);
			sum += sq[k];
		}
		double run = 0;
		for (int k = 0; k < n; k++) {
			run += sq[k];
			if (k >= win) run -= sq[k - win];
			if (k >= win - 1) loud = std::max(loud, std::sqrt(run / win));
		}
		total_hot += hot;
		UtilityFunctions::print(vformat("SOUND %-26s peak %6.1f dB  loudest50ms %6.1f dB  rms %6.1f dB  near-clip %d",
				String(script[i].name), db(peak), db(loud), db(std::sqrt(sum / std::max(1, n))), hot));
	}
	UtilityFunctions::print(vformat("SOUND total near-clip samples: %d of %d", total_hot, int(out.size())));

	// 16-bit stereo WAV.
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
	if (f.is_null()) {
		UtilityFunctions::printerr("Cannot write ", path);
		return;
	}
	const uint32_t frames = uint32_t(out.size());
	const uint32_t data = frames * 4;
	f->store_buffer(PackedByteArray());
	auto u32 = [&](uint32_t v) { f->store_32(v); };
	auto u16 = [&](uint16_t v) { f->store_16(v); };
	f->store_string("RIFF");
	u32(36 + data);
	f->store_string("WAVEfmt ");
	u32(16); u16(1); u16(2); u32(uint32_t(rate_)); u32(uint32_t(rate_) * 4); u16(4); u16(16);
	f->store_string("data");
	u32(data);
	for (uint32_t k = 0; k < frames; k++) {
		Vector2 s = out[k];
		u16(uint16_t(int16_t(std::clamp(s.x, -1.0f, 1.0f) * 32767.0f)));
		u16(uint16_t(int16_t(std::clamp(s.y, -1.0f, 1.0f) * 32767.0f)));
	}
	f->close();
	UtilityFunctions::print("SOUND wrote ", path);
}

} // namespace zama
