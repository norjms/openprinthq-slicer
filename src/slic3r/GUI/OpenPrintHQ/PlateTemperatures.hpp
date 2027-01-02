#ifndef slic3r_GUI_OpenPrintHQ_PlateTemperatures_hpp_
#define slic3r_GUI_OpenPrintHQ_PlateTemperatures_hpp_

#include <functional>
#include <string>
#include <vector>

#include <wx/panel.h>

#include "libslic3r/BuildPlates.hpp"

class SpinInput;
class ScalableButton;
class Label;

namespace Slic3r { namespace GUI {

// The build plates of other makers under "Bed temperature" in the filament's settings: for each the temperature of the first layer
// and of the others, and below the name where the numbers come from. A number the person changes goes into the filament's
// build_plate_temp; its arrow takes the recommended one back. Lists the plates on the person's list (My build plates), and the rest
// on request.
class PlateTemperatures : public wxPanel
{
public:
    // The columns of the lines above, in pixels.
    struct Columns
    {
        int left, name, label, field, gap;
    };
    PlateTemperatures(wxWindow* parent, const Columns& columns, const DynamicPrintConfig& filament, const std::string& name);

    // Takes over what the filament's settings say now. Adds a plate that has to show and keeps those that are there.
    void refresh(const DynamicPrintConfig& filament, const std::string& name);
    // Makes the list again, for a changed list of plates.
    void relist();
    void show_all(bool all);
    bool shows_all() const { return m_all; }
    // How many plates there are that aren't on the person's list.
    static int not_listed();

    std::function<void(const std::string&)> on_change; // the new build_plate_temp
    std::function<void()>                   on_resized;

private:
    struct Number
    {
        SpinInput*      field{nullptr};
        ScalableButton* back{nullptr};
        int             shown{0};
    };
    struct Row
    {
        const BuildPlates::Plate* plate{nullptr};
        Number                    first, other;
        ::Label*                  source{nullptr};
    };

    std::vector<const BuildPlates::Plate*> wanted() const;
    void                                   build();
    void                                   fill(Row& row);
    Number                                 number(wxSizer* line, const wxString& label, const BuildPlates::Plate& plate, bool first);
    void                                   set(const BuildPlates::Plate& plate, bool first, std::optional<int> value);
    std::string                            tuned_text() const;

    Columns            m_columns;
    DynamicPrintConfig m_config; // what BuildPlates::temperature() needs of the filament
    std::vector<Row>   m_rows;
    bool               m_all{false};
    bool               m_filling{false};
};

}} // namespace Slic3r::GUI

#endif
