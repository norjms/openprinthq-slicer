#include "PlateTemperatures.hpp"

#include <algorithm>

#include <wx/sizer.h>

#include "MyPlates.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/Widgets/Label.hpp"
#include "slic3r/GUI/Widgets/SpinInput.hpp"
#include "slic3r/GUI/format.hpp"
#include "slic3r/GUI/wxExtensions.hpp"

namespace Slic3r { namespace GUI {

namespace {

constexpr const char* KEY = "build_plate_temp";

DynamicPrintConfig taken_from(const DynamicPrintConfig& filament, const std::string& name)
{
    DynamicPrintConfig config;
    config.apply_only(filament, {KEY, "filament_type", "cool_plate_temp", "cool_plate_temp_initial_layer", "textured_cool_plate_temp", "textured_cool_plate_temp_initial_layer",
                                 "supertack_plate_temp", "supertack_plate_temp_initial_layer", "eng_plate_temp", "eng_plate_temp_initial_layer", "hot_plate_temp",
                                 "hot_plate_temp_initial_layer", "textured_plate_temp", "textured_plate_temp_initial_layer"}, true);
    config.set_key_value("filament_settings_id", new ConfigOptionStrings{name}); // where a silk PLA shows
    return config;
}

::Label* text(wxWindow* parent, const wxFont& font, const wxString& words, const char* color, int width = -1)
{
    auto* label = new ::Label(parent, font, words);
    label->SetForegroundColour(wxColour(color));
    if (width >= 0)
        label->SetMinSize(wxSize(width, -1));
    return label;
}

} // namespace

PlateTemperatures::PlateTemperatures(wxWindow* parent, const Columns& columns, const DynamicPrintConfig& filament, const std::string& name)
    : wxPanel(parent, wxID_ANY), m_columns(columns), m_config(taken_from(filament, name))
{
    SetBackgroundColour(parent->GetBackgroundColour());
    SetName(KEY);
    SetSizer(new wxBoxSizer(wxVERTICAL));
    build();
}

int PlateTemperatures::not_listed()
{
    const auto& plates = BuildPlates::all();
    return int(std::count_if(plates.begin(), plates.end(), [](const BuildPlates::Plate& plate) { return !MyPlates::owned(plate.id); }));
}

std::string PlateTemperatures::tuned_text() const
{
    const auto* texts = m_config.option<ConfigOptionStrings>(KEY);
    return texts == nullptr || texts->values.empty() ? std::string() : texts->values.front();
}

std::vector<const BuildPlates::Plate*> PlateTemperatures::wanted() const
{
    const BuildPlates::TunedPlates         tuned = BuildPlates::read_tuned(tuned_text());
    const std::string                      now   = MyPlates::current().plate;
    std::vector<const BuildPlates::Plate*> plates;
    for (const BuildPlates::Plate& plate : BuildPlates::all())
        if (m_all || MyPlates::owned(plate.id) || plate.id == now || tuned.count(plate.id) > 0)
            plates.push_back(&plate);
    return plates;
}

PlateTemperatures::Number PlateTemperatures::number(wxSizer* line, const wxString& label, const BuildPlates::Plate& plate, bool first)
{
    Number made;
    line->Add(text(this, ::Label::Body_14, label, "#6B6B6B", m_columns.label), 0, wxALIGN_CENTER_VERTICAL);
    made.field = new SpinInput(this, "", from_u8("\u00b0C"), wxDefaultPosition, wxSize(m_columns.field, -1), wxSP_ARROW_KEYS, 0, 300, 0);
    made.field->SetName(from_u8(plate.id + (first ? "/first" : "/other")));
    made.field->SetToolTip(_L("Bed temperature on this plate. A number you change is kept with the filament. 0 means that the filament isn't for this plate; 25 leaves the bed off."));
    line->Add(made.field, 0, wxALIGN_CENTER_VERTICAL);
    made.back = new ScalableButton(this, wxID_ANY, "undo");
    made.back->SetName(from_u8(plate.id + (first ? "/first/back" : "/other/back")));
    made.back->SetMinSize(wxSize(m_columns.gap, -1));
    line->Add(made.back, 0, wxALIGN_CENTER_VERTICAL | wxRESERVE_SPACE_EVEN_IF_HIDDEN);

    made.field->Bind(wxEVT_SPINCTRL, [this, field = made.field, &plate, first](wxCommandEvent&) {
        if (!m_filling)
            set(plate, first, field->GetValue());
    });
    made.back->Bind(wxEVT_BUTTON, [this, &plate, first](wxCommandEvent&) { set(plate, first, {}); });
    return made;
}

void PlateTemperatures::build()
{
    Freeze();
    m_rows.clear();
    GetSizer()->Clear(true);
    for (const BuildPlates::Plate* plate : wanted()) {
        Row   row;
        auto* line = new wxBoxSizer(wxHORIZONTAL);
        row.plate  = plate;
        line->AddSpacer(m_columns.left);
        auto* name = text(this, ::Label::Body_14, from_u8(plate->label()), "#363636", m_columns.name);
        line->Add(name, 0, wxALIGN_CENTER_VERTICAL);
        row.first = number(line, _L("First layer"), *plate, true);
        row.other = number(line, _L("Other layers"), *plate, false);
        GetSizer()->Add(line, 0, wxTOP, FromDIP(4));
        row.source = text(this, ::Label::Body_12, "", "#6B6B6B");
        GetSizer()->Add(row.source, 0, wxLEFT, m_columns.left);
        if (!plate->note.empty())
            name->SetToolTip(from_u8(plate->note));
        fill(row);
        m_rows.push_back(row);
    }
    GetSizer()->AddSpacer(FromDIP(6));
    wxGetApp().UpdateDarkUIWin(this);
    Layout();
    Thaw();
}

void PlateTemperatures::fill(Row& row)
{
    const BuildPlates::Temperature start = BuildPlates::recommended(*row.plate, m_config, 0), now = BuildPlates::temperature(*row.plate, m_config, 0);
    const auto show = [](Number& number, int value, bool tuned, int recommended) {
        if (number.field->GetValue() != value)
            number.field->SetValue(value);
        number.shown = value;
        number.back->SetToolTip(format_wxstr(_L("Back to %1% °C"), recommended));
        number.back->Show(tuned);
    };
    m_filling = true;
    show(row.first, now.first, now.first_tuned, start.first);
    show(row.other, now.other, now.other_tuned, start.other);
    m_filling = false;
    const wxString source = from_u8(BuildPlates::source(*row.plate, m_config, 0));
    row.source->SetFont(now.tuned() ? ::Label::Head_12 : ::Label::Body_12);
    if (row.source->GetLabel() != source)
        row.source->SetLabel(source);
    row.source->SetMinSize(row.source->GetTextExtent(source));
}

void PlateTemperatures::set(const BuildPlates::Plate& plate, bool first, std::optional<int> value)
{
    const BuildPlates::Temperature start = BuildPlates::recommended(plate, m_config, 0);
    // The recommended number typed in is the recommended number: it goes on following the maker and the filament.
    if (value && *value == (first ? start.first : start.other))
        value.reset();
    BuildPlates::TunedPlates plates = BuildPlates::read_tuned(tuned_text());
    BuildPlates::Tuned&      tuned  = plates[plate.id];
    (first ? tuned.first : tuned.other) = value;
    const std::string text = BuildPlates::write_tuned(plates);
    if (text == BuildPlates::write_tuned(BuildPlates::read_tuned(tuned_text())))
        return;
    m_config.set_key_value(KEY, new ConfigOptionStrings{text});
    for (Row& row : m_rows)
        if (row.plate == &plate)
            fill(row);
    Layout();
    if (on_change)
        on_change(text);
}

void PlateTemperatures::refresh(const DynamicPrintConfig& filament, const std::string& name)
{
    m_config = taken_from(filament, name);
    for (const BuildPlates::Plate* plate : wanted())
        if (std::none_of(m_rows.begin(), m_rows.end(), [plate](const Row& row) { return row.plate == plate; }))
            return relist();
    for (Row& row : m_rows)
        fill(row);
    Layout();
}

void PlateTemperatures::relist()
{
    build();
    if (on_resized)
        on_resized();
}

void PlateTemperatures::show_all(bool all)
{
    m_all = all;
    relist();
}

}} // namespace Slic3r::GUI
