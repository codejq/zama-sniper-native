// Loading screen: shown the moment a mission (or the menu) is chosen, so the game
// never looks frozen while the next scene builds its world. Building happens on the
// main thread, so the screen is drawn first and the reload starts a few frames
// later; the new scene shows it again and fades it out once its first frames are up.
#pragma once

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/variant/string.hpp>

namespace zama {

class LoadingScreen : public godot::Control {
	GDCLASS(LoadingScreen, godot::Control)

public:
	// `level` is the mission being loaded (-1 for the menu).
	void setup(int level, bool fade_out);
	void _process(double delta) override;
	void _draw() override;
	// True when the screen has been drawn at least `frames` times.
	bool shown(int frames = 2) const { return drawn_ >= frames; }

protected:
	static void _bind_methods() {}

private:
	int level_ = -1;
	bool fade_out_ = false;   // fade away (in the newly loaded scene)
	float time_ = 0, alpha_ = 1.0f;
	int frames_ = 0, drawn_ = 0;
	godot::String tip_;
};

} // namespace zama
