#ifndef slic3r_GUI_OpenPrintHQ_MacSparkle_hpp_
#define slic3r_GUI_OpenPrintHQ_MacSparkle_hpp_

#include <atomic>
#include <functional>
#include <memory>
#include <string>

// Sparkle without its windows. HubUpdates says which version and when; Sparkle downloads it, checks it, puts it in the
// place of the app and opens it again. UI thread; `progress` and `done` come from any.
namespace Slic3r { namespace GUI { namespace MacSparkle {

// Downloads and unpacks `version` from its release. `done` gets an empty text once it is ready to go in, or why not.
void fetch(const std::string& version, std::function<void(int percent)> progress, std::function<void(const std::string& why)> done);
// Puts in what fetch() has made ready: the app is closed, replaced and opened again. False when nothing is ready.
bool install(std::string& error);

}}} // namespace Slic3r::GUI::MacSparkle

#endif
