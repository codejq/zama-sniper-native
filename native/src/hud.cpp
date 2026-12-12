#include "hud.h"

#include <godot_cpp/classes/camera3d.hpp>

#include "game.h"
#include "player.h"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event_screen_drag.hpp>
#include <godot_cpp/classes/input_event_screen_touch.hpp>
#include <godot_cpp/classes/viewport.hpp>

#include <algorithm>

using namespace godot;

namespace zama {

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------
void Hud::setup(ZamaGame *game) {
	game_ = game;
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
}

void Hud::_draw() {
	if (!game_ || !game_->player()) return;
	Player *p = game_->player();
	Vector2 size = get_size();
	Vector2 c = size * 0.5f;
	Ref<Font> font = get_theme_default_font();
	float ui = std::max(1.0f, size.y / 720.0f); // scale with screen height

	// Damage flash.
	if (p->hurt_flash() > 0) draw_rect(Rect2(Vector2(), size), Color(0.6f, 0, 0, 0.25f * p->hurt_flash()));

	if (p->is_scoped()) {
		// Scope: black outside a circle, thin reticle inside.
		float r = size.y * 0.46f;
		draw_rect(Rect2(0, 0, c.x - r, size.y), Color(0, 0, 0));
		draw_rect(Rect2(c.x + r, 0, size.x - c.x - r, size.y), Color(0, 0, 0));
		draw_arc(c, r + size.y * 0.25f, 0, 6.2832f, 96, Color(0, 0, 0), size.y * 0.5f);
		Color line(0, 0, 0, 0.9f);
		draw_line(Vector2(c.x - r, c.y), Vector2(c.x - 6, c.y), line, 2 * ui);
		draw_line(Vector2(c.x + 6, c.y), Vector2(c.x + r, c.y), line, 2 * ui);
		draw_line(Vector2(c.x, c.y - r), Vector2(c.x, c.y - 6), line, 2 * ui);
		draw_line(Vector2(c.x, c.y + 6), Vector2(c.x, c.y + r), line, 2 * ui);
		for (int i = 1; i <= 4; i++) draw_line(Vector2(c.x - 8 * ui, c.y + i * r * 0.12f), Vector2(c.x + 8 * ui, c.y + i * r * 0.12f), line, 1.5f * ui);
		draw_circle(c, 1.6f * ui, Color(1, 0.1f, 0.1f));
	} else {
		Color w(1, 1, 1, 0.85f);
		float g = 5 * ui, l = 9 * ui;
		draw_line(c + Vector2(-g - l, 0), c + Vector2(-g, 0), w, 2 * ui);
		draw_line(c + Vector2(g, 0), c + Vector2(g + l, 0), w, 2 * ui);
		draw_line(c + Vector2(0, -g - l), c + Vector2(0, -g), w, 2 * ui);
		draw_line(c + Vector2(0, g), c + Vector2(0, g + l), w, 2 * ui);
	}

	// Auto-aim: brackets round the enemy the sniper is laid on (red once on it).
	if (p->auto_aim() && p->has_target() && p->camera()) {
		Camera3D *cam = p->camera();
		Vector3 tp = p->target_point();
		if (!cam->is_position_behind(tp)) {
			Vector2 sp = cam->unproject_position(tp);
			Color mc = p->on_target() ? Color(1, 0.2f, 0.15f, 0.95f) : Color(1, 0.85f, 0.3f, 0.85f);
			float b = 16 * ui, k = 6 * ui, t = 2 * ui;
			for (int sx = -1; sx <= 1; sx += 2) {
				for (int sy = -1; sy <= 1; sy += 2) {
					Vector2 corner = sp + Vector2(sx * b, sy * b);
					draw_line(corner, corner - Vector2(sx * k, 0), mc, t);
					draw_line(corner, corner - Vector2(0, sy * k), mc, t);
				}
			}
			draw_string(font, sp + Vector2(-100 * ui, b + 16 * ui), p->target_label(), HORIZONTAL_ALIGNMENT_CENTER, 200 * ui, int(13 * ui), mc);
		}
	}
	{
		String aa = p->auto_aim() ? (p->has_target() ? U("AUTO-AIM ON · TAB NEXT · T OFF") : U("AUTO-AIM ON · NO ENEMY WITHIN 15 M OR SHOOTING AT YOU")) : String("AUTO-AIM OFF (T)");
		draw_string(font, Vector2(0, 52 * ui), aa + (p->third_person() ? U(" · V FIRST PERSON") : U(" · V THIRD PERSON")),
				HORIZONTAL_ALIGNMENT_CENTER, size.x, int(13 * ui), Color(1, 1, 1, p->auto_aim() ? 0.75f : 0.5f));
	}

	// Health bar, bottom left.
	float bw = 240 * ui, bh = 14 * ui;
	Vector2 hp_pos(24 * ui, size.y - 40 * ui);
	draw_rect(Rect2(hp_pos, Vector2(bw, bh)), Color(0, 0, 0, 0.5f));
	float hp = p->health() / MAX_HEALTH;
	Color hc = hp > 0.5f ? Color(0.3f, 0.85f, 0.35f) : (hp > 0.25f ? Color(0.95f, 0.75f, 0.2f) : Color(0.95f, 0.25f, 0.2f));
	draw_rect(Rect2(hp_pos, Vector2(bw * hp, bh)), hc);
	int fs = int(18 * ui);
	draw_string(font, hp_pos + Vector2(0, -8 * ui), vformat("HEALTH %d / %d", int(p->health()), int(MAX_HEALTH)), HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
	draw_string(font, hp_pos + Vector2(bw + 12 * ui, -8 * ui), vformat(p->healing() ? U("HEALING · MEDKITS %d") : String("MEDKITS %d (H)"), p->medkits()), HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui), p->healing() ? Color(0.5f, 1.0f, 0.55f) : Color(1, 1, 1, 0.8f));
	// Armour (robot plates) above the health bar while there is any.
	if (p->armor() > 0.5f) {
		Vector2 ap = hp_pos + Vector2(0, -36 * ui);
		draw_rect(Rect2(ap, Vector2(bw, 6 * ui)), Color(0, 0, 0, 0.5f));
		draw_rect(Rect2(ap, Vector2(bw * p->armor() / 100.0f, 6 * ui)), Color(0.45f, 0.7f, 1.0f));
		draw_string(font, ap + Vector2(bw + 8 * ui, 7 * ui), vformat("ARMOR %d", int(p->armor())), HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui), Color(0.7f, 0.85f, 1.0f));
	}

