#ifndef slic3r_GUI_OpenPrintHQ_HubApp_hpp_
#define slic3r_GUI_OpenPrintHQ_HubApp_hpp_

#include <string>

// Where the rest of the app meets the hub: a few calls from the main window, the plater and the app itself. UI thread.
namespace Slic3r { namespace GUI { namespace HubApp {

// OpenPrintHQ's own guide, which "OpenPrintHQ wiki" on the Home page and "Open Wiki" open.
inline constexpr const char* WIKI_URL = "https://openprinthq.com/guide/";
inline constexpr const char* CERTIFICATE_URL = "https://openprinthq.com/guide/slicers/#if-the-app-doesnt-trust-your-hub";

// Once the main window is up: follows the sign-in from here on and reads the hub's printers.
void start();
// The first time the app opens: the window that connects to a hub, in the place of OrcaSlicer's setup wizard.
void first_run();
// Windows: `--read-setup-text`, for the installer's page "Connect to your hub". Reads the text the page left, answers
// with the hub it names, and returns what it is: 10 a code, 11 a phone's link, 12 an address, 13 a damaged code, 14 none.
int read_setup_text();
// Windows: what somebody answered on the installer's page about updates, once: "yes beta", "no nightly". Empty when it
// didn't ask. And the answer that holds now, which that page starts with the next time.
std::string take_updates_answer();
void show_installer_updates(const std::string& answer);
// "Connect to Your Hub" in the menus and on the printer card.
void connect(const std::string& text = {});
// "Send to hub" for one plate, or -1 for all of them; or the project alone.
void send(int plate, bool project_only = false);
// The printer card's button: reads the hub's printers again, or offers to connect.
void refresh_printers();
// A message of the Home page. False when it is none of the hub's.
bool home_command(const std::string& message);
// An openprinthq:// link. False when it is one of the usual "open this file" links.
bool link(const std::string& url);

}}} // namespace Slic3r::GUI::HubApp

#endif
