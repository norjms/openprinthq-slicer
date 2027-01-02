#ifndef slic3r_OpenPrintHQ_Updates_hpp_
#define slic3r_OpenPrintHQ_Updates_hpp_

// Which versions a computer gets, whose signature makes them ours, and when one may be installed. Everything in here is
// pure: HubUpdates.cpp asks GitHub, looks at the app and does what this says.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r { namespace OpenPrintHQ {

// The version's own number says which it is: 1.0.0 is a Release, 0.2.0 a Beta and 0.1.6 a Nightly. A computer on Beta
// gets Releases too, and one on Nightly gets everything.
enum class UpdateBranch { Release, Beta, Nightly };

std::optional<UpdateBranch> branch_of_version(const std::string& version);
const char*                 branch_key(UpdateBranch branch); // "release", "beta", "nightly"
UpdateBranch                branch_from_key(const std::string& key, UpdateBranch otherwise = UpdateBranch::Beta);

// GitHub's list of releases with only those a computer on `follow` gets, for resolve_update(). A list that can't be read
// stays as it is, so that resolve_update() says so.
std::string releases_for(const std::string& releases_json, UpdateBranch follow);
// The list has a version of exactly this kind.
bool        has_branch(const std::string& releases_json, UpdateBranch branch);

// The public keys a version may be signed with, one of them. Nightlies are signed with nobody there, by a key of their
// own that is good for nothing else: a version numbered as a Beta or a Release needs the first one.
std::vector<std::string> update_keys(const std::string& version);
// The certificate (PEM) whose signature a version needs beside that one. Empty for a Nightly, which has none: the
// certificate's key is used by hand only.
std::string              update_certificate(const std::string& version);
// The version in the name of a release's file, such as OpenPrintHQ_Linux_AppImage_Ubuntu2404_V0.1.6.AppImage.
std::string version_in_file_name(const std::string& name);

struct UpdateMoment
{
    int64_t now       = 0;     // seconds
    bool    by_itself = false; // the setting
    int64_t set_for   = 0;     // the time somebody picked for it, 0 for none
    int64_t idle_s    = 0;     // since somebody last used the app
    bool    busy      = false; // something would be lost or cut off: a slice, a send, a window waiting for an answer
    int     failures  = 0;     // of this version, on this computer
    int64_t failed_at = 0;
};

constexpr int64_t UPDATE_LOOK_EVERY_S = 60 * 60;
constexpr int64_t UPDATE_IDLE_S       = 15 * 60; // without use, before one installs by itself
constexpr int64_t UPDATE_IDLE_SET_S   = 2 * 60;  // at a time somebody picked

bool update_may_start(const UpdateMoment& moment);
bool look_is_due(int64_t now, int64_t last);

}} // namespace Slic3r::OpenPrintHQ

#endif // slic3r_OpenPrintHQ_Updates_hpp_