	// Gifts still working, above the health (and armour) bars.
	{
		static const char *names[Player::BOOST_COUNT] = { "DOUBLE DAMAGE", "SWIFT BOOTS", "IRON SKIN", "TRAP FINDER" };
		static const Color colors[Player::BOOST_COUNT] = { Color(1.0f, 0.6f, 0.25f), Color(0.4f, 0.9f, 0.95f), Color(0.75f, 0.55f, 1.0f), Color(1.0f, 0.85f, 0.3f) };
		float y = p->armor() > 0.5f ? -56.0f : -36.0f;
		float x = 0;
		for (int b = 0; b < Player::BOOST_COUNT; b++) {
			float t = p->boost_time(b);
			if (t <= 0) continue;
			String line = vformat("%s %ds", names[b], int(std::ceil(t)));
			draw_string(font, hp_pos + Vector2(x, y * ui), line, HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui), colors[b]);
			x += font->get_string_size(line, HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui)).x + 14 * ui;
		}
	}

	// Stamina (while not full) and stance, under the health bar.
	if (p->stamina() < 99.0f) {
		draw_rect(Rect2(hp_pos + Vector2(0, bh + 4 * ui), Vector2(bw, 4 * ui)), Color(0, 0, 0, 0.5f));
		draw_rect(Rect2(hp_pos + Vector2(0, bh + 4 * ui), Vector2(bw * p->stamina() / 100.0f, 4 * ui)), Color(0.85f, 0.85f, 0.6f));
	}
	const char *stances[] = { "STANDING", "CROUCHED", "PRONE" };
	draw_string(font, hp_pos + Vector2(bw + 12 * ui, bh), stances[int(p->stance())], HORIZONTAL_ALIGNMENT_LEFT, -1, int(14 * ui), Color(1, 1, 1, 0.75f));

	// Weapon, bottom right (moved up when touch buttons are there): magazine | reserve.
	const RifleState &rs = p->rifle();
	const CarbineState &cs = p->carbine();
	const bool rifle = p->weapon() == Weapon::Rifle;
	String ammo;
	if (p->switching()) ammo = U("SWITCHING…");
	else if (rifle) {
		ammo = rs.reloading() ? vformat(U("RELOADING · %d"), rs.reserve) : vformat("%d | %d", rs.magazine, rs.reserve);
		if (rs.magazine == 0 && rs.reserve == 0) ammo = U("EMPTY · RESUPPLYING");
	} else {
		ammo = cs.reloading() ? vformat(U("RELOADING · %d"), cs.reserve) : vformat("%d | %d", cs.magazine, cs.reserve);
		if (cs.magazine == 0 && cs.reserve == 0) ammo = "EMPTY";
	}
	float right_y = game_->touch_ui() ? 40 * ui : size.y - 26 * ui;
	draw_string(font, Vector2(size.x - 260 * ui, right_y), ammo, HORIZONTAL_ALIGNMENT_RIGHT, 236 * ui, int(22 * ui));
	// Weapons carried: 1 the rifle, 2-5 each gun taken from enemies; [ ] marks the one in hand.
	String slots = rifle ? "[1 RIFLE]" : "1 RIFLE";
	bool any_gun = false;
	for (int i = 0; i < GUN_COUNT; i++) {
		if (!p->gun_state(i).owned) continue;
		any_gun = true;
		String n = vformat("%d %s", i + 2, gun_spec(Gun(i)).name);
		slots += "   " + ((!rifle && p->gun() == i) ? "[" + n + "]" : n);
	}
	if (!any_gun) slots += U("   2 —");
	draw_string(font, Vector2(size.x - 560 * ui, right_y - 26 * ui), slots, HORIZONTAL_ALIGNMENT_RIGHT, 536 * ui, int(13 * ui), Color(1, 1, 1, 0.7f));
	const AiStats &s = game_->ai_stats();
	draw_string(font, Vector2(size.x - 360 * ui, right_y + 24 * ui),
			vformat(U("ENEMIES %d / %d · TANKS %d / %d"), s.robots_alive, game_->robots_total(), game_->tanks().alive(), game_->tanks().total()),
			HORIZONTAL_ALIGNMENT_RIGHT, 336 * ui, fs);

	// Scope readout: magnification and breath.
	if (p->is_scoped()) {
		float r = size.y * 0.46f;
		draw_string(font, Vector2(c.x + r * 0.55f, c.y + r * 0.85f), vformat("%dx", int(rs.zoom())), HORIZONTAL_ALIGNMENT_LEFT, -1, int(20 * ui), Color(0.9f, 0.9f, 0.85f));
		// Breath bar inside the lower-left of the lens, opposite the magnification.
		Vector2 bp(c.x - r * 0.55f - 110 * ui, c.y + r * 0.85f - 6 * ui);
		draw_rect(Rect2(bp, Vector2(110 * ui, 5 * ui)), Color(1, 1, 1, 0.2f));
		draw_rect(Rect2(bp, Vector2(110 * ui * rs.breath / 100.0f, 5 * ui)), rs.holding_breath ? Color(0.5f, 0.85f, 1.0f) : Color(1, 1, 1, 0.7f));
		String hint = p->using_gamepad() ? "LB / L3: hold breath   D-pad: zoom" : "Shift: hold breath   Wheel / + -: zoom";
		draw_string(font, Vector2(0, size.y - 10 * ui), hint, HORIZONTAL_ALIGNMENT_CENTER, size.x, int(13 * ui), Color(1, 1, 1, 0.55f));
	}

	// Where the last hit came from: a red arrow at the edge of a ring round the reticle.
	if (p->hurt_flash() > 0.05f) {
		float a = -p->last_hit_dir();
		Vector2 dir(std::sin(a), -std::cos(a));
		Vector2 tip = c + dir * 120 * ui, base = c + dir * 92 * ui, side(-dir.y, dir.x);
		PackedVector2Array tri;
		tri.push_back(tip);
		tri.push_back(base + side * 14 * ui);
		tri.push_back(base - side * 14 * ui);
		draw_colored_polygon(tri, Color(1, 0.15f, 0.1f, 0.85f * p->hurt_flash()));
	}

	// Message, centre top.
	if (!game_->message().is_empty()) {
		int ms = int(26 * ui);
		draw_string(font, Vector2(0, size.y * 0.22f) + Vector2(2, 2), game_->message(), HORIZONTAL_ALIGNMENT_CENTER, size.x, ms, Color(0, 0, 0, 0.7f));
		draw_string(font, Vector2(0, size.y * 0.22f), game_->message(), HORIZONTAL_ALIGNMENT_CENTER, size.x, ms, Color(1, 0.95f, 0.8f));
	}

	// Performance line, top left (F3).
	if (show_perf) {
		int ps = int(14 * ui);
		draw_rect(Rect2(Vector2(8, 8) * ui, Vector2(font->get_string_size(game_->perf_line(), HORIZONTAL_ALIGNMENT_LEFT, -1, ps).x + 12 * ui, 24 * ui)), Color(0, 0, 0, 0.45f));
		draw_string(font, Vector2(14, 26) * ui, game_->perf_line(), HORIZONTAL_ALIGNMENT_LEFT, -1, ps, Color(0.85f, 1, 0.85f));
	}
}

