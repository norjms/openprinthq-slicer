#include "MyPlates.hpp"
#include "MyPlatesDialog.hpp"

#include <algorithm>
#include <map>

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <wx/utils.h>

#include "HubPrinters.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/BuildPlates.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/I18N.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Tab.hpp"
#include "slic3r/GUI/format.hpp"

namespace Slic3r { namespace GUI {

using json   = nlohmann::json;
using Advice = BuildPlates::Advice;

namespace {

constexpr const char* BBL     = "BBL";
constexpr const char* SECTION = "openprinthq_plates"; // "off:<plate>" = 1, "start:<printer>" and "last:<printer>" = plate

AppConfig&    settings() { return *wxGetApp().app_config; }
PresetBundle& bundle() { return *wxGetApp().preset_bundle; }

const ConfigOptionDef& type_def() { return *print_config_def.get("curr_bed_type"); }

const Preset& shipped(const Preset& printer)
{
    const Preset* base = bundle().printers.get_preset_base(printer);
    return base == nullptr ? printer : *base;
}

const VendorProfile::PrinterModel* model_of(const Preset& printer)
{
    const auto* model = PresetUtils::system_printer_model(printer);
    return model == nullptr ? PresetUtils::system_printer_model(shipped(printer)) : model;
}

bool bambu(const Preset& printer)
{
    const Preset& base = shipped(printer);
    return base.vendor != nullptr && base.vendor->id == BBL;
}

// Whether the printer's profiles know several plate types.
bool several_types(const Preset& printer) { return bambu(printer) || printer.config.opt_bool("support_multi_bed_types"); }

BedType type_named(const std::string& name)
{
    BedType type = btDefault;
    return ConfigOptionEnum<BedType>::from_string(name, type) ? type : btDefault;
}

// The plate type the printer's maker ships it with: Bambu Lab names it with the model and not in the presets.
BedType shipped_type(Preset printer)
{
    if (const auto* model = model_of(printer); model != nullptr && bambu(printer)) {
        boost::nowide::ifstream file(resources_dir() + "/profiles/BBL/machine/" + model->name + ".json");
        const json              machine = json::parse(file, nullptr, false);
        if (machine.is_object())
            if (const BedType type = type_named(machine.value("default_bed_type", std::string())); type != btDefault)
                return type;
    }
    return printer.get_default_bed_type(&bundle());
}

double bed_width(const Preset& printer)
{
    const auto* area = printer.config.option<ConfigOptionPoints>("printable_area");
    return area == nullptr || area->values.empty() ? 0. : BoundingBoxf(area->values).size().x();
}

std::string advice_word(Advice::Bed bed)
{
    switch (bed) {
    case Advice::Bed::Listed: return "yes";
    case Advice::Bed::Own: return "own";
    case Advice::Bed::Range: return "range";
    case Advice::Bed::Off: return "off";
    case Advice::Bed::No: return "no";
    default: return "";
    }
}

json advice_json(const Advice& advice) { return {{"bed", advice_word(advice.bed)}, {"low", advice.low}, {"high", advice.high}, {"note", advice.note}}; }

// The open project's filaments: {name, type, first, other, bed, ...}.
json project_filaments(const BuildPlates::Plate& plate)
{
    json                     out    = json::array();
    const DynamicPrintConfig config = bundle().full_config(false);
    const auto*              types  = config.option<ConfigOptionStrings>("filament_type");
    if (types == nullptr)
        return out;
    for (size_t filament = 0; filament < bundle().filament_presets.size() && filament < types->values.size(); ++filament) {
        const std::string name = bundle().filament_presets[filament];
        const auto        bed  = BuildPlates::temperature(plate, config, filament);
        json              row  = advice_json(BuildPlates::advice(plate, types->values[filament], name));
        row["name"]            = name.substr(0, name.find(" @"));
        row["type"]            = types->values[filament];
        row["first"]           = bed.first;
        row["other"]           = bed.other;
        row["yours"]           = bed.tuned();
        row["why"]             = BuildPlates::source(plate, config, filament);
        if (std::find(out.begin(), out.end(), row) == out.end())
            out.push_back(row);
    }
    return out;
}

} // namespace

// ---- PlateChoice ----

std::string PlateChoice::id() const
{
    return !plate.empty() ? plate : type > btDefault && type < btCount ? type_def().enum_values[size_t(type) - 1] : std::string();
}

wxString PlateChoice::label() const
{
    if (const BuildPlates::Plate* known = BuildPlates::find(plate))
        return from_u8(known->label());
    return type > btDefault && type < btCount ? _(type_def().enum_labels[size_t(type) - 1]) : wxString();
}

std::string PlateChoice::picture() const
{
    static const std::map<BedType, std::string> own{{btPC, "bed_cool"}, {btEP, "bed_engineering"}, {btPEI, "bed_high_templ"},
                                                    {btPTE, "bed_pei"}, {btPCT, "bed_pei_cool"},   {btSuperTack, "bed_cool_supertack"}};
    if (!plate.empty() && boost::filesystem::exists(var("bed_" + plate + ".png")))
        return "bed_" + plate;
    const auto it = own.find(type);
    return it == own.end() ? "bed_pei" : it->second;
}

// ---- MyPlates ----

namespace MyPlates {

bool owned(const std::string& id) { return settings().get(SECTION, "off:" + id).empty(); }

void own(const std::string& id, bool on)
{
    std::map<std::string, std::string> kept;
    if (settings().has_section(SECTION))
        kept = settings().get_section(SECTION);
    if (on)
        kept.erase("off:" + id);
    else
        kept["off:" + id] = "1";
    settings().set_section(SECTION, kept);
    settings().set_dirty();
    settings().save();
}

std::string printer_key(const Preset& printer)
{
    const std::string model = printer.config.opt_string("printer_model"), hub = HubPrinters::id_of_preset(printer);
    return hub.empty() ? "model:" + model : "hub:" + hub;
}

std::vector<PlateChoice> offered(const Preset& printer, bool all)
{
    std::vector<PlateChoice> plates;
    if (printer.printer_technology() != ptFFF)
        return plates;
    const auto*                    model   = model_of(printer);
    const std::vector<std::string> refused = model == nullptr ? std::vector<std::string>() : model->not_support_bed_types;
    const bool                     several = several_types(printer);
    const BedType                  only    = shipped_type(printer);
    if (several) {
        // The order of the bed temperatures in the filament settings.
        for (BedType type : {btSuperTack, btPC, btPCT, btEP, btPEI, btPTE})
            if (std::find(refused.begin(), refused.end(), type_def().enum_labels[size_t(type) - 1]) == refused.end())
                if (const PlateChoice own{type, {}}; all || owned(own.id()))
                    plates.push_back(own);
    } else
        plates.push_back({only, {}}); // the printer's own plate, whatever is on the list
    for (const BuildPlates::Plate& plate : BuildPlates::all())
        if (all || owned(plate.id))
            plates.push_back({several ? BuildPlates::printed_as(plate, bed_width(printer), refused) : only, plate.id});
    return plates;
}

std::string start_with(const std::string& printer) { return settings().get(SECTION, "start:" + printer); }

void start_with(const std::string& printer, const std::string& id)
{
    settings().set(SECTION, "start:" + printer, id);
    settings().save();
}

void picked(const PlateChoice& choice) { settings().set(SECTION, "last:" + printer_key(bundle().printers.get_edited_preset()), choice.id()); }

void first_seen(const PlateChoice& choice)
{
    if (settings().get(SECTION, "last:" + printer_key(bundle().printers.get_edited_preset())).empty())
        picked(choice);
}

PlateChoice start()
{
    const Preset&                  printer = bundle().printers.get_edited_preset();
    const std::string              key     = printer_key(printer);
    const std::vector<PlateChoice> all     = offered(printer, true);
    const auto                     look    = [&](const std::string& id, bool any) -> const PlateChoice* {
        const auto it = std::find_if(all.begin(), all.end(), [&](const PlateChoice& choice) { return !id.empty() && choice.id() == id && (any || owned(id)); });
        return it == all.end() ? nullptr : &*it;
    };
    if (const PlateChoice* chosen = look(start_with(key), true))
        return *chosen;
    const std::string before_this = settings().get(SECTION, "last:" + key);
    if (const PlateChoice* last = look(before_this, false))
        return *last;
    // What the app remembered for this preset before it kept the plate by printer.
    if (const int before = !before_this.empty() ? 0 : atoi(settings().get_printer_setting(bundle().printers.get_selected_preset_name(), "curr_bed_type").c_str()); before > btDefault && before < btCount)
        if (const PlateChoice* old = look(PlateChoice{BedType(before), {}}.id(), false))
            return *old;
    const PlateChoice theirs{shipped_type(printer), {}};
    if (const PlateChoice* own = look(theirs.id(), false))
        return *own;
    const std::vector<PlateChoice> mine = offered(printer);
    return mine.empty() ? theirs : mine.front();
}

wxString name(const PlateChoice& choice, const Preset& printer)
{
    return choice.plate.empty() && !several_types(printer) ? _L("The printer's own plate") : choice.label();
}

PlateChoice current()
{
    const DynamicPrintConfig& project = bundle().project_config;
    const auto*               type    = project.option<ConfigOptionEnum<BedType>>("curr_bed_type");
    const auto*               plate   = project.option<ConfigOptionString>("build_plate");
    return {type == nullptr ? btDefault : type->value, plate == nullptr || BuildPlates::find(plate->value) == nullptr ? std::string() : plate->value};
}

wxString temperatures(const PlateChoice& choice)
{
    const BuildPlates::Plate* plate = BuildPlates::find(choice.plate);
    if (plate == nullptr)
        return {};
    wxString                 yours, theirs, own;
    std::vector<std::string> said;
    for (const json& row : project_filaments(*plate)) {
        const std::string bed  = row["bed"].get<std::string>();
        const std::string part = std::to_string(row["other"].get<int>()) + " \u00b0C " + into_u8(_L("for")) + " " + row["type"].get<std::string>();
        wxString&         list = row["yours"].get<bool>() ? yours : bed == "range" || bed == "off" ? theirs : own;
        if (std::find(said.begin(), said.end(), part) != said.end())
            continue;
        said.push_back(part);
        list += from_u8((list.empty() ? "" : ", ") + part);
    }
    wxString   text;
    const auto say = [&text](const wxString& part) { text += (text.empty() ? wxString() : wxString("; ")) + part; };
    if (!yours.empty())
        say(format_wxstr(_L("the bed runs at %1%, as you set it"), yours));
    if (!theirs.empty())
        say(format_wxstr(_L("the bed runs at %1%, as %2% recommends"), theirs, plate->maker));
    if (!own.empty())
        say(format_wxstr(_L("the bed keeps the filament's own %1%"), own));
    return choice.label() + ": " + text + ".";
}

} // namespace MyPlates

// ---- MyPlatesDialog ----

MyPlatesDialog::MyPlatesDialog(wxWindow* parent) : HubDialog(parent, "plates.html", _L("My build plates"), wxSize(1120, 760), wxSize(940, 600)) {}

json MyPlatesDialog::start()
{
    const Preset& selected = bundle().printers.get_edited_preset();
    json          standard = json::array(), plates = json::array(), printers = json::array();
    for (BedType type : {btPTE, btPEI, btEP, btSuperTack, btPCT, btPC}) {
        const PlateChoice choice{type, {}};
        standard.push_back({{"id", choice.id()}, {"name", into_u8(choice.label())}, {"mine", MyPlates::owned(choice.id())}});
    }
    for (const BuildPlates::Plate& plate : BuildPlates::all()) {
        json makers = json::array();
        for (const auto& [filament, advice] : plate.filaments) {
            json row        = advice_json(advice);
            row["filament"] = filament;
            makers.push_back(row);
        }
        plates.push_back({{"id", plate.id}, {"maker", plate.maker}, {"name", plate.name}, {"mine", MyPlates::owned(plate.id)}, {"numbers", plate.has_numbers()},
                          {"named", plate.type_named}, {"cold", plate.cold}, {"note", plate.note}, {"page", !plate.page.empty()}, {"read", plate.read},
                          {"filaments", makers}, {"others", advice_word(plate.others.bed)}, {"project", project_filaments(plate)}});
    }
    // The hub's printers, or else the printers set up in the app; the selected one in any case.
    std::map<std::string, const Preset*> listed;
    listed[MyPlates::printer_key(selected)] = &selected;
    const bool hub = HubPrinters::get().in_charge();
    for (const Preset& preset : bundle().printers)
        if (preset.is_visible && !preset.is_default && preset.printer_technology() == ptFFF && (!hub || HubPrinters::get().is_hub_preset(preset.name))) {
            const Preset*& there = listed[MyPlates::printer_key(preset)];
            if (there == nullptr || hub)
                there = &preset;
        }
    for (const auto& [key, preset] : listed) {
        json ids = json::array(), own = json();
        for (const PlateChoice& choice : MyPlates::offered(*preset, true))
            ids.push_back(choice.id());
        if (!several_types(*preset))
            own = PlateChoice{shipped_type(*preset), {}}.id(); // the only type its profiles know
        printers.push_back({{"key", key}, {"name", hub && HubPrinters::get().is_hub_preset(preset->name) ? preset->name : preset->config.opt_string("printer_model")},
                            {"plates", ids}, {"own", own}, {"start", MyPlates::start_with(key)}, {"now", key == MyPlates::printer_key(selected)}});
    }
    std::sort(printers.begin(), printers.end(), [](const json& a, const json& b) { return a["name"].get<std::string>() < b["name"].get<std::string>(); });
    return {{"standard", standard}, {"plates", plates}, {"printers", printers}, {"current", MyPlates::current().id()}};
}

bool MyPlatesDialog::on_command(const std::string& command, const json& payload)
{
    const std::string id = payload.value("plate", std::string());
    if (command == "own") {
        const bool on = payload.value("on", true);
        MyPlates::own(id, on);
        if (!on) // the page has asked about printers that start with it
            for (const json& printer : payload.value("printers", json::array()))
                MyPlates::start_with(printer.get<std::string>(), "");
        wxGetApp().plater()->sidebar().refresh_plates();
        if (auto* filament = dynamic_cast<TabFilament*>(wxGetApp().get_tab(Preset::TYPE_FILAMENT)))
            filament->refresh_plates(true);
    } else if (command == "start_with") {
        MyPlates::start_with(payload.value("printer", std::string()), id);
    } else if (command == "use") {
        for (const PlateChoice& choice : MyPlates::offered(bundle().printers.get_edited_preset()))
            if (choice.id() == id)
                wxGetApp().plater()->sidebar().pick_plate(choice);
    } else if (command == "page") {
        if (const BuildPlates::Plate* plate = BuildPlates::find(id); plate != nullptr && !plate->page.empty())
            wxLaunchDefaultBrowser(from_u8(plate->page));
    } else
        return false;
    return true;
}

}} // namespace Slic3r::GUI
