#ifndef slic3r_GUI_OpenPrintHQ_OpenWork_hpp_
#define slic3r_GUI_OpenPrintHQ_OpenWork_hpp_

#include <optional>
#include <string>

#include <boost/filesystem/path.hpp>

// What is open in the app, kept through a restart nobody is there for: an update writes it to a copy, the app closes
// without a question, and the next start opens the copy, puts everything back as it was and removes the copy. A copy that
// doesn't open is not removed. UI thread.
namespace Slic3r { namespace GUI { namespace OpenWork {

// What a restart would take from the person now, such as a slice that runs or a window that waits for an answer. In
// English, for the log. Empty when nothing is in the way.
std::string in_the_way();

// Writes the copy. False when it could not, with the reason in `error` and nothing left behind.
bool keep(std::string& error);
// The restart did not happen: removes the copy of this run of the app.
void forget();

// From here on the main window closes without asking about unsaved work, which keep() has written.
void close_without_questions(bool on);
bool closes_without_questions();

// The app again, once this one has ended: `program`, or the one that runs now. `before`, on Linux: the version `program`
// has just replaced, put back in its place when the new one ends before mark_started(). False when it could not be started.
bool start_again_after_exit(const std::string& program = {}, const std::string& before = {});
void mark_started();
boost::filesystem::path started_mark();
// keep(), start_again_after_exit() and close, for a restart that installs nothing. False with the reason in `error`.
bool restart(std::string& error);

struct Back
{
    std::string version;         // the version that wrote the copy
    bool        project = false; // a project or G-code came back, not an empty plate
    bool        unsaved = false; // and it had changes that were never saved
    std::string failed;          // the folder of a copy that did not open; it is still there
};
// At the start: opens a copy that waits. Nothing when none does. With more than one, from as many windows, it starts the
// app once more for the next.
std::optional<Back> bring_back();
// A copy waits for a window of its own.
bool waits();
// The process is one of this app's.
bool runs(int pid);

}}} // namespace Slic3r::GUI::OpenWork

#endif
