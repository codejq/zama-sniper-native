#include "menu.h"

#include "game.h"
#include "levels.h"
#include "loading.h"
#include "progress.h"
#include "quality.h"
#include "audio.h"

#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_screen_touch.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/scene_tree.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

enum Action { A_NONE = 0, A_PLAY, A_PAGE, A_BUY, A_QUALITY, A_RESET, A_QUIT };

const Color GOLD(1.0f, 0.8f, 0.3f);
const Color TEXT(0.95f, 0.95f, 0.92f);
const Color DIM(0.95f, 0.95f, 0.92f, 0.55f);
const Color GOOD(0.5f, 0.95f, 0.55f);
const Color BAD(1.0f, 0.45f, 0.35f);

String time_text(float s) {
	int t = int(s + 0.5f);
	return vformat("%d:%02d", t / 60, t % 60);
}

} // namespace

void Menu::setup(ZamaGame *game, int page) {
	game_ = game;
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	phone_ = OS::get_singleton()->has_feature("mobile") || args.has("--touch");
	fscale_ = phone_ ? 1.7f : 1.0f;
	set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	set_mouse_filter(MOUSE_FILTER_STOP);
	set_focus_mode(FOCUS_ALL);
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	focus_level_ = std::clamp(Session::last_level, 0, LEVEL_COUNT - 1);
	Profile &p = Profile::get();
	// Main menu "continue" points at the first mission not yet finished.
	if (page == MAIN) {
		for (int l = 0; l < LEVEL_COUNT; l++) {
			if (p.level_unlocked(l)) focus_level_ = l;
		}
	}
	go(page);
	// Screenshots of the loading screen: --loading-shot puts it up and keeps it there.
	if (args.has("--loading-shot")) {
		start_loading(focus_level_);
		loading_hold_ = true;
	}
	if (p.streak_bonus_today() > 0) {
		flash_ = vformat("Welcome back! Day %d in a row: +%d credits", p.streak(), p.streak_bonus_today());
		flash_timer_ = 6.0f;
	}
	set_process(true);
}

void Menu::go(int page) {
	page_ = page;
	selected_ = 0;
	confirm_reset_ = 0;
	build_items();
	if (page_ == MISSIONS) {
		for (size_t i = 0; i < items_.size(); i++) {
			if (items_[i].action == A_PLAY && items_[i].arg == focus_level_) selected_ = int(i);
		}
	}
	queue_redraw();
}

void Menu::build_items() {
	items_.clear();
	Profile &p = Profile::get();
	auto add = [&](const String &label, int action, int arg, bool enabled = true, const String &detail = String()) {
		Item it;
		it.label = label;
		it.action = action;
		it.arg = arg;
		it.enabled = enabled;
		it.detail = detail;
		items_.push_back(it);
	};
	switch (page_) {
		case MAIN: {
			int next = focus_level_;
			bool all_done = p.stars(LEVEL_COUNT - 1) > 0;
			add(all_done ? vformat(U("PLAY · %s"), Levels::get(next).name) : vformat(U("CONTINUE · %d %s"), next + 1, Levels::get(next).name), A_PLAY, next);
			add("MISSIONS", A_PAGE, MISSIONS);
			add("ARMOURY", A_PAGE, ARMOURY);
			add("ORDERS & MEDALS", A_PAGE, ORDERS);
			add("SETTINGS", A_PAGE, SETTINGS);
			add("QUIT", A_QUIT, 0);
			break;
		}
		case MISSIONS:
			for (int l = 0; l < LEVEL_COUNT; l++) {
				const LevelDef &d = Levels::get(l);
				add(vformat("%d  %s", l + 1, d.name), A_PLAY, l, p.level_unlocked(l), d.region);
			}
			add("BACK", A_PAGE, MAIN);
			break;
		case ARMOURY:
			for (int u = 0; u < UP_COUNT; u++) {
				const UpgradeInfo &info = upgrade_info(u);
				add(info.name, A_BUY, u, true, info.effect);
			}
			add("BACK", A_PAGE, MAIN);
			break;
		case ORDERS:
			add("BACK", A_PAGE, MAIN);
			break;
		case SETTINGS: {
			QualityLevel q = Quality::load_or_detect(nullptr);
			add(vformat(U("GRAPHICS · %s"), Quality::preset(q).name), A_QUALITY, 0, true, "Applies from the next mission. F2 also changes it in game.");
			add(confirm_reset_ ? String(U("RESET CAREER · press again to confirm")) : String("RESET CAREER"), A_RESET, 0);
			add("BACK", A_PAGE, MAIN);
			break;
		}
		case RESULTS: {
			int l = Session::last_level;
			const MissionResult &r = Session::last_result;
			if (r.completed && l + 1 < LEVEL_COUNT && p.level_unlocked(l + 1)) add(vformat(U("NEXT · %s"), Levels::get(l + 1).name), A_PLAY, l + 1);
			add(r.completed ? "PLAY AGAIN" : "TRY AGAIN", A_PLAY, l);
			if (r.completed && l + 1 < LEVEL_COUNT && !p.level_unlocked(l + 1)) add(vformat(U("NEXT · %s"), Levels::get(l + 1).name), A_PLAY, l + 1, false, p.lock_reason(l + 1));
			add("ARMOURY", A_PAGE, ARMOURY);
			add("MISSIONS", A_PAGE, MISSIONS);
			add("MAIN MENU", A_PAGE, MAIN);
			break;
		}
		default: break;
	}
}

