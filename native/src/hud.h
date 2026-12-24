// Heads-up display drawn in code (no textures): crosshair, scope, health, ammo,
// messages and the performance line (F3).
#pragma once

#include <godot_cpp/classes/control.hpp>

namespace zama {

class ZamaGame;

class Hud : public godot::Control {
	GDCLASS(Hud, godot::Control)

public:
	void setup(ZamaGame *game);
	void _draw() override;
	bool show_perf = true;

protected:
	static void _bind_methods() {}

private:
	ZamaGame *game_ = nullptr;
};

// On-screen controls for phones and tablets: left half = move stick, right half =
// look by dragging, buttons on the right for fire / scope / jump / crouch / reload,
// knife, grenade, weapon, missile, view and getting in or out of a vehicle. While driving the stick
// steers and drives and a BRAKE button pulls the handbrake. A pause button, and
// RESUME / RETRY / MENU buttons on the pause, death and failure screens.
//
// Always in the tree: it shows itself on the first touch and hides again when a
// keyboard, mouse or gamepad is used (a touchscreen laptop works both ways). On a
// phone or tablet it is on from the start.
class TouchControls : public godot::Control {
	GDCLASS(TouchControls, godot::Control)

public:
	void setup(ZamaGame *game);
	void _input(const godot::Ref<godot::InputEvent> &event) override;
	void _process(double delta) override;
	void _draw() override;

protected:
	static void _bind_methods() {}

private:
	struct Button { const char *label = ""; godot::Vector2 pos; float radius = 0; int id = 0; bool shown = false; };
	void layout();
	int button_at(const godot::Vector2 &p) const;
	void press(int id);
	void release(int id);
	void set_active(bool on);
	void buzz(int ms);
	bool overlay() const;

	ZamaGame *game_ = nullptr;
	bool mobile_ = false;
	static constexpr int BUTTONS = 16;
	Button buttons_[BUTTONS];
	int stick_finger_ = -1, look_finger_ = -1;
	godot::Vector2 stick_origin_, stick_pos_;
	int pressed_[BUTTONS];
};

} // namespace zama
