#ifndef slic3r_BuildPlates_hpp_
#define slic3r_BuildPlates_hpp_

#include <map>
#include <string>
#include <vector>

#include "PrintConfig.hpp"

namespace Slic3r { namespace BuildPlates {

// OpenPrintHQ: build plates by makers other than the printer's, from resources/openprinthq/build_plates.json. The printer knows
// none of them, so a project prints as the plate type the maker names (curr_bed_type) and keeps the plate's id in build_plate.
// The maker's bed temperatures then take the place of the filament's own for that type when the plate is sliced.

struct Advice
{
    enum class Bed {
        Unlisted, // the maker says nothing about this filament
        Listed,   // it suits the plate; the maker gives no temperature
        Own,      // the maker says to use the filament's own temperature
        Range,
        Off,      // no heat
        No        // not for this plate
    };
    Bed         bed{Bed::Unlisted};
    int         low{0};
    int         high{0};
    std::string note;
};

struct Plate
{
    std::string id, maker, name;
    BedType     type{btPEI};
    BedType     large_type{btPEI}; // on a bed wider than 300 mm
    bool        type_named{true};  // false: the maker names no plate type, so it prints as one without a first layer offset
    bool        cold{false};
    int         max_nozzle{0}; // 0: the maker gives none
    std::string page, read, note;
    std::vector<std::pair<std::string, Advice>> filaments; // in the maker's order
    Advice      others;

    std::string label() const { return maker + " " + name; }
    bool        has_numbers() const;
};

const std::vector<Plate>& all();
// Null for an empty id, and for one this version doesn't know.
const Plate* find(const std::string& id);
const Plate* of(const DynamicPrintConfig& config);

// What the maker says about a filament. `name`: its preset, which is where a silk PLA shows.
const Advice& advice(const Plate& plate, const std::string& filament_type, const std::string& name = {});

// The plate type to print as. `refused`: a printer model's not_support_bed_types.
BedType printed_as(const Plate& plate, double bed_width, const std::vector<std::string>& refused = {});

struct Temperature
{
    int first{0};
    int other{0};
};
// The bed temperature a filament of a full config prints with on this plate.
Temperature temperature(const Plate& plate, const DynamicPrintConfig& config, size_t filament);

// Puts the temperatures for the config's plate in place, for the plate type it prints as. Nothing happens without one.
void apply(DynamicPrintConfig& config);

// What the maker says that the person should know before printing these filaments (0 based) on the config's plate.
std::vector<std::string> warnings(const DynamicPrintConfig& config, const std::vector<unsigned int>& filaments);

}} // namespace Slic3r::BuildPlates

#endif
