#include "hud.h"

#include <godot_cpp/classes/camera3d.hpp>

#include "actors.h"
#include "game.h"
#include "levels.h"
#include "player.h"
#include "vehicles.h"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_joypad_button.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/os.hpp>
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
	} else if (p->face_view()) {
		// Facing the sniper: no crosshair (he aims away from the camera).
		draw_string(font, Vector2(0, size.y * 0.5f + 160 * ui), game_->touch_ui() ? U("FACE VIEW · tap VIEW for first person") : U("FACE VIEW · V for first person"),
				HORIZONTAL_ALIGNMENT_CENTER, size.x, int(14 * ui), Color(1, 1, 1, 0.6f));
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
		// Touch players have no T, Tab or V keys, so they see the state without them.
		const bool touch = game_->touch_ui();
		String aa = p->auto_aim() ? (p->has_target() ? (touch ? U("AUTO-AIM ON") : U("AUTO-AIM ON · TAB NEXT · T OFF")) : U("AUTO-AIM ON · NO ENEMY WITHIN 15 M OR SHOOTING AT YOU")) : String(touch ? "AUTO-AIM OFF" : "AUTO-AIM OFF (T)");
		if (!touch) aa += p->face_view() ? U(" · V FIRST PERSON") : (p->third_person() ? U(" · V FACE VIEW") : U(" · V THIRD PERSON"));
		draw_string(font, Vector2(0, 52 * ui), aa,
				HORIZONTAL_ALIGNMENT_CENTER, size.x, int(13 * ui), Color(1, 1, 1, p->auto_aim() ? 0.75f : 0.5f));
	}

	// Health bar, bottom left.
	float bw = 240 * ui, bh = 14 * ui;
	Vector2 hp_pos(24 * ui, size.y - 40 * ui);
	draw_rect(Rect2(hp_pos, Vector2(bw, bh)), Color(0, 0, 0, 0.5f));
	float hp = std::clamp(p->health() / p->max_health(), 0.0f, 1.0f);
	Color hc = hp > 0.5f ? Color(0.3f, 0.85f, 0.35f) : (hp > 0.25f ? Color(0.95f, 0.75f, 0.2f) : Color(0.95f, 0.25f, 0.2f));
	draw_rect(Rect2(hp_pos, Vector2(bw * hp, bh)), hc);
	int fs = int(18 * ui);
	draw_string(font, hp_pos + Vector2(0, -8 * ui), vformat("HEALTH %d / %d", int(p->health()), int(p->max_health())), HORIZONTAL_ALIGNMENT_LEFT, -1, fs);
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
		// Touch has no zoom or breath control, so no key hint there.
		if (!game_->touch_ui()) {
			String hint = p->using_gamepad() ? "L3: hold breath   D-pad: zoom" : "Shift: hold breath   Wheel / + -: zoom";
			draw_string(font, Vector2(0, size.y - 10 * ui), hint, HORIZONTAL_ALIGNMENT_CENTER, size.x, int(13 * ui), Color(1, 1, 1, 0.55f));
		}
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

	// ---- Mission, score and close combat ----
	Camera3D *cam = get_viewport()->get_camera_3d();
	auto screen_of = [&](const Vector3 &w, Vector2 *out) {
		if (!cam || cam->is_position_behind(w)) return false;
		*out = cam->unproject_position(w);
		return true;
	};
	const Color gold(1.0f, 0.82f, 0.3f);
	const Mission &mi = game_->mission();
	// Objective, top left (under the perf line).
	{
		float y = (show_perf ? 58.0f : 34.0f) * ui;
		String head = vformat("MISSION %d  %s", game_->level_index() + 1, Levels::current().name);
		draw_string(font, Vector2(24 * ui, y), head, HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui), Color(1, 1, 1, 0.6f));
		String goal = mi.objective_line();
		draw_string(font, Vector2(25 * ui, y + 21 * ui), goal, HORIZONTAL_ALIGNMENT_LEFT, -1, int(17 * ui), Color(0, 0, 0, 0.6f));
		draw_string(font, Vector2(24 * ui, y + 20 * ui), goal, HORIZONTAL_ALIGNMENT_LEFT, -1, int(17 * ui), mi.complete() ? Color(0.5f, 1.0f, 0.55f) : gold);
		if (mi.zone_radius() > 0 && !mi.complete())
			draw_string(font, Vector2(24 * ui, y + 40 * ui), mi.in_zone() ? String("IN THE ZONE: HOLD IT") : String("OUTSIDE THE ZONE: GO TO THE RADIO MAST"),
					HORIZONTAL_ALIGNMENT_LEFT, -1, int(13 * ui), mi.in_zone() ? Color(0.5f, 1.0f, 0.55f) : Color(1.0f, 0.45f, 0.35f));
	}
	// Score and combo, top right.
	{
		const RunStats &run = game_->run();
		// With touch controls the ammo sits at the top right, so the score goes below it.
		float y = (game_->touch_ui() ? 86.0f : (show_perf ? 58.0f : 34.0f)) * ui;
		draw_string(font, Vector2(size.x - 324 * ui, y + 20 * ui), vformat("SCORE %d", run.score), HORIZONTAL_ALIGNMENT_RIGHT, 300 * ui, int(22 * ui), Color(1, 1, 1, 0.92f));
		if (game_->combo() > 1) {
			float left = std::clamp(game_->combo_left() / 5.0f, 0.0f, 1.0f);
			draw_string(font, Vector2(size.x - 324 * ui, y + 44 * ui), vformat("COMBO x%d", game_->combo()), HORIZONTAL_ALIGNMENT_RIGHT, 300 * ui, int(17 * ui), gold);
			draw_rect(Rect2(size.x - 124 * ui, y + 50 * ui, 100 * ui * left, 3 * ui), gold);
		}
		draw_string(font, Vector2(size.x - 324 * ui, y + 66 * ui), vformat(U("KILLS %d · HEADSHOTS %d · %d:%02d"), run.kills, run.headshots, int(run.time) / 60, int(run.time) % 60),
				HORIZONTAL_ALIGNMENT_RIGHT, 300 * ui, int(12 * ui), Color(1, 1, 1, 0.6f));
	}
	// Boss health, top centre.
	if (const Robot *boss = mi.boss()) {
		if (boss->alive() && mi.boss_max_health() > 0) {
			float w = std::min(520 * ui, size.x * 0.5f), x = (size.x - w) * 0.5f, y = 74 * ui;
			draw_string(font, Vector2(0, y - 6 * ui), "THE WARLORD", HORIZONTAL_ALIGNMENT_CENTER, size.x, int(15 * ui), Color(1.0f, 0.45f, 0.35f));
			draw_rect(Rect2(x, y, w, 10 * ui), Color(0, 0, 0, 0.55f));
			draw_rect(Rect2(x, y, w * std::clamp(boss->health / mi.boss_max_health(), 0.0f, 1.0f), 10 * ui), Color(0.9f, 0.2f, 0.15f));
		}
	}
	// The objective marker: a diamond over it with the distance, pinned to the
	// screen's edge when it is off to one side.
	if (mi.has_marker() && cam) {
		Vector3 w = mi.marker();
		Vector3 local = cam->get_global_transform().affine_inverse().xform(w);
		Vector2 sp;
		bool front = screen_of(w, &sp);
		float m = 40 * ui;
		if (!front) {
			Vector2 d(local.x, -local.y);
			if (d.length() < 0.01f) d = Vector2(0, 1);
			d = d.normalized();
			sp = c + d * std::max(size.x, size.y);
		}
		// Keep clear of the objective and score panels at the top and the weapon
		// and health rows at the bottom.
		float top = 110 * ui, bottom = size.y - 120 * ui;
		bool off = sp.x < m || sp.x > size.x - m || sp.y < top || sp.y > bottom;
		sp = Vector2(std::clamp(sp.x, m, size.x - m), std::clamp(sp.y, top, bottom));
		float r = 8 * ui;
		PackedVector2Array dia;
		dia.push_back(sp + Vector2(0, -r)); dia.push_back(sp + Vector2(r, 0)); dia.push_back(sp + Vector2(0, r)); dia.push_back(sp + Vector2(-r, 0));
		draw_colored_polygon(dia, Color(gold, off ? 0.6f : 0.9f));
		float dist = cam->get_global_position().distance_to(w);
		draw_string(font, sp + Vector2(-90 * ui, -14 * ui), vformat("%s %d m", mi.marker_label(), int(dist)), HORIZONTAL_ALIGNMENT_CENTER, 180 * ui, int(13 * ui), gold);
	}
	// Recon drone: every enemy within 200 m marked in red.
	if (game_->recon_time() > 0 && cam) {
		Vector3 me = cam->get_global_position();
		for (const Robot *r : game_->ai().robots()) {
			if (!r->alive() || r->get_global_position().distance_to(me) > 200.0f) continue;
			Vector2 sp;
			if (!screen_of(r->chest() + Vector3(0, 1.2f * r->scale, 0), &sp)) continue;
			float k = 5 * ui;
			PackedVector2Array tri;
			tri.push_back(sp + Vector2(-k, -k)); tri.push_back(sp + Vector2(k, -k)); tri.push_back(sp + Vector2(0, k));
			draw_colored_polygon(tri, Color(1.0f, 0.25f, 0.2f, 0.85f));
		}
		draw_string(font, Vector2(0, size.y - 64 * ui), vformat("RECON DRONE %ds", int(std::ceil(game_->recon_time()))), HORIZONTAL_ALIGNMENT_CENTER, size.x, int(13 * ui), Color(1.0f, 0.5f, 0.4f));
	}
	// Points floating up from where they were earned.
	for (const Popup &pp : game_->popups()) {
		Vector2 sp;
		if (!screen_of(pp.pos, &sp)) continue;
		float a = std::clamp(1.4f - pp.age, 0.0f, 1.0f);
		Vector2 at = sp + Vector2(-60 * ui, -pp.age * 40 * ui);
		draw_string(font, at + Vector2(1, 1), pp.text, HORIZONTAL_ALIGNMENT_CENTER, 120 * ui, int(18 * ui), Color(0, 0, 0, 0.6f * a));
		draw_string(font, at, pp.text, HORIZONTAL_ALIGNMENT_CENTER, 120 * ui, int(18 * ui), Color(pp.color, a));
	}
	// Medal: big and gold in the middle.
	if (game_->medal_timer() > 0) {
		float t = game_->medal_timer();
		float a = std::min(1.0f, t * 2.0f);
		float pop = 1.0f + std::max(0.0f, t - 1.9f) * 1.2f;
		int ms = int(30 * ui * pop);
		draw_string(font, Vector2(2, size.y * 0.33f + 2), game_->medal_text(), HORIZONTAL_ALIGNMENT_CENTER, size.x, ms, Color(0, 0, 0, 0.6f * a));
		draw_string(font, Vector2(0, size.y * 0.33f), game_->medal_text(), HORIZONTAL_ALIGNMENT_CENTER, size.x, ms, Color(gold, a));
	}
	// Hit marker: an X round the reticle (red on a kill).
	if (game_->hit_marker() > 0) {
		float a = std::min(1.0f, game_->hit_marker() * 5.0f);
		Color hm = game_->hit_marker_kill() ? Color(1.0f, 0.25f, 0.2f, a) : Color(1, 1, 1, a);
		float i0 = 7 * ui, i1 = 15 * ui;
		for (int sx = -1; sx <= 1; sx += 2)
			for (int sy = -1; sy <= 1; sy += 2) draw_line(c + Vector2(sx * i0, sy * i0), c + Vector2(sx * i1, sy * i1), hm, 2 * ui);
	}
	// Grenades and the knife, above the weapon slots.
	{
		float y = (game_->touch_ui() ? 40 * ui : size.y - 26 * ui) - 48 * ui;
		String gl = p->using_gamepad() ? vformat("MISSILES %d   GRENADES %d (LB)   KNIFE (R3)", p->missiles(), p->grenades())
				: (game_->touch_ui() ? vformat("MISSILES %d   GRENADES %d", p->missiles(), p->grenades())
				: vformat("MISSILES %d (X)   GRENADES %d (G)   KNIFE (F)", p->missiles(), p->grenades()));
		draw_string(font, Vector2(size.x - 460 * ui, y), gl, HORIZONTAL_ALIGNMENT_RIGHT, 436 * ui, int(13 * ui), Color(1, 1, 1, 0.7f));
	}
	// Vehicle: what is driven (health, gun heat), or the prompt to get in.
	{
		const Vehicles &vs = game_->vehicles();
		if (const Vehicle *v = vs.current()) {
			const VehicleSpec &spec = vehicle_spec(v->kind);
			float w = 260 * ui, x = (size.x - w) * 0.5f, y = size.y - 64 * ui;
			String gear = v->speed < -0.5f ? String("R") : vformat("%d", v->gear);
			draw_string(font, Vector2(0, y - 8 * ui), vformat(U("%s · %d km/h · gear %s"), spec.name, int(std::abs(v->speed) * 3.6f), gear), HORIZONTAL_ALIGNMENT_CENTER, size.x, int(16 * ui), Color(1, 1, 1, 0.9f));
			draw_rect(Rect2(x, y, w, 8 * ui), Color(0, 0, 0, 0.5f));
			float hv = std::clamp(v->health / spec.health, 0.0f, 1.0f);
			draw_rect(Rect2(x, y, w * hv, 8 * ui), hv > 0.35f ? Color(0.55f, 0.8f, 1.0f) : Color(1.0f, 0.35f, 0.25f));
			if (spec.gun) {
				draw_rect(Rect2(x, y + 12 * ui, w, 4 * ui), Color(0, 0, 0, 0.5f));
				draw_rect(Rect2(x, y + 12 * ui, w * std::clamp(v->heat, 0.0f, 1.0f), 4 * ui), v->overheated ? Color(1.0f, 0.3f, 0.2f) : Color(1.0f, 0.7f, 0.3f));
			}
			if (!game_->touch_ui()) {
				String help = p->using_gamepad() ? String("RT gun   A handbrake   D-pad right get out") : String("W/S drive   A/D steer   Space handbrake   Click gun   E get out");
				draw_string(font, Vector2(0, y + 34 * ui), help, HORIZONTAL_ALIGNMENT_CENTER, size.x, int(12 * ui), Color(1, 1, 1, 0.55f));
			}
		} else if (const Vehicle *n = vs.nearby()) {
			String prompt = vformat(p->using_gamepad() ? "D-pad right: drive the %s" : "E: drive the %s", vehicle_spec(n->kind).name);
			draw_string(font, Vector2(0, c.y + 60 * ui), prompt, HORIZONTAL_ALIGNMENT_CENTER, size.x, int(18 * ui), gold);
		}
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
enum ButtonId { FIRE = 0, SCOPE, JUMP, CROUCH, RELOAD, KNIFE, GRENADE, USE, WEAPON, BRAKE, PAUSE, RESUME, RETRY, MENU, MISSILE, VIEW };

void TouchControls::setup(ZamaGame *game) {
	game_ = game;
	// Phones, and --touch on a PC: the controls stay on screen.
	mobile_ = OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->get_cmdline_user_args().has("--touch");
	for (int &p : pressed_) p = -1;
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_IGNORE); // we read touches in _input
	set_active(game_->touch().active);
	layout();
}

