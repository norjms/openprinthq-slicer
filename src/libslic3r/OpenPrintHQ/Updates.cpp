#include "Updates.hpp"

#include <algorithm>
#include <regex>

#include <nlohmann/json.hpp>

#include "libslic3r/Semver.hpp"
#include "libslic3r_version.h"

namespace Slic3r { namespace OpenPrintHQ {

using json = nlohmann::json;

namespace {

std::string number(const json& release)
{
    const auto tag = release.is_object() ? release.find("tag_name") : release.end();
    if (!release.is_object() || tag == release.end() || !tag->is_string())
        return {};
    const std::string text = tag->get<std::string>();
    return !text.empty() && (text[0] == 'v' || text[0] == 'V') ? text.substr(1) : text;
}

} // namespace

std::optional<UpdateBranch> branch_of_version(const std::string& version)
{
    const auto parsed = Semver::parse(version);
    if (!parsed || parsed->prerelease() != nullptr)
        return std::nullopt;
    if (parsed->patch() != 0)
        return UpdateBranch::Nightly;
    if (parsed->min() != 0)
        return UpdateBranch::Beta;
    return parsed->maj() != 0 ? std::optional<UpdateBranch>(UpdateBranch::Release) : std::nullopt;
}

const char* branch_key(UpdateBranch branch)
{
    return branch == UpdateBranch::Release ? "release" : branch == UpdateBranch::Beta ? "beta" : "nightly";
}

UpdateBranch branch_from_key(const std::string& key, UpdateBranch otherwise)
{
    for (const UpdateBranch branch : {UpdateBranch::Release, UpdateBranch::Beta, UpdateBranch::Nightly})
        if (key == branch_key(branch))
            return branch;
    return otherwise;
}

std::string releases_for(const std::string& releases_json, UpdateBranch follow)
{
    const json all = json::parse(releases_json, nullptr, false);
    if (!all.is_array())
        return releases_json;
    json some = json::array();
    for (const json& release : all) {
        const auto branch = branch_of_version(number(release));
        const auto draft  = release.is_object() ? release.find("draft") : release.end();
        if (branch && *branch <= follow && !(release.is_object() && draft != release.end() && *draft == true))
            some.push_back(release);
    }
    return some.dump();
}

bool has_branch(const std::string& releases_json, UpdateBranch branch)
{
    const json all = json::parse(releases_for(releases_json, branch), nullptr, false);
    return all.is_array() && std::any_of(all.begin(), all.end(), [branch](const json& release) { return branch_of_version(number(release)) == branch; });
}

std::vector<std::string> update_keys(const std::string& version)
{
    std::vector<std::string> keys{OPHQ_RELEASE_KEY};
    if (const std::string nightly = OPHQ_NIGHTLY_KEY; branch_of_version(version) == UpdateBranch::Nightly && !nightly.empty())
        keys.push_back(nightly);
    return keys;
}

std::string update_certificate(const std::string& version)
{
    return branch_of_version(version) == UpdateBranch::Nightly ? std::string() : std::string(OPHQ_CERTIFICATE);
}

std::string version_in_file_name(const std::string& name)
{
    static const std::regex pattern("[_-][Vv]([0-9]+\\.[0-9]+\\.[0-9]+)(?=[_.]|$)");
    std::smatch             found;
    return std::regex_search(name, found, pattern) ? found[1].str() : std::string();
}

bool update_may_start(const UpdateMoment& moment)
{
    if (moment.busy)
        return false;
    // A version that didn't go in is tried again after an hour, then six, then once a day.
    const int64_t pause = moment.failures <= 0 ? 0 : moment.failures == 1 ? 3600 : moment.failures == 2 ? 6 * 3600 : 24 * 3600;
    if (pause > 0 && moment.now >= moment.failed_at && moment.now - moment.failed_at < pause)
        return false;
    if (moment.set_for > 0 && moment.now >= moment.set_for && moment.idle_s >= UPDATE_IDLE_SET_S)
        return true;
    return moment.by_itself && moment.idle_s >= UPDATE_IDLE_S;
}

bool look_is_due(int64_t now, int64_t last) { return last <= 0 || now < last || now - last >= UPDATE_LOOK_EVERY_S; }

}} // namespace Slic3r::OpenPrintHQ
