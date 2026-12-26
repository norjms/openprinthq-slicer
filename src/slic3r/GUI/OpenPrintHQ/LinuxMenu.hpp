#pragma once

namespace Slic3r { namespace GUI { namespace LinuxMenu {

// An AppImage is one file that nothing installs. Its first start puts the app in the desktop's menu with its icon, and has
// openprinthq:// links open it; a start from another place or of a newer file points both there. Nothing on Windows and
// the Mac, nor when the app runs from anything but its AppImage.
void keep();

}}} // namespace Slic3r::GUI::LinuxMenu
