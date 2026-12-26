#ifndef slic3r_GUI_OpenPrintHQ_MyPlatesDialog_hpp_
#define slic3r_GUI_OpenPrintHQ_MyPlatesDialog_hpp_

#include "HubDialogs.hpp"

namespace Slic3r { namespace GUI {

// "My plates": the plates the person owns, what their makers say, and the one each printer starts with.
class MyPlatesDialog : public HubDialog
{
public:
    explicit MyPlatesDialog(wxWindow* parent);

private:
    bool           on_command(const std::string& command, const nlohmann::json& payload) override;
    nlohmann::json start() override;
};

}} // namespace Slic3r::GUI

#endif
