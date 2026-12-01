// Window basics the Electron app had for free (overnight 1 Dec): the window's title follows the page's document.title (the page writes "• Song — Thunder Plus" while there are unsaved changes, dirtyShow() in
// index.html), and the window comes back where the person left it. Platform-neutral parts here, tested on Linux (tests/test_window_state.cpp); the shells call them (mac/main_mac.mm, win/main_win.cpp).
#ifndef TPD_WINDOW_STATE_H
#define TPD_WINDOW_STATE_H

#include <string>

namespace tpd {

// The window title for a page title. edited: the page's unsaved-changes dot ("• " at the start) was there; it is taken off the Mac title (the Mac shows the dot in the close button: NSWindow.documentEdited) and kept on
// Windows (keepDot). An empty or blank title gives "Thunder Plus". At most 256 bytes, cut on a UTF-8 character boundary.
struct WindowTitle { std::string text; bool edited = false; };
WindowTitle windowTitleFromPage(const std::string& pageTitle, bool keepDot);

// Where the window was (Windows; the Mac uses NSWindow's own frame autosave). Stored as one text line "x y w h max" in the shell's data folder.
struct WindowBounds { int x = 0, y = 0, w = 0, h = 0; bool maximized = false; };
std::string boundsEncode(const WindowBounds& b);
// false for anything that is not five numbers, or a size outside 380x500 .. 32000x32000 (a broken file never makes an unusable window). The shell still checks the rectangle is on a screen.
bool boundsDecode(const std::string& text, WindowBounds* b);

}  // namespace tpd
#endif
