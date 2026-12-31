#ifndef slic3r_GUI_OpenPrintHQ_HubUpdates_hpp_
#define slic3r_GUI_OpenPrintHQ_HubUpdates_hpp_

// New versions of the app: when it looks for one, when it installs it, and what it says about it. UI thread.
namespace Slic3r { namespace GUI { namespace HubUpdates {

// At the start: what was open before an update restarted the app is opened again, and the person is told. False when
// nothing waited or it didn't open.
bool bring_back();

}}} // namespace Slic3r::GUI::HubUpdates

#endif