void Menu::activate(int index) {
	if (index < 0 || index >= int(items_.size())) return;
	Item &it = items_[index];
	Profile &p = Profile::get();
	if (!it.enabled) {
		if (it.action == A_PLAY) {
			flash_ = p.lock_reason(it.arg);
			flash_timer_ = 3.0f;
		}
		sound().dry_fire();
		return;
	}
	switch (it.action) {
		case A_PLAY:
			sound().pickup(true);
			start_loading(it.arg);
			break;
		case A_PAGE:
			sound().pickup(false);
			go(it.arg);
			break;
		case A_BUY: {
			const UpgradeInfo &info = upgrade_info(it.arg);
			if (p.upgrades[it.arg] >= info.max_level) {
				flash_ = vformat("%s is fully upgraded", info.name);
			} else if (p.rank() < info.rank) {
				flash_ = vformat("Reach rank %d (%s) to buy %s", info.rank, Profile::rank_name(info.rank), info.name);
			} else if (p.credits < p.next_cost(it.arg)) {
				flash_ = vformat("Need %d more credits: missions and daily orders earn them", int(p.next_cost(it.arg) - p.credits));
			} else if (p.buy(it.arg)) {
				flash_ = vformat("%s upgraded to level %d", info.name, p.upgrades[it.arg]);
				sound().pickup(true);
				flash_timer_ = 3.0f;
				queue_redraw();
				return;
			}
			sound().dry_fire();
			flash_timer_ = 3.0f;
			break;
		}
		case A_QUALITY: {
			QualityLevel q = Quality::next(Quality::load_or_detect(nullptr));
			Quality::save(q);
			int sel = selected_;
			build_items();
			selected_ = sel;
			sound().pickup(false);
			break;
		}
		case A_RESET:
			if (confirm_reset_ == 0) {
				confirm_reset_ = 1;
				int sel = selected_;
				build_items();
				selected_ = sel;
			} else {
				p.reset();
				flash_ = "Career reset";
				flash_timer_ = 3.0f;
				go(MAIN);
			}
			break;
		case A_QUIT:
			get_tree()->quit();
			break;
		default: break;
	}
	queue_redraw();
}

void Menu::move(int delta) {
	if (items_.empty()) return;
	selected_ = (selected_ + delta + int(items_.size())) % int(items_.size());
	if (items_[selected_].action == A_PLAY) focus_level_ = items_[selected_].arg;
	if (confirm_reset_ && items_[selected_].action != A_RESET) {
		confirm_reset_ = 0;
		int sel = selected_;
		build_items();
		selected_ = sel;
	}
	sound().tone(660.0f, 0.04f, 0.05f);
	queue_redraw();
}

void Menu::back() {
	if (page_ != MAIN) go(MAIN);
}

int Menu::fit_px(const String &text, float n, float ui, float width) const {
	Ref<Font> font = get_theme_default_font();
	int f = px(n, ui);
	if (width <= 0 || font.is_null()) return f;
	while (f > 9 && font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, f).x > width) f--;
	return f;
}

// The mission is built on the main thread, which holds the screen still for a few
// seconds (longer on phones). Put the loading screen up first, then reload once it
// has been drawn (see _process).
void Menu::start_loading(int level) {
	if (loading_level_ >= 0) return;
	loading_level_ = level;
	loading_ = memnew(LoadingScreen);
	add_child(loading_);
	loading_->setup(level, false);
}

void Menu::_unhandled_input(const Ref<InputEvent> &event) {
	if (loading_level_ >= 0) { accept_event(); return; }
	if (event->is_action_pressed("ui_down") || event->is_action_pressed("move_back")) { move(1); accept_event(); }
	else if (event->is_action_pressed("ui_up") || event->is_action_pressed("move_forward")) { move(-1); accept_event(); }
	else if (event->is_action_pressed("ui_accept") || event->is_action_pressed("jump") || event->is_action_pressed("interact")) { activate(selected_); accept_event(); }
	else if (event->is_action_pressed("ui_cancel") || event->is_action_pressed("crouch")) {
		if (page_ != MAIN) go(MAIN);
		accept_event();
	}
}

void Menu::_gui_input(const Ref<InputEvent> &event) {
	if (loading_level_ >= 0) return;
	Ref<InputEventMouseMotion> mm = event;
	if (mm.is_valid()) {
		for (size_t i = 0; i < items_.size(); i++) {
			if (items_[i].rect.has_point(mm->get_position()) && selected_ != int(i)) {
				selected_ = int(i);
				if (items_[i].action == A_PLAY) focus_level_ = items_[i].arg;
				queue_redraw();
			}
		}
	}
	// A tap works like a click (touch is not turned into mouse clicks: see project.godot).
	Ref<InputEventScreenTouch> st = event;
	Ref<InputEventMouseButton> mb = event;
	bool tap = st.is_valid() && st->is_pressed();
	if (tap || (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MOUSE_BUTTON_LEFT)) {
		Vector2 at = tap ? st->get_position() : mb->get_position();
		for (size_t i = 0; i < items_.size(); i++) {
			if (items_[i].rect.has_point(at)) {
				selected_ = int(i);
				activate(int(i));
				break;
			}
		}
	}
}

