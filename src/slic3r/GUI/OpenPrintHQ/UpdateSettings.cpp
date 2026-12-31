#include "HubUpdates.hpp"

#include <wx/sizer.h>
#include <wx/stattext.h>

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/Widgets/Button.hpp"
#include "slic3r/GUI/Widgets/Label.hpp"
#include "slic3r/GUI/Widgets/SwitchButton.hpp"
#include "slic3r/GUI/format.hpp"

namespace Slic3r { namespace GUI { namespace HubUpdates {

namespace {

constexpr int TEXT_WIDTH = 360;

::Label* small_text(wxWindow* parent, const wxString& text)
{
    auto* label = new ::Label(parent, ::Label::Body_12, text);
    label->SetForegroundColour(wxColour("#6B6B6B"));
    label->Wrap(parent->FromDIP(TEXT_WIDTH));
    return label;
}

// A title with a line under it on the left, and what sets it on the right.
wxBoxSizer* row(wxWindow* parent, int margin, const wxString& title, ::Label* under, wxWindow* control)
{
    auto* name = new ::Label(parent, ::Label::Head_14, title);
    name->SetForegroundColour(wxColour("#363636"));
    auto* text = new wxBoxSizer(wxVERTICAL);
    text->Add(name);
    text->Add(under, 0, wxTOP, parent->FromDIP(3));
    auto* line = new wxBoxSizer(wxHORIZONTAL);
    line->AddSpacer(parent->FromDIP(margin));
    line->Add(text, 1, wxALIGN_CENTER_VERTICAL);
    line->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, parent->FromDIP(12));
    line->AddSpacer(parent->FromDIP(margin));
    return line;
}

} // namespace

wxBoxSizer* settings(wxWindow* parent, int margin)
{
    AppConfig* config = wxGetApp().app_config;
    auto*      block  = new wxBoxSizer(wxVERTICAL);
    const int  gap    = parent->FromDIP(7);

    auto* by_itself = new SwitchButton(parent);
    by_itself->SetValue(config->get(BY_ITSELF) == "true");
    by_itself->SetName(BY_ITSELF);
    by_itself->Bind(wxEVT_TOGGLEBUTTON, [by_itself, config](wxCommandEvent& event) {
        event.Skip();
        config->set(BY_ITSELF, by_itself->GetValue() ? "true" : "false");
        config->save();
        settings_changed();
    });
    block->Add(row(parent, margin, _L("Update by itself"),
                   small_text(parent, _L("Looks about every hour. Installs after 15 minutes without use, never during a slice or a send.")), by_itself),
               0, wxEXPAND | wxTOP | wxBOTTOM, gap);

    using OpenPrintHQ::UpdateBranch;
    auto* branch = new MultiSwitchButton(parent);
    branch->SetOptions({_L("Release"), _L("Beta"), _L("Nightly")});
    branch->SetFitToOptions();
    branch->SetSelection(int(OpenPrintHQ::branch_from_key(config->get(BRANCH))));
    branch->SetName(BRANCH);
    branch->Bind(wxCUSTOMEVT_MULTISWITCH_SELECTION, [branch, config](wxCommandEvent&) {
        const std::string now = OpenPrintHQ::branch_key(UpdateBranch(branch->GetSelection()));
        if (now == OpenPrintHQ::branch_key(OpenPrintHQ::branch_from_key(config->get(BRANCH))))
            return;
        config->set(BRANCH, now);
        config->save();
        settings_changed();
    });
    block->Add(row(parent, margin, _L("Versions"),
                   small_text(parent, _L("Release 1.0.0, 2.0.0: finished versions") + "\n" + _L("Beta 0.2.0, 0.3.0: new features, tested first") + "\n" +
                                          _L("Nightly 0.1.6, 0.1.7: the newest code, tested by machine only")),
                   branch),
               0, wxEXPAND | wxTOP | wxBOTTOM, gap);

    auto* look_now = new Button(parent, _L("Look now"));
    look_now->SetStyle(ButtonStyle::Regular, ButtonType::Parameter);
    look_now->SetName("update_look_now");
    look_now->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { look(false); });
    auto* said = small_text(parent, from_u8(last_look()));
    block->Add(row(parent, margin, format_wxstr(_L("This is version %1%"), OPHQ_VERSION), said, look_now), 0, wxEXPAND | wxTOP | wxBOTTOM, gap);
    watch(said, [said, parent] {
        said->SetLabel(from_u8(last_look()));
        said->Wrap(parent->FromDIP(TEXT_WIDTH));
        parent->Layout();
    });
    return block;
}

}}} // namespace Slic3r::GUI::HubUpdates