void TouchControls::set_active(bool on) {
	TouchState &t = game_->touch();
	t.active = on;
	set_visible(on);
	stick_finger_ = look_finger_ = -1;
	for (int &p : pressed_) p = -1;
	t.move = Vector2();
	t.fire_held = t.brake = false;
	if (on && Input::get_singleton()->get_mouse_mode() == Input::MOUSE_MODE_CAPTURED)
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
}

void TouchControls::buzz(int ms) {
	if (mobile_) Input::get_singleton()->vibrate_handheld(ms);
}

bool TouchControls::overlay() const {
	const bool dead = game_->player() && game_->player()->is_dead();
	return game_->paused() || dead || game_->mission_over();
}

void TouchControls::layout() {
	Vector2 s = get_size();
	if (s == Vector2()) s = Vector2(1280, 720);
	float u = s.y / 720.0f;
	// Keep clear of notches and rounded corners (the safe area is in window pixels).
	float ml = 0, mr = 0;
	DisplayServer *ds = DisplayServer::get_singleton();
	Vector2i win = ds->window_get_size();
	if (win.x > 0) {
		Rect2i safe = ds->get_display_safe_area();
		float k = s.x / float(win.x);
		Vector2i wpos = ds->window_get_position();
		ml = std::clamp(float(safe.position.x - wpos.x) * k, 0.0f, s.x * 0.1f);
		mr = std::clamp(float(wpos.x + win.x - safe.get_end().x) * k, 0.0f, s.x * 0.1f);
	}
	const float R = s.x - mr;
	const Vehicle *car = game_->vehicles().current();
	const bool driving = car != nullptr;
	const bool gun = driving && vehicle_spec(car->kind).gun;
	const bool near = !driving && game_->vehicles().nearby();
	const bool over = overlay();
	const bool dead = game_->player() && game_->player()->is_dead();
	auto set = [&](int id, const char *label, Vector2 pos, float r, bool shown) { buttons_[id] = { label, pos, r * u, id, shown }; };
	const bool foot = !driving && !over;
	set(FIRE, "FIRE", Vector2(R - 130 * u, s.y - 150 * u), 72, (foot || gun) && !over);
	set(SCOPE, "SCOPE", Vector2(R - 280 * u, s.y - 110 * u), 50, foot);
	set(JUMP, "JUMP", Vector2(R - 90 * u, s.y - 320 * u), 42, foot);
	set(CROUCH, "CROUCH", Vector2(R - 220 * u, s.y - 260 * u), 42, foot);
	set(RELOAD, "RELOAD", Vector2(R - 330 * u, s.y - 230 * u), 38, foot);
	set(KNIFE, "KNIFE", Vector2(R - 410 * u, s.y - 330 * u), 36, foot);
	set(GRENADE, "GRENADE", Vector2(R - 310 * u, s.y - 380 * u), 36, foot);
	set(WEAPON, "WEAPON", Vector2(R - 420 * u, s.y - 115 * u), 38, foot);
	set(MISSILE, "MISSILE", Vector2(R - 420 * u, s.y - 440 * u), 40, foot);
	// Getting in and out: a big gold button, so it is easy to find when it shows up.
	set(USE, driving ? "EXIT" : "DRIVE", driving ? Vector2(R - 90 * u, s.y - 330 * u) : Vector2(R - 170 * u, s.y - 480 * u), 54, (driving || near) && !over);
	set(BRAKE, "BRAKE", gun ? Vector2(R - 300 * u, s.y - 120 * u) : Vector2(R - 140 * u, s.y - 150 * u), gun ? 58 : 72, driving && !over);
	set(PAUSE, "II", Vector2(R - 40 * u, s.y * 0.5f - 40 * u), 26, !over);
	set(VIEW, "VIEW", Vector2(R - 40 * u, s.y * 0.5f - 110 * u), 26, foot);
	Vector2 c = s * 0.5f + Vector2(0, 90 * u);
	set(RESUME, "RESUME", c + Vector2(-130 * u, 0), 62, over && game_->paused() && !dead);
	set(RETRY, "RETRY", c + Vector2(-130 * u, 0), 62, over && !game_->paused() && !(game_->mission_over() && game_->mission_won()));
	set(MENU, "MENU", c + Vector2(130 * u, 0), 62, over && !(game_->mission_over() && game_->mission_won()));
	(void)ml;
}

