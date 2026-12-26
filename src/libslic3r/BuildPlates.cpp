#include "BuildPlates.hpp"

#include <algorithm>
#include <cmath>

#include <boost/algorithm/string.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include "I18N.hpp"
#include "Utils.hpp"
#include "format.hpp"

namespace Slic3r { namespace BuildPlates {

using json = nlohmann::ordered_json;

namespace {

Advice read_advice(const json& value)
{
    Advice advice;
    if (value.is_object()) {
        advice      = read_advice(value.at("bed"));
        advice.note = value.value("note", std::string());
    } else if (value.is_array()) {
        advice.bed  = Advice::Bed::Range;
        advice.low  = value.at(0).get<int>();
        advice.high = value.at(1).get<int>();
    } else {
        const std::string word = value.get<std::string>();
        advice.bed = word == "own" ? Advice::Bed::Own : word == "off" ? Advice::Bed::Off : word == "yes" ? Advice::Bed::Listed : word == "no" ? Advice::Bed::No : Advice::Bed::Unlisted;
    }
    return advice;
}

BedType read_type(const json& plate, const char* key, BedType fallback)
{
    BedType type = fallback;
    if (plate.contains(key))
        ConfigOptionEnum<BedType>::from_string(plate.at(key).get<std::string>(), type);
    return type;
}

std::vector<Plate> read_plates()
{
    std::vector<Plate> plates;
    try {
        boost::nowide::ifstream file(resources_dir() + "/openprinthq/build_plates.json");
        const json              listed = json::parse(file);
        for (const json& entry : listed.at("plates")) {
            Plate plate;
            plate.id         = entry.at("id").get<std::string>();
            plate.maker      = entry.at("maker").get<std::string>();
            plate.name       = entry.at("name").get<std::string>();
            plate.type       = read_type(entry, "type", btPEI);
            plate.large_type = read_type(entry, "large_type", plate.type);
            plate.type_named = entry.value("type_named", true);
            plate.cold       = entry.value("cold", false);
            plate.max_nozzle = entry.value("max_nozzle", 0);
            plate.page       = entry.value("page", std::string());
            plate.read       = entry.value("read", std::string());
            plate.note       = entry.value("note", std::string());
            for (const auto& [filament, value] : entry.at("filaments").items())
                plate.filaments.emplace_back(filament, read_advice(value));
            if (entry.contains("others"))
                plate.others = read_advice(entry.at("others"));
            plates.push_back(std::move(plate));
        }
    } catch (const std::exception& error) {
        BOOST_LOG_TRIVIAL(error) << "BuildPlates: " << error.what();
    }
    return plates;
}

// "PA6-CF" and "PPA-CF" are nylons, "PETG-CF" is a PETG: the makers write of the plain material.
std::string family(const std::string& type)
{
    const std::string plain = type.substr(0, type.find_first_of("- +"));
    if (plain == "PAHT" || plain == "PPA" || (boost::starts_with(plain, "PA") && plain.size() > 2 && std::isdigit((unsigned char) plain[2])))
        return "PA";
    return plain;
}

int value_at(const DynamicPrintConfig& config, const std::string& key, size_t filament)
{
    const auto* values = config.option<ConfigOptionInts>(key);
    return values == nullptr || values->values.empty() ? 0 : values->get_at(filament);
}

// The filament's own bed temperature: the one for the plate type the maker names, or for another heated plate where the
// filament gives none for it.
int own_temperature(const Plate& plate, const DynamicPrintConfig& config, size_t filament, bool first_layer)
{
    // The cool plates' values are the slicer's and not the filament's in most profiles.
    for (BedType type : {plate.type == btPTE ? btPTE : btPEI, btPTE, btPEI, btEP})
        if (const int value = value_at(config, first_layer ? get_bed_temp_1st_layer_key(type) : get_bed_temp_key(type), filament); value > 0)
            return value;
    return 0;
}

int settle(const Plate& plate, const Advice& advice, int own)
{
    switch (advice.bed) {
    case Advice::Bed::Range:
        if (plate.cold || own <= 0)
            return std::clamp(int(std::lround((advice.low + advice.high) / 10.)) * 5, advice.low, advice.high);
        return std::clamp(own, advice.low, advice.high);
    // Room temperature: a bed temperature of 0 says that a plate doesn't suit a filament.
    case Advice::Bed::Off: return 25;
    default: return own;
    }
}

} // namespace

bool Plate::has_numbers() const
{
    return std::any_of(filaments.begin(), filaments.end(), [](const auto& entry) { return entry.second.bed == Advice::Bed::Range; });
}

const std::vector<Plate>& all()
{
    static const std::vector<Plate> plates = read_plates();
    return plates;
}

const Plate* find(const std::string& id)
{
    if (id.empty())
        return nullptr;
    const auto it = std::find_if(all().begin(), all().end(), [&](const Plate& plate) { return plate.id == id; });
    return it == all().end() ? nullptr : &*it;
}

const Plate* of(const DynamicPrintConfig& config)
{
    const auto* id = config.option<ConfigOptionString>("build_plate");
    return id == nullptr ? nullptr : find(id->value);
}

const Advice& advice(const Plate& plate, const std::string& filament_type, const std::string& name)
{
    const auto look = [&](const std::string& type) -> const Advice* {
        const auto it = std::find_if(plate.filaments.begin(), plate.filaments.end(), [&](const auto& entry) { return entry.first == type; });
        return it == plate.filaments.end() ? nullptr : &it->second;
    };
    if (family(filament_type) == "PLA" && boost::icontains(name, "silk"))
        if (const Advice* silk = look("PLA Silk"))
            return *silk;
    if (const Advice* own = look(filament_type))
        return *own;
    if (const Advice* same = look(family(filament_type)))
        return *same;
    return plate.others;
}

BedType printed_as(const Plate& plate, double bed_width, const std::vector<std::string>& refused)
{
    const BedType type = bed_width > 300. ? plate.large_type : plate.type;
    // Bambu Lab offers no smooth high temperature plate for some printers (H2C, H3C) and the engineering plate in its place,
    // which has no first layer offset either.
    if (type == btPEI && std::any_of(refused.begin(), refused.end(), [](const std::string& name) { return boost::contains(name, "High Temp Plate"); }))
        return btEP;
    return type;
}

Temperature temperature(const Plate& plate, const DynamicPrintConfig& config, size_t filament)
{
    const auto*       types  = config.option<ConfigOptionStrings>("filament_type");
    const auto*       names  = config.option<ConfigOptionStrings>("filament_settings_id");
    const std::string type   = types == nullptr || types->values.empty() ? std::string() : types->get_at(filament);
    const std::string name   = names == nullptr || filament >= names->values.size() ? std::string() : names->values[filament];
    const Advice&     advice = BuildPlates::advice(plate, type, name);
    return {settle(plate, advice, own_temperature(plate, config, filament, true)), settle(plate, advice, own_temperature(plate, config, filament, false))};
}

void apply(DynamicPrintConfig& config)
{
    const Plate* plate = of(config);
    const auto*  type  = config.option<ConfigOptionEnum<BedType>>("curr_bed_type");
    if (plate == nullptr || type == nullptr)
        return;
    const std::string first_key = get_bed_temp_1st_layer_key(type->value), other_key = get_bed_temp_key(type->value);
    const auto*       first = config.option<ConfigOptionInts>(first_key);
    const auto*       other = config.option<ConfigOptionInts>(other_key);
    if (first == nullptr || other == nullptr)
        return;
    std::vector<int> firsts = first->values, others = other->values;
    const auto*      types  = config.option<ConfigOptionStrings>("filament_type");
    const size_t     count  = std::max({firsts.size(), others.size(), types == nullptr ? size_t(0) : types->values.size()});
    firsts.resize(count);
    others.resize(count);
    for (size_t filament = 0; filament < count; ++filament) {
        const Temperature bed = temperature(*plate, config, filament);
        firsts[filament]      = bed.first;
        others[filament]      = bed.other;
    }
    config.set_key_value(first_key, new ConfigOptionInts(firsts));
    config.set_key_value(other_key, new ConfigOptionInts(others));
}

std::vector<std::string> warnings(const DynamicPrintConfig& config, const std::vector<unsigned int>& filaments)
{
    std::vector<std::string> out;
    const Plate*             plate = of(config);
    const auto*              types = config.option<ConfigOptionStrings>("filament_type");
    const auto*              names = config.option<ConfigOptionStrings>("filament_settings_id");
    if (plate == nullptr || types == nullptr || types->values.empty())
        return out;
    for (const unsigned int filament : filaments) {
        const std::string type   = types->get_at(filament);
        const Advice&     advice = BuildPlates::advice(*plate, type, names == nullptr || filament >= names->values.size() ? std::string() : names->values[filament]);
        // TRN %1%: filament number, %2%: filament type such as "PETG", %3%: the plate's maker such as "Darkmoon", %4%: the plate such as "LUX"
        if (advice.bed == Advice::Bed::No)
            out.push_back(Slic3r::format(_u8L(L("Filament %1% (%2%): %3% says that the %4% isn't made for it.")), filament + 1, type, plate->maker, plate->name) + (advice.note.empty() ? "" : " " + advice.note));
        else if (!advice.note.empty())
            out.push_back(Slic3r::format(_u8L(L("Filament %1% (%2%) on the %3%: %4%")), filament + 1, type, plate->label(), advice.note));
        if (plate->max_nozzle > 0) {
            const int nozzle = std::max(value_at(config, "nozzle_temperature", filament), value_at(config, "nozzle_temperature_initial_layer", filament));
            if (nozzle > plate->max_nozzle)
                out.push_back(Slic3r::format(_u8L(L("Filament %1% (%2%) prints at %3% °C. %4% says that a nozzle over %5% °C can deform the %6%.")), filament + 1, type, nozzle, plate->maker,
                                             plate->max_nozzle, plate->label()));
        }
    }
    return out;
}

}} // namespace Slic3r::BuildPlates