void Menu::_process(double delta) {
	time_ += float(delta);
	if (loading_level_ >= 0 && loading_ && loading_->shown(3) && !loading_hold_) {
		int level = loading_level_;
		loading_level_ = -2;   // only once
		game_->start_level(level);
		return;
	}
	if (flash_timer_ > 0) {
		flash_timer_ -= float(delta);
		if (flash_timer_ <= 0) flash_ = "";
	}
	sound().update(time_);
	queue_redraw();
}

int Menu::level_for_background() const {
	if (page_ == RESULTS) return Session::last_level;
	return std::clamp(focus_level_, 0, LEVEL_COUNT - 1);
}

void Menu::draw_star(const Vector2 &c, float r, bool filled) {
	PackedVector2Array pts;
	for (int i = 0; i < 10; i++) {
		float a = -1.5708f + float(i) * 0.6283f;
		float rr = i % 2 == 0 ? r : r * 0.45f;
		pts.push_back(c + Vector2(std::cos(a), std::sin(a)) * rr);
	}
	if (filled) {
		draw_colored_polygon(pts, GOLD);
	} else {
		pts.push_back(pts[0]);
		draw_polyline(pts, Color(1, 1, 1, 0.35f), std::max(1.0f, r * 0.12f));
	}
}

void Menu::draw_panel(const Rect2 &r, float ui) {
	draw_rect(r, Color(0.04f, 0.05f, 0.06f, 0.72f));
	draw_rect(r, Color(1, 1, 1, 0.08f), false, 1.0f * ui);
}

void Menu::draw_background(const Vector2 &size, float ui) {
	const WorldStyle &s = Levels::get(level_for_background()).style;
	// Sky gradient in strips, from the level's own colours.
	// Each band is a quad with its colours on the corners, so the GPU (or the
	// software rasterizer) blends it smoothly and no seams show between bands.
	auto vgradient = [this](const Rect2 &r, const Color &top, const Color &bottom) {
		PackedVector2Array pts;
		pts.push_back(r.position);
		pts.push_back(Vector2(r.position.x + r.size.x, r.position.y));
		pts.push_back(r.position + r.size);
		pts.push_back(Vector2(r.position.x, r.position.y + r.size.y));
		PackedColorArray cols;
		cols.push_back(top);
		cols.push_back(top);
		cols.push_back(bottom);
		cols.push_back(bottom);
		draw_polygon(pts, cols);
	};
	const int strips = 8;
	auto sky_at = [&](float t) {
		Color c = s.sky_top.lerp(s.sky_horizon, std::pow(t, 0.8f));
		if (s.hdr_sky) c = Color(0.28f, 0.48f, 0.82f).lerp(Color(0.75f, 0.83f, 0.9f), t);
		return c * Color(0.8f, 0.8f, 0.8f, 1.0f);
	};
	for (int i = 0; i < strips; i++) {
		float t0 = float(i) / float(strips), t1 = float(i + 1) / float(strips);
		vgradient(Rect2(0, size.y * 0.7f * t0, size.x, size.y * 0.7f * (t1 - t0)), sky_at(t0), sky_at(t1));
	}
	// Sun (or moon) low on the horizon.
	float sun_y = size.y * (0.62f - 0.45f * std::clamp(s.sun_elevation / 60.0f, 0.0f, 1.0f));
	Vector2 sun(size.x * 0.78f, sun_y);
	for (int k = 4; k >= 1; k--) draw_circle(sun, 18.0f * ui * k, Color(s.sun_color.r, s.sun_color.g, s.sun_color.b, 0.05f));
	draw_circle(sun, 16.0f * ui, s.sun_color.lerp(Color(1, 1, 1), 0.4f));
	// Three ridges of hills, the far ones lighter (haze).
	for (int layer = 0; layer < 3; layer++) {
		PackedVector2Array pts;
		float base = size.y * (0.5f + 0.12f * layer);
		float amp = size.y * (0.1f - 0.02f * layer) * (s.ridge > 0.4f ? 1.4f : 1.0f);
		pts.push_back(Vector2(0, size.y));
		for (int i = 0; i <= 48; i++) {
			float x = size.x * float(i) / 48.0f;
			float n = std::sin(x * 0.006f / ui + layer * 1.7f + 0.3f * time_ * 0.0f) * 0.55f + std::sin(x * 0.017f / ui + layer * 3.1f) * 0.3f + std::sin(x * 0.041f / ui + layer) * 0.15f;
			if (s.ridge > 0.4f) n = 1.0f - std::abs(n) * 1.6f;
			pts.push_back(Vector2(x, base - n * amp));
		}
		pts.push_back(Vector2(size.x, size.y));
		Color ground = s.grass_tint * Color(0.25f, 0.3f, 0.22f);
		if (s.snow > 0.5f) ground = Color(0.75f, 0.8f, 0.86f);
		if (s.sand_cover > 0.5f) ground = Color(0.62f, 0.5f, 0.34f);
		if (s.lava) ground = Color(0.12f, 0.1f, 0.1f);
		Color c = ground.lerp(s.fog_color, 0.65f - 0.28f * layer);
		c.a = 1.0f;
		draw_colored_polygon(pts, c);
	}
	// Darken for the text.
	{
		PackedVector2Array pts;
		pts.push_back(Vector2(0, 0));
		pts.push_back(Vector2(size.x * 0.75f, 0));
		pts.push_back(Vector2(size.x * 0.75f, size.y));
		pts.push_back(Vector2(0, size.y));
		PackedColorArray cols;
		cols.push_back(Color(0, 0, 0, 0.4f));
		cols.push_back(Color(0, 0, 0, 0));
		cols.push_back(Color(0, 0, 0, 0));
		cols.push_back(Color(0, 0, 0, 0.4f));
		draw_polygon(pts, cols);
	}
	draw_rect(Rect2(Vector2(), size), Color(0, 0, 0, 0.15f));
}