int TouchControls::button_at(const Vector2 &p) const {
	for (const Button &b : buttons_)
		if (b.shown && p.distance_to(b.pos) < b.radius * 1.15f) return b.id;
	return -1;
}

void TouchControls::press(int id) {
	TouchState &t = game_->touch();
	switch (id) {
		case FIRE: t.fire = true; t.fire_held = true; buzz(12); break;
		case SCOPE: t.scope_toggle = true; break;
		case JUMP: t.jump = true; break;
		case CROUCH: t.crouch_toggle = true; break;
		case RELOAD: t.reload = true; break;
		case KNIFE: t.melee = true; buzz(30); break;
		case GRENADE: t.grenade = true; buzz(30); break;
		case USE: t.interact = true; buzz(20); break;
		case MISSILE: t.missile = true; buzz(40); break;
		case VIEW: t.view_next = true; break;
		case WEAPON: t.weapon_next = true; break;
		case BRAKE: t.brake = true; break;
		case PAUSE: game_->set_paused(true); break;
		case RESUME: game_->set_paused(false); break;
		case RETRY: game_->restart(); break;
		case MENU: game_->quit_to_menu(); break;
		default: break;
	}
}

void TouchControls::release(int id) {
	TouchState &t = game_->touch();
	if (id == FIRE) t.fire_held = false;
	if (id == BRAKE) t.brake = false;
}

