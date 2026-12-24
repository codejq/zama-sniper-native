// Entry point Godot calls when it loads libzama (see game/zama.gdextension).
#include "audio.h"
#include "register_types.h"

#include "actors.h"
#include "game.h"
#include "hud.h"
#include "loading.h"
#include "materials.h"
#include "menu.h"
#include "player.h"

#include <gdextension_interface.h>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;

namespace zama {
void actors_clear_cache();
}

void initialize_zama_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
	// Runtime classes only run in the game, never inside the editor.
	GDREGISTER_RUNTIME_CLASS(zama::ZamaGame);
	GDREGISTER_RUNTIME_CLASS(zama::Player);
	GDREGISTER_RUNTIME_CLASS(zama::Robot);
	GDREGISTER_RUNTIME_CLASS(zama::Civilian);
	GDREGISTER_RUNTIME_CLASS(zama::Hud);
	GDREGISTER_RUNTIME_CLASS(zama::TouchControls);
	GDREGISTER_RUNTIME_CLASS(zama::Menu);
	GDREGISTER_RUNTIME_CLASS(zama::LoadingScreen);
}

void uninitialize_zama_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
	zama::Materials::clear();
	zama::actors_clear_cache();
	zama::sound().clear();
}

extern "C" {
GDExtensionBool GDE_EXPORT zama_library_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
	godot::GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);
	init_obj.register_initializer(initialize_zama_module);
	init_obj.register_terminator(uninitialize_zama_module);
	init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
	return init_obj.init();
}
}