// ---------------------------------------------------------------------------
// Touch controls
// ---------------------------------------------------------------------------
enum ButtonId { FIRE = 0, SCOPE, JUMP, CROUCH, RELOAD };

void TouchControls::setup(ZamaGame *game) {
	game_ = game;
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_IGNORE); // we read touches in _input
	layout();
}

void TouchControls::layout() {
	Vector2 s = get_size();
	if (s == Vector2()) s = Vector2(1280, 720);
	float u = s.y / 720.0f;
	buttons_[FIRE] = { "FIRE", Vector2(s.x - 130 * u, s.y - 150 * u), 72 * u, FIRE };
	buttons_[SCOPE] = { "SCOPE", Vector2(s.x - 280 * u, s.y - 110 * u), 50 * u, SCOPE };
	buttons_[JUMP] = { "JUMP", Vector2(s.x - 90 * u, s.y - 320 * u), 42 * u, JUMP };
	buttons_[CROUCH] = { "CROUCH", Vector2(s.x - 220 * u, s.y - 260 * u), 42 * u, CROUCH };
	buttons_[RELOAD] = { "RELOAD", Vector2(s.x - 330 * u, s.y - 230 * u), 38 * u, RELOAD };
}

int TouchControls::button_at(const Vector2 &p) const {
	for (const Button &b : buttons_)
		if (p.distance_to(b.pos) < b.radius * 1.15f) return b.id;
	return -1;
}

