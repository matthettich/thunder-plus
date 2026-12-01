// window_state.h: the window title from the page's document.title, the saved window bounds.
#include "check.h"
#include "window_state.h"
using namespace tpd;
int main() {
  const std::string dot = "\xE2\x80\xA2", dash = "\xE2\x80\x94";
  { auto t = windowTitleFromPage(dot + " acid " + dash + " Thunder Plus", false); CHECK(t.edited && t.text == "acid " + dash + " Thunder Plus", "Mac: the unsaved dot becomes documentEdited and leaves the title ('%s')", t.text.c_str()); }
  { auto t = windowTitleFromPage(dot + " acid " + dash + " Thunder Plus", true); CHECK(t.edited && t.text == dot + " acid " + dash + " Thunder Plus", "Windows: the dot stays in the title"); }
  { auto t = windowTitleFromPage("acid " + dash + " Thunder Plus", false); CHECK(!t.edited && t.text == "acid " + dash + " Thunder Plus", "a saved song: no dot, not edited"); }
  { auto t = windowTitleFromPage("", false); CHECK(!t.edited && t.text == "Thunder Plus", "an empty title: the app's name"); }
  { auto t = windowTitleFromPage("  \n ", true); CHECK(t.text == "Thunder Plus", "a blank title: the app's name"); }
  { auto t = windowTitleFromPage(dot, false); CHECK(t.edited && t.text == "Thunder Plus", "only the dot (Mac): the app's name, edited"); }
  { auto t = windowTitleFromPage("a\nb\tc", false); CHECK(t.text == "a b c", "line breaks and tabs become spaces"); }
  { std::string big; for (int i = 0; i < 200; i++) big += "\xC3\xA9"; auto t = windowTitleFromPage(big, false); CHECK(t.text.size() <= 256 && t.text.size() % 2 == 0, "a long title is cut on a character boundary (%zu bytes)", t.text.size()); }
  { WindowBounds b; b.x = -1200; b.y = 40; b.w = 1400; b.h = 900; b.maximized = true; WindowBounds c;
    CHECK(boundsDecode(boundsEncode(b), &c) && c.x == -1200 && c.y == 40 && c.w == 1400 && c.h == 900 && c.maximized, "bounds round trip (a second screen to the left: x < 0)"); }
  CHECK(!boundsDecode("", nullptr) && !boundsDecode("1 2 3", nullptr) && !boundsDecode("0 0 100 100 0", nullptr) && !boundsDecode("0 0 1400 900 2", nullptr) && !boundsDecode("0 0 1400 900 0 junk", nullptr) && !boundsDecode("0 0 99999 900 0", nullptr), "broken or silly bounds are refused");
  CHECK(boundsDecode("10 20 1400 900 0\r\n", nullptr), "a CRLF line is fine");
  DONE("test_window_state");
}
