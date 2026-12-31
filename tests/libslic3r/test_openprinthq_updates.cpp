#include <catch2/catch_all.hpp>

#include <nlohmann/json.hpp>

#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r/UpdateChannel.hpp"
#include "libslic3r_version.h"

using namespace Slic3r;
using namespace Slic3r::OpenPrintHQ;
using nlohmann::json;

namespace {

json release(const std::string& version, bool prerelease = true, bool draft = false)
{
    const std::string name = "OpenPrintHQ_Windows_Installer_V" + version + "_x64.exe";
    return {{"tag_name", "v" + version}, {"prerelease", prerelease}, {"draft", draft}, {"html_url", "https://github.com/" OPHQ_REPOSITORY "/releases/tag/v" + version}, {"body", "notes"},
            {"assets", {{{"name", name}, {"size", 10}, {"digest", "sha256:" + std::string(64, 'a')},
                         {"browser_download_url", "https://github.com/" OPHQ_REPOSITORY "/releases/download/v" + version + "/" + name}}}}};
}

std::string offered(const json& list, UpdateBranch follow, const std::string& running)
{
    const auto found = resolve_update(releases_for(list.dump(), follow), UpdateChannel::PreRelease, "", "prerelease", running, InstallFlavour::WindowsInstaller, "x86_64");
    return found.available ? found.version : found.reason;
}

} // namespace

TEST_CASE("A version's number says which branch it is", "[OpenPrintHQ][Updates]")
{
    CHECK(branch_of_version("1.0.0") == UpdateBranch::Release);
    CHECK(branch_of_version("2.0.0") == UpdateBranch::Release);
    CHECK(branch_of_version("0.1.0") == UpdateBranch::Beta);
    CHECK(branch_of_version("1.2.0") == UpdateBranch::Beta);
    CHECK(branch_of_version("0.0.1") == UpdateBranch::Nightly);
    CHECK(branch_of_version("0.1.5") == UpdateBranch::Nightly);
    CHECK(branch_of_version("1.0.1") == UpdateBranch::Nightly);
    CHECK_FALSE(branch_of_version("0.0.0"));
    CHECK_FALSE(branch_of_version("nightly"));
    CHECK_FALSE(branch_of_version("0.2.0-rc1"));
    for (const UpdateBranch branch : {UpdateBranch::Release, UpdateBranch::Beta, UpdateBranch::Nightly})
        CHECK(branch_from_key(branch_key(branch)) == branch);
    CHECK(branch_from_key("") == UpdateBranch::Beta);
}

TEST_CASE("Each branch is offered its own newest version", "[OpenPrintHQ][Updates]")
{
    const json list = {release("0.2.1"), release("0.2.0"), release("0.1.6"), release("0.1.5", false), release("0.3.0", true, true), release("nightly")};
    CHECK(offered(list, UpdateBranch::Nightly, "0.1.6") == "0.2.1");
    CHECK(offered(list, UpdateBranch::Beta, "0.1.6") == "0.2.0");
    CHECK(offered(list, UpdateBranch::Release, "0.1.6") == "no_release");
    // From Nightly to Beta: nothing older is offered, and the next beta is.
    CHECK(offered(list, UpdateBranch::Beta, "0.2.1") == "up_to_date");
    // A Release goes to everyone, and GitHub's own mark doesn't matter.
    const json later = {release("1.0.0", false), release("0.9.0"), release("0.9.4")};
    for (const UpdateBranch branch : {UpdateBranch::Release, UpdateBranch::Beta, UpdateBranch::Nightly})
        CHECK(offered(later, branch, "0.9.4") == "1.0.0");
    CHECK(has_branch(later.dump(), UpdateBranch::Release));
    CHECK_FALSE(has_branch(list.dump(), UpdateBranch::Release));
    // What isn't a list stays what it is, so the check counts as failed and not as "nothing newer".
    CHECK(releases_for("<html>", UpdateBranch::Beta) == "<html>");
    CHECK(resolve_update(releases_for(R"({"message":"rate limited"})", UpdateBranch::Beta), UpdateChannel::PreRelease, "", "prerelease", "0.1.6", InstallFlavour::WindowsInstaller, "x86_64").reason == "unreadable");
}