void Menu::draw_header(const Vector2 &size, float ui) {
	Ref<Font> font = get_theme_default_font();
	Profile &p = Profile::get();
	static const char *titles[PAGE_COUNT] = { "", "MISSIONS", "ARMOURY", "ORDERS & MEDALS", "SETTINGS", "" };
	if (phone_) {
		// Phone: the title and the career card in one band across the top, big enough
		// to read; the page name takes the subtitle's place.
		draw_string(font, Vector2(40, 66) * ui, "ZAMA SNIPER", HORIZONTAL_ALIGNMENT_LEFT, -1, int(40 * ui * fscale_), TEXT);
		if (titles[page_][0]) draw_string(font, Vector2(42, 112) * ui, titles[page_], HORIZONTAL_ALIGNMENT_LEFT, -1, px(20, ui), GOLD);
		else draw_string(font, Vector2(42, 108) * ui, U("SEVEN WORLDS · a sniper's campaign"), HORIZONTAL_ALIGNMENT_LEFT, -1, px(13, ui), DIM);
		float cw = std::min(520 * ui, size.x * 0.42f);
		Rect2 card(size.x - cw - 30 * ui, 16 * ui, cw, 118 * ui);
		draw_panel(card, ui);
		float iw = cw - 36 * ui;
		int r = p.rank();
		String rank = vformat(U("RANK %d · %s"), r, Profile::rank_name(r));
		draw_string(font, card.position + Vector2(18, 38) * ui, rank, HORIZONTAL_ALIGNMENT_LEFT, -1, fit_px(rank, 17, ui, iw), GOLD);
		Rect2 bar(card.position + Vector2(18, 52) * ui, Vector2(iw, 9 * ui));
		draw_rect(bar, Color(1, 1, 1, 0.12f));
		draw_rect(Rect2(bar.position, Vector2(bar.size.x * p.rank_progress(), bar.size.y)), GOLD);
		String xp = r >= Profile::MAX_RANK ? String("MAX RANK") : vformat("%d / %d XP", int(p.xp), Profile::xp_for_rank(r + 1));
		String credits = vformat(U("%d CREDITS · %d/%d STARS"), int(p.credits), p.total_stars(), LEVEL_COUNT * 3);
		draw_string(font, card.position + Vector2(18, 92) * ui, xp, HORIZONTAL_ALIGNMENT_LEFT, -1, fit_px(xp, 13, ui, iw * 0.4f), DIM);
		draw_string(font, card.position + Vector2(18, 92) * ui, credits, HORIZONTAL_ALIGNMENT_RIGHT, iw, fit_px(credits, 13, ui, iw * 0.58f), TEXT);
		return;
	}
	draw_string(font, Vector2(60, 78) * ui, "ZAMA SNIPER", HORIZONTAL_ALIGNMENT_LEFT, -1, px(46, ui), TEXT);
	draw_string(font, Vector2(62, 104) * ui, U("SEVEN WORLDS · a sniper's campaign"), HORIZONTAL_ALIGNMENT_LEFT, -1, px(15, ui), DIM);
	if (titles[page_][0]) draw_string(font, Vector2(60, 150) * ui, titles[page_], HORIZONTAL_ALIGNMENT_LEFT, -1, px(22, ui), GOLD);
	// Career card, top right.
	Rect2 card(size.x - 420 * ui, 30 * ui, 380 * ui, 92 * ui);
	draw_panel(card, ui);
	int r = p.rank();
	draw_string(font, card.position + Vector2(16, 30) * ui, vformat(U("RANK %d · %s"), r, Profile::rank_name(r)), HORIZONTAL_ALIGNMENT_LEFT, -1, px(18, ui), GOLD);
	Rect2 bar(card.position + Vector2(16, 42) * ui, Vector2(348, 8) * ui);
	draw_rect(bar, Color(1, 1, 1, 0.12f));
	draw_rect(Rect2(bar.position, Vector2(bar.size.x * p.rank_progress(), bar.size.y)), GOLD);
	String xp = r >= Profile::MAX_RANK ? String("MAX RANK") : vformat("%d / %d XP", int(p.xp), Profile::xp_for_rank(r + 1));
	draw_string(font, card.position + Vector2(16, 70) * ui, xp, HORIZONTAL_ALIGNMENT_LEFT, -1, px(13, ui), DIM);
	draw_string(font, card.position + Vector2(16, 70) * ui, vformat("%d CREDITS", int(p.credits)), HORIZONTAL_ALIGNMENT_RIGHT, 348 * ui, px(15, ui), TEXT);
	draw_star(card.position + Vector2(200, 64) * ui, 7 * ui, true);
	draw_string(font, card.position + Vector2(212, 70) * ui, vformat("%d / %d", p.total_stars(), LEVEL_COUNT * 3), HORIZONTAL_ALIGNMENT_LEFT, -1, px(13, ui), TEXT);
	if (p.streak() > 1) draw_string(font, card.position + Vector2(16, 88) * ui, vformat("Day streak: %d", p.streak()), HORIZONTAL_ALIGNMENT_LEFT, -1, px(12, ui), GOOD);
}

