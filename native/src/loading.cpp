#include "loading.h"

#include "common.h"
#include "levels.h"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

const char *TIPS[] = {
	"Red birds are friends: shoot one for bonus points and health.",
	"Crows, hawks, eagles and vultures dive at you. Shoot them before they reach you.",
	"Drones are optional targets: you can finish the mission without them.",
	"Missiles (X, or the MISSILE button) hit hard. You carry a few per mission.",
	"Stand still and auto-aim lays the sight on the most dangerous enemy in view.",
	"E gets you into a vehicle and out again. On a phone, tap DRIVE and EXIT.",
	"V changes the view: behind the sniper, facing him, or through his eyes.",
	"Kamikaze drones explode when they reach you. Shoot them early.",
};

} // namespace

void LoadingScreen::setup(int level, bool fade_out) {
	level_ = level;
	fade_out_ = fade_out;
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(fade_out ? MOUSE_FILTER_IGNORE : MOUSE_FILTER_STOP);
	int n = int(sizeof(TIPS) / sizeof(TIPS[0]));
	tip_ = U(TIPS[(std::max(0, level) * 3 + int(Time::get_singleton()->get_ticks_msec() / 997)) % n]);
	set_process(true);
	queue_redraw();
}

void LoadingScreen::_process(double delta) {
	time_ += float(delta);
	frames_++;
	if (fade_out_ && frames_ > 3) {
		alpha_ -= float(delta) * 2.5f;
		if (alpha_ <= 0.0f) {
			queue_free();
			return;
		}
	}
	queue_redraw();
}

void LoadingScreen::_draw() {
	drawn_++;
	Vector2 size = get_size();
	if (size == Vector2()) return;
	const bool phone = OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->get_cmdline_user_args().has("--touch");
	float ui = std::max(0.6f, size.y / 720.0f);
	float fs = phone ? 1.5f : 1.0f;   // bigger letters on a small screen
	Ref<Font> font = get_theme_default_font();
	const float a = std::clamp(alpha_, 0.0f, 1.0f);
	Color top(0.05f, 0.07f, 0.09f, a), bottom(0.12f, 0.1f, 0.07f, a);
	if (level_ >= 0) {
		const WorldStyle &s = Levels::get(level_).style;
		top = (s.sky_top * Color(0.35f, 0.35f, 0.35f)).lerp(Color(0.04f, 0.05f, 0.06f), 0.5f);
		bottom = (s.fog_color * Color(0.3f, 0.3f, 0.3f)).lerp(Color(0.05f, 0.04f, 0.03f), 0.4f);
		top.a = bottom.a = a;
	}
	PackedVector2Array pts;
	pts.push_back(Vector2());
	pts.push_back(Vector2(size.x, 0));
	pts.push_back(size);
	pts.push_back(Vector2(0, size.y));
	PackedColorArray cols;
	cols.push_back(top);
	cols.push_back(top);
	cols.push_back(bottom);
	cols.push_back(bottom);
	draw_polygon(pts, cols);

	const Color gold(1.0f, 0.8f, 0.3f, a), text(0.95f, 0.95f, 0.92f, a), dim(0.95f, 0.95f, 0.92f, 0.6f * a);
	auto fit = [&](const String &t, float px, float width) {
		int f = int(px * ui * fs);
		while (f > 10 && font->get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, f).x > width) f--;
		return f;
	};
	const float w = size.x - 120 * ui;
	float y = size.y * 0.36f;
	draw_string(font, Vector2(60 * ui, y), "LOADING", HORIZONTAL_ALIGNMENT_LEFT, -1, fit("LOADING", 20, w), gold);
	y += 60 * ui * fs;
	String name = level_ >= 0 ? vformat("%d  %s", level_ + 1, Levels::get(level_).name) : String("MAIN MENU");
	draw_string(font, Vector2(60 * ui, y), name, HORIZONTAL_ALIGNMENT_LEFT, -1, fit(name, 44, w), text);
	if (level_ >= 0) {
		y += 40 * ui * fs;
		String region = Levels::get(level_).region;
		draw_string(font, Vector2(62 * ui, y), region, HORIZONTAL_ALIGNMENT_LEFT, -1, fit(region, 16, w), dim);
	}
	// A bar that sweeps while frames still come; it stops while the world is built,
	// but the words stay on screen, so nothing looks frozen.
	y += 40 * ui * fs;
	Rect2 bar(Vector2(60 * ui, y), Vector2(w, 8 * ui * fs));
	draw_rect(bar, Color(1, 1, 1, 0.12f * a));
	float k = std::fmod(time_ * 0.6f, 1.0f);
	float seg = bar.size.x * 0.25f;
	float x0 = bar.position.x + (bar.size.x + seg) * k - seg;
	float l = std::max(bar.position.x, x0), r = std::min(bar.position.x + bar.size.x, x0 + seg);
	if (r > l) draw_rect(Rect2(Vector2(l, bar.position.y), Vector2(r - l, bar.size.y)), gold);
	y += 50 * ui * fs;
	draw_string(font, Vector2(60 * ui, y), U("Building the world… this takes a few seconds on phones."), HORIZONTAL_ALIGNMENT_LEFT, -1,
			fit(U("Building the world… this takes a few seconds on phones."), 15, w), dim);
	y += 44 * ui * fs;
	draw_string(font, Vector2(60 * ui, y), "TIP  " + tip_, HORIZONTAL_ALIGNMENT_LEFT, -1, fit("TIP  " + tip_, 16, w), text);
}

} // namespace zama