TEST_CASE("The nightly key is good for nightlies only", "[OpenPrintHQ][Updates]")
{
    const std::vector<std::string> first{OPHQ_RELEASE_KEY};
    CHECK(update_keys("0.2.0") == first);
    CHECK(update_keys("1.0.0") == first);
    CHECK(update_keys("") == first);
    CHECK(update_keys("0.2.1").front() == OPHQ_RELEASE_KEY);
    CHECK(update_keys("0.2.1").size() == (std::string(OPHQ_NIGHTLY_KEY).empty() ? 1 : 2));
    CHECK(version_in_file_name("OpenPrintHQ_Windows_Installer_V0.1.6_x64.exe") == "0.1.6");
    CHECK(version_in_file_name("OpenPrintHQ_Linux_AppImage_Ubuntu2404_V0.1.6.AppImage") == "0.1.6");
    CHECK(version_in_file_name("OpenPrintHQ_Windows_Installer_V0.2.0_V0.2.1_x64.exe") == "0.2.0");
    CHECK(version_in_file_name("appcast.xml") == "");
}

TEST_CASE("An update waits for its moment", "[OpenPrintHQ][Updates]")
{
    UpdateMoment moment;
    moment.now    = 1000000;
    moment.idle_s = 24 * 3600;
    CHECK_FALSE(update_may_start(moment)); // off, and no time set
    moment.by_itself = true;
    CHECK(update_may_start(moment));
    moment.idle_s = UPDATE_IDLE_S - 1;
    CHECK_FALSE(update_may_start(moment));
    moment.idle_s = UPDATE_IDLE_S;
    moment.busy   = true;
    CHECK_FALSE(update_may_start(moment));
    moment.busy = false;
    // A time somebody picked: not before, and not under their hands.
    moment.by_itself = false;
    moment.set_for   = moment.now + 60;
    CHECK_FALSE(update_may_start(moment));
    moment.set_for = moment.now - 60;
    moment.idle_s  = 10;
    CHECK_FALSE(update_may_start(moment));
    moment.idle_s = UPDATE_IDLE_SET_S;
    CHECK(update_may_start(moment));
    // One that keeps failing doesn't restart the app every quarter of an hour.
    moment.failures  = 1;
    moment.failed_at = moment.now - 3599;
    CHECK_FALSE(update_may_start(moment));
    moment.failed_at = moment.now - 3600;
    CHECK(update_may_start(moment));
    moment.failures = 3;
    CHECK_FALSE(update_may_start(moment));
    moment.failed_at = moment.now - 24 * 3600;
    CHECK(update_may_start(moment));
    CHECK(look_is_due(100, 0));
    CHECK_FALSE(look_is_due(10000, 9000));
    CHECK(look_is_due(13000, 9000));
    CHECK(look_is_due(5, 9000)); // the clock was set back
}

TEST_CASE("each computer finds its own file in a release", "[OpenPrintHQ]")
{
    json assets = json::array();
    for (const char* name : {"OpenPrintHQ_Linux_V0.1.7_x64.AppImage.sig", "OpenPrintHQ_Linux_V0.1.7_x64.AppImage", "OpenPrintHQ_Mac_arm64_V0.1.7.dmg.sig",
                             "OpenPrintHQ_Mac_arm64_V0.1.7.dmg", "OpenPrintHQ_Windows_Installer_V0.1.7_x64.exe", "OpenPrintHQ_Windows_Installer_V0.1.7_x64.exe.sig"})
        assets.push_back({{"name", name}, {"size", 10}, {"digest", "sha256:" + std::string(64, 'a')},
                          {"browser_download_url", std::string("https://github.com/" OPHQ_REPOSITORY "/releases/download/v0.1.7/") + name}});
    json out       = release("0.1.7");
    out["assets"]  = assets;
    const auto one = [&](InstallFlavour flavour, const char* arch) {
        return resolve_update(json::array({out}).dump(), UpdateChannel::PreRelease, "", update_channel_key(UpdateChannel::PreRelease), "0.1.6", flavour, arch).asset.name;
    };
    CHECK(one(InstallFlavour::MacOSBundle, "arm64") == "OpenPrintHQ_Mac_arm64_V0.1.7.dmg");
    CHECK(one(InstallFlavour::MacOSBundle, "x86_64").empty());
    CHECK(one(InstallFlavour::WindowsInstaller, "x86_64") == "OpenPrintHQ_Windows_Installer_V0.1.7_x64.exe");
    CHECK(one(InstallFlavour::LinuxAppImage, "x86_64") == "OpenPrintHQ_Linux_V0.1.7_x64.AppImage");
}