void Menu::_draw() {
	Vector2 size = get_size();
	float ui = std::max(0.6f, size.y / 720.0f);
	Ref<Font> font = get_theme_default_font();
	Profile &p = Profile::get();
	draw_background(size, ui);
	draw_header(size, ui);

	// Items: a column on the left.
	float y = (page_ == MAIN ? 200.0f : 172.0f) * ui;
	float h = (page_ == MISSIONS ? 50.0f : (page_ == ARMOURY ? 44.0f : 48.0f)) * ui;
	float w = 440 * ui;
	float x0 = 60 * ui;
	if (phone_) {
		// Phone: wider, taller buttons that fill the height under the header.
		x0 = 40 * ui;
		w = std::min(600 * ui, size.x * 0.42f);
		y = 148 * ui;
		h = std::min(88 * ui, (size.y - y - 34 * ui) / float(std::max<size_t>(1, items_.size())));
	}
	if (page_ == RESULTS) {
		// Results: the buttons stand in a column on the right, under the career card.
		w = phone_ ? std::min(440 * ui, size.x * 0.32f) : std::min(320 * ui, size.x * 0.26f);
		if (phone_) h = std::min(76 * ui, (size.y - 190 * ui) / float(std::max<size_t>(1, items_.size())));
		x0 = size.x - w - (phone_ ? 30 : 40) * ui;
		y = size.y - (items_.size() * h) - (phone_ ? 30 : 40) * ui;
	}
	if (page_ == ORDERS) {
		if (phone_) h = 76 * ui;
		y = size.y - h - (phone_ ? 20 : 30) * ui;
	}
	// On a phone the list shows only the names; the panel beside it has the details.
	const bool details = !phone_;
	for (size_t i = 0; i < items_.size(); i++) {
		Item &it = items_[i];
		it.rect = Rect2(x0, y, w, h - 6 * ui);
		bool sel = int(i) == selected_;
		draw_rect(it.rect, sel ? Color(1.0f, 0.8f, 0.3f, 0.22f) : Color(0, 0, 0, 0.35f));
		if (sel) draw_rect(Rect2(it.rect.position, Vector2(4 * ui, it.rect.size.y)), GOLD);
		Color tc = it.enabled ? TEXT : Color(1, 1, 1, 0.35f);
		bool two_lines = details && !it.detail.is_empty() && page_ != SETTINGS;
		// Room on the right for stars, upgrade pips and prices.
		float right = (page_ == MISSIONS && it.action == A_PLAY) ? (phone_ ? 130.0f : 140.0f) * ui
				: (page_ == ARMOURY && it.action == A_BUY) ? (phone_ ? 220.0f : 180.0f) * ui : 30 * ui;
		int lfs = fit_px(it.label, phone_ ? 18.0f : 17.0f, ui, w - 16 * ui - right);
		float ty = it.rect.position.y + it.rect.size.y * 0.5f + lfs * 0.36f;
		draw_string(font, Vector2(it.rect.position.x + 16 * ui, ty - (two_lines ? 6.0f * ui : 0.0f)), it.label, HORIZONTAL_ALIGNMENT_LEFT, -1, lfs, tc);
		if (page_ == MISSIONS && it.action == A_PLAY) {
			if (details) draw_string(font, Vector2(it.rect.position.x + 16 * ui, ty + 10 * ui), it.detail, HORIZONTAL_ALIGNMENT_LEFT, -1, px(11, ui), DIM);
			int mask = p.stars_[it.arg];
			float sr = phone_ ? 12 * ui : 8 * ui;
			for (int s = 0; s < 3; s++) draw_star(Vector2(it.rect.position.x + w - (phone_ ? 110 : 80) * ui + s * sr * 2.75f, it.rect.position.y + it.rect.size.y * 0.5f), sr, mask & (1 << s));
			if (!it.enabled) draw_string(font, Vector2(it.rect.position.x, ty), "LOCKED", HORIZONTAL_ALIGNMENT_RIGHT, w - (phone_ ? 130 : 100) * ui, px(11, ui), BAD);
		}
		if (page_ == ARMOURY && it.action == A_BUY) {
			const UpgradeInfo &info = upgrade_info(it.arg);
			int lvl = p.upgrades[it.arg];
			float pip = phone_ ? 14 * ui : 16 * ui;
			for (int k = 0; k < info.max_level; k++) {
				Rect2 pr(it.rect.position + Vector2(w - (phone_ ? 210 : 150) * ui + k * pip, it.rect.size.y * 0.5f - 5 * ui), Vector2(pip - 4 * ui, 10 * ui));
				draw_rect(pr, k < lvl ? GOLD : Color(1, 1, 1, 0.18f));
			}
			String cost = lvl >= info.max_level ? String("MAX") : vformat("%d", p.next_cost(it.arg));
			Color cc = lvl >= info.max_level ? GOOD : (p.can_buy(it.arg) ? TEXT : BAD);
			draw_string(font, Vector2(it.rect.position.x, ty), cost, HORIZONTAL_ALIGNMENT_RIGHT, w - 12 * ui, px(14, ui), cc);
			if (details) draw_string(font, Vector2(it.rect.position.x + 16 * ui, ty + 11 * ui), it.detail, HORIZONTAL_ALIGNMENT_LEFT, w - 180 * ui, px(11, ui), DIM);
		}
		y += h;
	}

	// Right panel: what the selection is about.
	Rect2 panel(560 * ui, 150 * ui, size.x - 600 * ui, size.y - 200 * ui);
	if (phone_) {
		float px0 = x0 + w + 24 * ui;
		panel = Rect2(px0, 148 * ui, size.x - px0 - 30 * ui, size.y - 148 * ui - 34 * ui);
	}
	Vector2 at = panel.position + Vector2(22, 36) * ui * (phone_ ? 1.2f : 1.0f);
	float pw = panel.size.x - 44 * ui;
	// A line of text, shrunk if it would run past the panel.
	auto line = [&](const String &t, int fs, const Color &c, float gap = 0) {
		int f = fit_px(t, float(fs), ui, pw);
		draw_string(font, at, t, HORIZONTAL_ALIGNMENT_LEFT, -1, f, c);
		at.y += float(f) + (10 + gap) * ui;
	};
	auto para = [&](const String &t, int fs, const Color &c) {
		int lines = int(std::ceil(font->get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, px(fs, ui)).x / pw)) + 1;
		draw_multiline_string(font, at, t, HORIZONTAL_ALIGNMENT_LEFT, pw, px(fs, ui), -1, c);
		at.y += lines * (fs * fscale_ + 6) * ui + 6 * ui;
	};

	if (page_ == MAIN) {
		draw_panel(panel, ui);
		line("TODAY'S ORDERS", 16, GOLD, 4);
		for (int i = 0; i < 3; i++) {
			const DailyOrder &d = p.daily(i);
			bool done = p.daily_done(i);
			line(Profile::daily_text(d), 15, done ? GOOD : TEXT);
			Rect2 bar(at - Vector2(0, 16 * ui), Vector2(pw * 0.6f, 5 * ui));
			draw_rect(bar, Color(1, 1, 1, 0.12f));
			draw_rect(Rect2(bar.position, Vector2(bar.size.x * std::min(1.0f, float(p.daily_progress(i)) / float(std::max(1, d.goal))), bar.size.y)), done ? GOOD : GOLD);
			draw_string(font, bar.position + Vector2(pw * 0.62f, 6 * ui), done ? String("DONE") : vformat("+%d XP  +%d credits", d.xp, d.credits), HORIZONTAL_ALIGNMENT_LEFT, -1, px(12, ui), done ? GOOD : DIM);
			at.y += (phone_ ? 20 : 8) * ui;
		}
		at.y += 10 * ui;
		line("CAREER", 16, GOLD, 4);
		line(vformat(U("Missions won %d · kills %d · headshots %d"), p.missions_won, int(p.total_kills), int(p.total_headshots)), 14, TEXT);
		line(vformat(U("Tanks %d · vehicle kills %d · knife %d · longest shot %d m"), int(p.total_tanks), int(p.total_vehicle_kills), int(p.total_knife), int(p.longest_shot)), 14, TEXT);
		int ach = 0;
		for (int i = 0; i < achievement_count(); i++) ach += p.has_achievement(i) ? 1 : 0;
		line(vformat("Medals %d / %d", ach, achievement_count()), 14, TEXT);
		at.y += 10 * ui;
		// A phone has no room for the controls here; the game shows its buttons.
		if (!phone_) line("CONTROLS", 16, GOLD, 4);
		// The menu comes before a level sets touch_ui(), so check the same way here.
		if (phone_) {
		} else if (OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->get_cmdline_user_args().has("--touch"))
			para(U("Left stick moves · drag on the right to look · FIRE, SCOPE, JUMP, CROUCH, RELOAD, KNIFE, GRENADE and WEAPON buttons · DRIVE next to a vehicle · II pauses"), 13, DIM);
		else
			para(U("WASD / arrows move · mouse aims · left click fires · right click scope · F knife · G grenade · E enter or leave a vehicle · Q switch weapon · H medkit · Esc pause"), 13, DIM);
	} else if (page_ == MISSIONS) {
		const LevelDef &d = Levels::get(focus_level_);
		draw_panel(panel, ui);
		line(vformat("%d  %s", focus_level_ + 1, d.name), 26, TEXT);
		line(d.region, 14, GOLD, 4);
		para(d.briefing, 14, TEXT);
		line(vformat("Objective: %s", Levels::objective_name(d.objective)), 15, TEXT);
		String rides;
		if (d.jeeps) rides += vformat("%d jeep%s ", d.jeeps, d.jeeps > 1 ? "s" : "");
		if (d.bikes) rides += vformat("%d quad bike%s ", d.bikes, d.bikes > 1 ? "s" : "");
		if (d.trucks) rides += vformat("%d armoured truck ", d.trucks);
		if (!rides.is_empty()) line("Vehicles: " + rides, 14, DIM);
		at.y += 6 * ui;
		int mask = p.stars_[focus_level_];
		String star_lines[3] = { "Complete the mission", vformat("Finish within %s", time_text(d.par_seconds)), Levels::bonus_text(d) };
		for (int s = 0; s < 3; s++) {
			draw_star(at + Vector2(8 * ui, -6 * ui), 8 * ui, mask & (1 << s));
			draw_string(font, at + Vector2(24 * ui, 0), star_lines[s], HORIZONTAL_ALIGNMENT_LEFT, pw, px(14, ui), (mask & (1 << s)) ? GOLD : TEXT);
			at.y += 24 * ui;
		}
		at.y += 6 * ui;
		if (p.best_score[focus_level_] > 0) line(vformat(U("Best score %d · best time %s"), p.best_score[focus_level_], time_text(p.best_time[focus_level_])), 14, DIM);
		if (!p.level_unlocked(focus_level_)) line(U("Locked · ") + p.lock_reason(focus_level_), 15, BAD);
	} else if (page_ == ARMOURY) {
		draw_panel(panel, ui);
		line(vformat("%d CREDITS", int(p.credits)), 22, GOLD);
		para("Credits come only from playing: missions, stars, daily orders and medals. Every upgrade lasts for the whole career.", 13, DIM);
		if (selected_ >= 0 && selected_ < int(items_.size()) && items_[selected_].action == A_BUY) {
			int u = items_[selected_].arg;
			const UpgradeInfo &info = upgrade_info(u);
			at.y += 8 * ui;
			line(info.name, 20, TEXT);
			line(vformat("Level %d of %d", p.upgrades[u], info.max_level), 14, DIM);
			line(info.effect, 15, TEXT);
			if (p.upgrades[u] < info.max_level) {
				line(vformat("Next level: %d credits", p.next_cost(u)), 15, p.can_buy(u) ? GOOD : TEXT);
				if (p.rank() < info.rank) line(vformat("Needs rank %d (%s)", info.rank, Profile::rank_name(info.rank)), 14, BAD);
				else line("Enter or click to buy", 13, DIM);
			} else {
				line("Fully upgraded", 15, GOOD);
			}
		}
	} else if (page_ == ORDERS) {
		Rect2 full(60 * ui, 170 * ui, size.x - 120 * ui, size.y - 260 * ui);
		if (phone_) full = Rect2(40 * ui, 146 * ui, size.x - 80 * ui, size.y - 146 * ui - h - 34 * ui);
		draw_panel(full, ui);
		at = full.position + Vector2(22, 34) * ui;
		pw = full.size.x - 44 * ui;
		line(vformat(U("TODAY'S ORDERS · new orders every day · streak %d"), p.streak()), 16, GOLD, 2);
		for (int i = 0; i < 3; i++) {
			const DailyOrder &d = p.daily(i);
			bool done = p.daily_done(i);
			String t = vformat("%s  (%d / %d)  +%d XP +%d credits", Profile::daily_text(d), p.daily_progress(i), d.goal, d.xp, d.credits);
			line(done ? U("✓ ") + t : t, 14, done ? GOOD : TEXT);
		}
		at.y += 8 * ui;
		line(vformat(U("MEDALS · +100 credits each")), 16, GOLD, 2);
		// A phone shows just the medal names, in three columns, big enough to read.
		const int cols = phone_ ? 3 : 2;
		float col_w = pw / float(cols);
		Vector2 base = at;
		int n = achievement_count();
		int per_col = (n + cols - 1) / cols;
		float row_h = std::min(20.0f * ui * fscale_, (full.position.y + full.size.y - base.y - 10 * ui) / float(per_col));
		for (int i = 0; i < n; i++) {
			const Achievement &a = achievement(i);
			bool got = p.has_achievement(i);
			Vector2 pos = base + Vector2((i / per_col) * col_w, (i % per_col) * row_h);
			draw_circle(pos + Vector2(6 * ui, -5 * ui), 5 * ui, got ? GOLD : Color(1, 1, 1, 0.15f));
			String t = phone_ ? String(a.name) : vformat(U("%s · %s"), a.name, a.desc);
			draw_string(font, pos + Vector2(18 * ui, 0), t, HORIZONTAL_ALIGNMENT_LEFT, -1, fit_px(t, std::min(12.5f, row_h / ui / fscale_ * 0.8f), ui, col_w - 24 * ui), got ? TEXT : DIM);
		}
	} else if (page_ == SETTINGS) {
		draw_panel(panel, ui);
		QualityLevel q = Quality::load_or_detect(nullptr);
		const QualityPreset &qp = Quality::preset(q);
		line(vformat("Graphics: %s", qp.name), 20, TEXT);
		para("Potato is for computers with no graphics card: the processor draws everything, so it keeps the view short and the effects light. Ultra adds longer shadows, ambient light bounce and light shafts in fog.", 13, DIM);
		if (Quality::software_renderer()) line("No graphics card found: Potato is recommended", 14, GOLD);
		line(vformat(U("Renderer: %s"), Quality::compat_renderer() ? "OpenGL compatibility" : "Vulkan / Direct3D (Forward+)"), 13, DIM);
		at.y += 10 * ui;
		para("In game: F2 cycles the graphics level, F3 shows the frame rate line. Auto quality lowers the resolution by itself when the frame rate drops.", 13, DIM);
	} else if (page_ == RESULTS) {
		const MissionResult &r = Session::last_result;
		const RunStats &run = Session::last_run;
		const LevelDef &d = Levels::get(Session::last_level);
		Rect2 full(40 * ui, 150 * ui, size.x - std::min(320 * ui, size.x * 0.26f) - 120 * ui, size.y - 190 * ui);
		if (phone_) full = Rect2(30 * ui, 146 * ui, x0 - 60 * ui, size.y - 146 * ui - 30 * ui);
		draw_panel(full, ui);
		at = full.position + Vector2(24, 44) * ui;
		pw = full.size.x - 48 * ui;
		line(r.completed ? vformat(U("MISSION COMPLETE · %s"), d.name) : vformat(U("MISSION FAILED · %s"), d.name), 28, r.completed ? GOLD : BAD);
		if (r.completed) {
			String labels[3] = { "Complete", vformat("Par %s", time_text(d.par_seconds)), Levels::bonus_text(d) };
			bool got[3] = { true, r.star_time, r.star_bonus };
			for (int s = 0; s < 3; s++) {
				Vector2 c = at + Vector2(30 * ui + s * 200 * ui, 4 * ui);
				// Stars pop in one after another.
				float k = std::clamp((time_ - 0.4f - s * 0.45f) * 3.0f, 0.0f, 1.0f);
				draw_star(c, 22 * ui * (got[s] ? (0.6f + 0.4f * k) : 1.0f), got[s] && k > 0.0f);
				draw_string(font, c + Vector2(-90 * ui, 42 * ui), labels[s], HORIZONTAL_ALIGNMENT_CENTER, 180 * ui, px(12, ui), got[s] ? GOLD : DIM);
			}
			at.y += 70 * ui;
		}
		line(vformat(U("Score %d%s · time %s · kills %d · headshots %d · accuracy %d%%"), run.score, r.new_best ? " (new best)" : "", time_text(run.time), run.kills, run.headshots, int(run.accuracy())), 16, TEXT);
		line(vformat(U("Longest shot %d m · best combo x%d · knife %d · grenade %d · vehicle %d · tanks %d"), int(run.longest), run.best_combo, run.melee_kills, run.grenade_kills, run.vehicle_kills, run.tanks), 14, DIM);
		line(vformat("+%d XP    +%d credits", r.xp, r.credits), 20, GOLD);
		if (r.rank_after > r.rank_before) line(vformat("PROMOTED to rank %d: %s", r.rank_after, Profile::rank_name(r.rank_after)), 18, GOOD);
		for (int a : r.new_achievements) line(vformat(U("Medal earned: %s · %s (+100 credits)"), achievement(a).name, achievement(a).desc), 14, GOOD);
		for (const String &n : r.notes) line(n, 14, GOOD);
		if (r.completed && Session::last_level + 1 < LEVEL_COUNT && p.level_unlocked(Session::last_level + 1) && !(p.stars_[Session::last_level + 1] & 1))
			line(vformat("New mission unlocked: %s", Levels::get(Session::last_level + 1).name), 15, GOLD);
	}

	if (!flash_.is_empty()) {
		Vector2 fs = font->get_string_size(flash_, HORIZONTAL_ALIGNMENT_LEFT, -1, px(16, ui));
		float fh = float(px(16, ui));
		Rect2 r(Vector2((size.x - fs.x) * 0.5f - 16 * ui, size.y - 30 * ui - fh * 2.1f), Vector2(fs.x + 32 * ui, fh * 2.1f));
		draw_rect(r, Color(0, 0, 0, 0.75f));
		draw_string(font, r.position + Vector2(16 * ui, fh * 1.4f), flash_, HORIZONTAL_ALIGNMENT_LEFT, -1, px(16, ui), GOLD);
	}
	if (!phone_) draw_string(font, Vector2(0, size.y - 10 * ui), U("↑ ↓ choose · Enter select · Esc back"), HORIZONTAL_ALIGNMENT_RIGHT, size.x - 20 * ui, px(11, ui), Color(1, 1, 1, 0.35f));
}

} // namespace zama