void TouchControls::_process(double) {
	if (!game_ || !is_visible()) return;
	layout();
	queue_redraw();
}

void TouchControls::_input(const Ref<InputEvent> &event) {
	if (!game_ || game_->in_menu()) return;
	TouchState &t = game_->touch();
	Ref<InputEventScreenTouch> st = event;
	Ref<InputEventScreenDrag> sd = event;
	// Show on the first touch; on a computer, hide again once the keyboard, mouse or
	// a gamepad is used.
	if ((st.is_valid() || sd.is_valid()) && !t.active) set_active(true);
	if (t.active && !mobile_ && st.is_null() && sd.is_null()) {
		Ref<InputEventKey> k = event;
		Ref<InputEventMouseMotion> mm = event;
		Ref<InputEventMouseButton> mb = event;
		Ref<InputEventJoypadButton> jb = event;
		if ((k.is_valid() && k->is_pressed()) || (mm.is_valid() && mm->get_relative().length() > 6.0f) ||
				(mb.is_valid() && mb->is_pressed()) || (jb.is_valid() && jb->is_pressed()))
			set_active(false);
	}
	if (!t.active) return;
	layout();
	Vector2 size = get_size();

	if (st.is_valid()) {
		int f = st->get_index();
		Vector2 p = st->get_position();
		if (st->is_pressed()) {
			int b = button_at(p);
			if (overlay()) {
				if (b >= 0) press(b);
				else if (game_->mission_over() && game_->mission_won()) game_->skip_to_results();
				else if (game_->player() && game_->player()->is_dead()) game_->restart();
				get_viewport()->set_input_as_handled();
				return;
			}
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
			for (int i = 0; i < BUTTONS; i++) {
				if (pressed_[i] == f) {
					pressed_[i] = -1;
					release(i);
				}
			}
			if (f == stick_finger_) {
				stick_finger_ = -1;
				t.move = Vector2();
			}
			if (f == look_finger_) look_finger_ = -1;
		}
		get_viewport()->set_input_as_handled();
		return;
	}

	if (sd.is_valid()) {
		int f = sd->get_index();
		if (f == stick_finger_) {
			stick_pos_ = sd->get_position();
			float radius = 80.0f * size.y / 720.0f;
			Vector2 v = (stick_pos_ - stick_origin_) / radius;
			if (v.length() > 1.0f) v = v.normalized();
			t.move = v;
		} else if (f == look_finger_ || f == pressed_[FIRE]) {
			// Dragging from the fire button aims while it fires, as in most phone shooters.
			t.look_delta += sd->get_screen_relative();
		}
		get_viewport()->set_input_as_handled();
	}
}

