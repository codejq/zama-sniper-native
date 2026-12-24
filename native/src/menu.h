// Main menu, mission select, Armoury, daily orders and medals, settings and the
// mission results screen. Drawn in code like the HUD (no textures); works with
// the mouse, the keyboard (arrows, Enter, Esc) and a gamepad (D-pad, A, B).
#pragma once

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/variant/rect2.hpp>

#include <vector>

namespace zama {

class ZamaGame;

class Menu : public godot::Control {
	GDCLASS(Menu, godot::Control)

public:
	// Android back: one page up; on the main page it does nothing (the app stays open).
	void back() ;
	enum Page { MAIN = 0, MISSIONS, ARMOURY, ORDERS, SETTINGS, RESULTS, PAGE_COUNT };
	void setup(ZamaGame *game, int page);
	void _draw() override;
	void _gui_input(const godot::Ref<godot::InputEvent> &event) override;
	void _unhandled_input(const godot::Ref<godot::InputEvent> &event) override;
	void _process(double delta) override;

protected:
	static void _bind_methods() {}

private:
	struct Item {
		godot::String label;
		godot::String detail;
		int action = 0;     // what activate() does
		int arg = 0;
		bool enabled = true;
		godot::Rect2 rect;
	};
	void build_items();
	void activate(int index);
	void go(int page);
	void move(int delta);
	void draw_background(const godot::Vector2 &size, float ui);
	void draw_header(const godot::Vector2 &size, float ui);
	void draw_star(const godot::Vector2 &c, float r, bool filled);
	void draw_panel(const godot::Rect2 &r, float ui);
	int level_for_background() const;

	// Font size in pixels: bigger on phones, where the menu would otherwise be too small to read.
	int px(float n, float ui) const { return int(n * ui * fscale_); }
	// The same, made smaller until `text` fits in `width`.
	int fit_px(const godot::String &text, float n, float ui, float width) const;
	void start_loading(int level);

	ZamaGame *game_ = nullptr;
	bool phone_ = false;      // phone or tablet: big letters, compact layout
	float fscale_ = 1.0f;
	int loading_level_ = -1;  // a mission was chosen: the loading screen is up
	bool loading_hold_ = false;   // --loading-shot: keep it up for a screenshot
	class LoadingScreen *loading_ = nullptr;
	int page_ = MAIN;
	int selected_ = 0;
	std::vector<Item> items_;
	float time_ = 0;
	godot::String flash_;
	float flash_timer_ = 0;
	int confirm_reset_ = 0;
	int focus_level_ = 0;
};

} // namespace zama
