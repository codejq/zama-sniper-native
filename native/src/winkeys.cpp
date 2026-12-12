// Windows asks "Do you want to turn on Sticky Keys / Filter Keys?" when Shift is
// pressed five times or held for eight seconds, which is exactly what sprinting and
// holding your breath do. While the game runs, the shortcut that opens that dialog is
// switched off (as Microsoft recommends for games), and put back when the game ends.
// Only the shortcuts are touched, and only while the feature itself is off, so
// players who use Sticky or Filter Keys keep them.
#include "winkeys.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace zama {
namespace {
bool saved = false;
STICKYKEYS sticky = { sizeof(STICKYKEYS), 0 };
TOGGLEKEYS toggle = { sizeof(TOGGLEKEYS), 0 };
FILTERKEYS filter = { sizeof(FILTERKEYS), 0 };
} // namespace

void block_accessibility_shortcuts(bool block) {
	if (block) {
		if (saved) return;
		SystemParametersInfo(SPI_GETSTICKYKEYS, sizeof(STICKYKEYS), &sticky, 0);
		SystemParametersInfo(SPI_GETTOGGLEKEYS, sizeof(TOGGLEKEYS), &toggle, 0);
		SystemParametersInfo(SPI_GETFILTERKEYS, sizeof(FILTERKEYS), &filter, 0);
		saved = true;
		if (!(sticky.dwFlags & SKF_STICKYKEYSON)) {
			STICKYKEYS s = sticky;
			s.dwFlags &= ~(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
			SystemParametersInfo(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &s, 0);
		}
		if (!(toggle.dwFlags & TKF_TOGGLEKEYSON)) {
			TOGGLEKEYS t = toggle;
			t.dwFlags &= ~(TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
			SystemParametersInfo(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &t, 0);
		}
		if (!(filter.dwFlags & FKF_FILTERKEYSON)) {
			FILTERKEYS f = filter;
			f.dwFlags &= ~(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
			SystemParametersInfo(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &f, 0);
		}
	} else if (saved) {
		SystemParametersInfo(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &sticky, 0);
		SystemParametersInfo(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &toggle, 0);
		SystemParametersInfo(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &filter, 0);
		saved = false;
	}
}

} // namespace zama
#else
namespace zama {
void block_accessibility_shortcuts(bool) {}
} // namespace zama
#endif
