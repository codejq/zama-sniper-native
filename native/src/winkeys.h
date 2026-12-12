#pragma once

namespace zama {

// Windows: stops holding or tapping Shift from opening the Sticky Keys / Filter Keys
// question while the game runs (true), and restores the user's settings (false).
// Does nothing on other systems.
void block_accessibility_shortcuts(bool block);

} // namespace zama