void TouchControls::_draw() {
	Vector2 size = get_size();
	float u = size.y / 720.0f;
	Ref<Font> font = get_theme_default_font();
	if (overlay()) draw_rect(Rect2(Vector2(), size), Color(0, 0, 0, 0.25f));
	for (const Button &b : buttons_) {
		if (!b.shown) continue;
		bool down = pressed_[b.id] >= 0;
		if (b.id == USE) {
			// Gold and gently pulsing, so DRIVE / EXIT stands out from the rest.
			float pulse = 0.5f + 0.5f * std::sin(float(Time::get_singleton()->get_ticks_msec()) * 0.006f);
			draw_circle(b.pos, b.radius, Color(1.0f, 0.78f, 0.25f, down ? 0.6f : 0.32f + 0.15f * pulse));
			draw_arc(b.pos, b.radius, 0, 6.2832f, 40, Color(1.0f, 0.85f, 0.4f, 0.95f), 3.0f * u);
		} else {
			draw_circle(b.pos, b.radius, Color(1, 1, 1, down ? 0.35f : 0.16f));
			draw_arc(b.pos, b.radius, 0, 6.2832f, 40, Color(1, 1, 1, 0.5f), 2.0f * u);
		}
		int fs = int((b.radius < 30 * u ? 18 : 16) * u);
		while (fs > 9 && font->get_string_size(b.label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x > b.radius * 1.8f) fs--;
		draw_string(font, b.pos + Vector2(-b.radius, fs * 0.35f), b.label, HORIZONTAL_ALIGNMENT_CENTER, b.radius * 2, fs, Color(1, 1, 1, 0.9f));
		// How many missiles are left, under the button.
		if (b.id == MISSILE && game_->player())
			draw_string(font, b.pos + Vector2(-b.radius, b.radius + 18 * u), vformat("%d LEFT", game_->player()->missiles()), HORIZONTAL_ALIGNMENT_CENTER, b.radius * 2, int(14 * u), Color(1, 1, 1, 0.8f));
	}
	if (overlay()) return;
	if (stick_finger_ >= 0) {
		float radius = 80.0f * u;
		draw_circle(stick_origin_, radius, Color(1, 1, 1, 0.12f));
		draw_arc(stick_origin_, radius, 0, 6.2832f, 48, Color(1, 1, 1, 0.4f), 2.0f * u);
		Vector2 knob = stick_origin_ + (stick_pos_ - stick_origin_).limit_length(radius);
		draw_circle(knob, 30 * u, Color(1, 1, 1, 0.4f));
	} else {
		const char *hint = game_->vehicles().driving() ? "drag here to drive and steer" : "drag here to move";
		draw_string(font, Vector2(40 * u, size.y - 120 * u), hint, HORIZONTAL_ALIGNMENT_LEFT, -1, int(14 * u), Color(1, 1, 1, 0.45f));
	}
}

} // namespace zama