void TouchControls::press(int id) {
	TouchState &t = game_->touch();
	switch (id) {
		case FIRE: t.fire = true; break;
		case SCOPE: t.scope_toggle = true; break;
		case JUMP: t.jump = true; break;
		case CROUCH: t.crouch_toggle = true; break;
		case RELOAD: t.reload = true; break;
		default: break;
	}
}

void TouchControls::_input(const Ref<InputEvent> &event) {
	if (!game_) return;
	layout();
	TouchState &t = game_->touch();
	Vector2 size = get_size();

	Ref<InputEventScreenTouch> st = event;
	if (st.is_valid()) {
		int f = st->get_index();
		Vector2 p = st->get_position();
		if (st->is_pressed()) {
			if (game_->player() && game_->player()->is_dead()) {
				game_->restart();
				return;
			}
			int b = button_at(p);
			if (b >= 0) {
				pressed_[b] = f;
				press(b);
			} else if (p.x < size.x * 0.45f && stick_finger_ < 0) {
				stick_finger_ = f;
				stick_origin_ = p;
				stick_pos_ = p;
			} else if (look_finger_ < 0) {
				look_finger_ = f;
			}
		} else {
			for (int &pf : pressed_)
				if (pf == f) pf = -1;
			if (f == stick_finger_) {
				stick_finger_ = -1;
				t.move = Vector2();
			}
			if (f == look_finger_) look_finger_ = -1;
		}
		get_viewport()->set_input_as_handled();
		return;
	}

	Ref<InputEventScreenDrag> sd = event;
	if (sd.is_valid()) {
		int f = sd->get_index();
		if (f == stick_finger_) {
			stick_pos_ = sd->get_position();
			float radius = 80.0f * size.y / 720.0f;
			Vector2 v = (stick_pos_ - stick_origin_) / radius;
			if (v.length() > 1.0f) v = v.normalized();
			t.move = v;
		} else if (f == look_finger_) {
			t.look_delta += sd->get_screen_relative();
		}
		get_viewport()->set_input_as_handled();
	}
}

void TouchControls::_draw() {
	Vector2 size = get_size();
	float u = size.y / 720.0f;
	Ref<Font> font = get_theme_default_font();
	for (const Button &b : buttons_) {
		bool down = pressed_[b.id] >= 0;
		draw_circle(b.pos, b.radius, Color(1, 1, 1, down ? 0.35f : 0.16f));
		draw_arc(b.pos, b.radius, 0, 6.2832f, 40, Color(1, 1, 1, 0.5f), 2.0f * u);
		int fs = int(16 * u);
		draw_string(font, b.pos + Vector2(-b.radius, fs * 0.35f), b.label, HORIZONTAL_ALIGNMENT_CENTER, b.radius * 2, fs, Color(1, 1, 1, 0.9f));
	}
	if (stick_finger_ >= 0) {
		float radius = 80.0f * u;
		draw_circle(stick_origin_, radius, Color(1, 1, 1, 0.12f));
		draw_arc(stick_origin_, radius, 0, 6.2832f, 48, Color(1, 1, 1, 0.4f), 2.0f * u);
		Vector2 knob = stick_origin_ + (stick_pos_ - stick_origin_).limit_length(radius);
		draw_circle(knob, 30 * u, Color(1, 1, 1, 0.4f));
	} else {
		draw_string(font, Vector2(40 * u, size.y - 40 * u), "drag here to move", HORIZONTAL_ALIGNMENT_LEFT, -1, int(14 * u), Color(1, 1, 1, 0.45f));
	}
}

} // namespace zama
