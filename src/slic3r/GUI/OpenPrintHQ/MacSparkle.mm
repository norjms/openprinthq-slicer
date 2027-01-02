#include "MacSparkle.hpp"

#ifdef ORCA_HAVE_SPARKLE

#import <Cocoa/Cocoa.h>
#import <Sparkle/Sparkle.h>

#include <algorithm>
#include <utility>

#include <boost/log/trivial.hpp>

#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"
#include "slic3r/Utils/Http.hpp"

namespace {

std::function<void(int)>                s_progress;
std::function<void(const std::string&)> s_done;
std::string                             s_version, s_feed, s_signed; // the feed's address, and what it said when its signature was checked
uint64_t                                s_size = 0, s_got = 0;
void (^s_go)(SPUUserUpdateChoice)              = nil; // Sparkle waits for this answer before it closes the app

void finish(const std::string& why)
{
    if (!why.empty())
        BOOST_LOG_TRIVIAL(warning) << "Sparkle: " << why;
    if (auto done = std::exchange(s_done, nullptr))
        done(why);
}

std::string text(NSError* error)
{
    std::string all;
    for (; error != nil; error = error.userInfo[NSUnderlyingErrorKey])
        all += (all.empty() ? "" : "; ") + std::string(error.localizedDescription.UTF8String ?: "");
    return all.empty() ? "Sparkle gave no reason" : all;
}

// Sparkle reads the feed again by itself, and only over http. What it found has to be in the feed that was signed.
bool was_signed(SUAppcastItem* item)
{
    NSString* signature = item.propertiesDictionary[@"enclosure"][@"sparkle:edSignature"];
    for (NSString* one : {item.fileURL.absoluteString, item.versionString, signature})
        if (one.length == 0 || s_signed.find(one.UTF8String) == std::string::npos)
            return false;
    return true;
}

} // namespace

// Answers what Sparkle's own windows would ask: take the version that was asked for, and wait with putting it in.
@interface OphqSparkleDriver : NSObject <SPUUserDriver, SPUUpdaterDelegate>
@end

@implementation OphqSparkleDriver

- (NSString*)feedURLStringForUpdater:(SPUUpdater*)updater
{
    return [NSString stringWithUTF8String:s_feed.c_str()];
}

- (NSSet<NSString*>*)allowedChannelsForUpdater:(SPUUpdater*)updater
{
    return [NSSet setWithObjects:@"beta", @"nightly", @"prerelease", nil];
}

- (void)showUpdatePermissionRequest:(SPUUpdatePermissionRequest*)request reply:(void (^)(SUUpdatePermissionResponse*))reply
{
    reply([[SUUpdatePermissionResponse alloc] initWithAutomaticUpdateChecks:NO sendSystemProfile:NO]);
}

- (void)showUserInitiatedUpdateCheckWithCancellation:(void (^)(void))cancellation {}

- (void)showUpdateFoundWithAppcastItem:(SUAppcastItem*)item state:(SPUUserUpdateState*)state reply:(void (^)(SPUUserUpdateChoice))reply
{
    if (s_version != (item.displayVersionString.UTF8String ?: "")) {
        reply(SPUUserUpdateChoiceDismiss);
        finish("the feed offers " + std::string(item.displayVersionString.UTF8String ?: "?") + ", not " + s_version);
        return;
    }
    if (!was_signed(item)) {
        reply(SPUUserUpdateChoiceDismiss);
        finish("the feed changed after its signature was checked");
        return;
    }
    if (state.stage == SPUUserUpdateStageInstalling) {
        s_go = [reply copy]; // downloaded and unpacked before
        finish({});
        return;
    }
    reply(SPUUserUpdateChoiceInstall);
}

- (void)showUpdateReleaseNotesWithDownloadData:(SPUDownloadData*)data {}
- (void)showUpdateReleaseNotesFailedToDownloadWithError:(NSError*)error {}

- (void)showUpdateNotFoundWithError:(NSError*)error acknowledgement:(void (^)(void))acknowledgement
{
    acknowledgement();
    finish("nothing newer in the feed: " + text(error));
}

- (void)showUpdaterError:(NSError*)error acknowledgement:(void (^)(void))acknowledgement
{
    s_go = nil;
    acknowledgement();
    finish(text(error));
}

- (void)showDownloadInitiatedWithCancellation:(void (^)(void))cancellation
{
    s_size = s_got = 0;
}

- (void)showDownloadDidReceiveExpectedContentLength:(uint64_t)length { s_size = length; }

- (void)showDownloadDidReceiveDataOfLength:(uint64_t)length
{
    const auto percent = [] { return s_size > 0 ? int(std::min<uint64_t>(100, s_got * 100 / s_size)) : 0; };
    const int  before  = percent();
    s_got += length;
    if (s_progress && percent() != before)
        s_progress(percent());
}

- (void)showDownloadDidStartExtractingUpdate {}
- (void)showExtractionReceivedProgress:(double)progress {}

- (void)showReadyToInstallAndRelaunch:(void (^)(SPUUserUpdateChoice))reply
{
    s_go = [reply copy];
    finish({});
}

- (void)showInstallingUpdateWithApplicationTerminated:(BOOL)terminated retryTerminatingApplication:(void (^)(void))retry
{
    BOOST_LOG_TRIVIAL(info) << "Sparkle: installing" << (terminated ? "" : "; the app closes");
}

- (void)showUpdateInstalledAndRelaunched:(BOOL)relaunched acknowledgement:(void (^)(void))acknowledgement { acknowledgement(); }
- (void)dismissUpdateInstallation { s_go = nil; }

@end

namespace {

OphqSparkleDriver* s_driver  = nil;
SPUUpdater*        s_updater = nil;

bool started(std::string& why)
{
    if (s_updater != nil)
        return true;
    // A build for this computer alone has no key, and Sparkle does not start without one.
    if ([[[NSBundle mainBundle] infoDictionary][@"SUPublicEDKey"] length] == 0) {
        why = "this copy of the app has no update key";
        return false;
    }
    s_driver            = [[OphqSparkleDriver alloc] init];
    SPUUpdater* updater = [[SPUUpdater alloc] initWithHostBundle:[NSBundle mainBundle] applicationBundle:[NSBundle mainBundle] userDriver:s_driver delegate:s_driver];
    NSError*    error   = nil;
    if (![updater startUpdater:&error]) {
        why = text(error);
        return false;
    }
    updater.automaticallyChecksForUpdates = NO; // HubUpdates looks
    s_updater                             = updater;
    return true;
}

void check()
{
    std::string why;
    if (!started(why)) {
        finish(why);
        return;
    }
    if (!s_updater.canCheckForUpdates) {
        finish("Sparkle is busy");
        return;
    }
    [s_updater checkForUpdates];
}

} // namespace

namespace Slic3r { namespace GUI { namespace MacSparkle {

void fetch(const std::string& version, const std::string& file, std::function<void(int)> progress, std::function<void(const std::string&)> done)
{
    if (s_go != nil && version == s_version) {
        done({});
        return;
    }
    if (s_go != nil)
        std::exchange(s_go, nil)(SPUUserUpdateChoiceDismiss); // a newer one came out while it waited
    s_done     = nullptr;
    s_version  = version;
    s_progress = std::move(progress);
    s_done     = std::move(done);

    // The release's own feed, with a signature over the whole of it: it says which file the version is and what its
    // signature must be, so a nightly's key can't bring in what is numbered as a Beta or a Release.
    const std::string url  = file.substr(0, file.rfind('/') + 1) + "appcast.xml";
    const auto        fail = [version](const std::string& why) {
        wxGetApp().CallAfter([version, why] {
            if (version == s_version)
                finish(why);
        });
    };
    Http::get(url)
        .tls_verify(true)
        .timeout_max(60)
        .on_error([fail](std::string, std::string error, unsigned status) { fail("the feed did not come: HTTP " + std::to_string(status) + ", " + error); })
        .on_complete([url, version, fail](std::string feed, unsigned) {
            Http::get(url + ".sig")
                .tls_verify(true)
                .timeout_max(60)
                .on_error([fail](std::string, std::string error, unsigned status) { fail("the feed's signature did not come: HTTP " + std::to_string(status) + ", " + error); })
                .on_complete([feed, url, version, fail](std::string signature, unsigned) {
                    const std::string certificate = OpenPrintHQ::update_certificate(version);
                    const auto        decide      = [=](const std::string& by_certificate) {
                        if (!Updater::made_by_us(feed, signature, OpenPrintHQ::update_keys(version), by_certificate, certificate)) {
                            fail("the feed is not signed by " OPHQ_APP_NAME);
                            return;
                        }
                        wxGetApp().CallAfter([feed, url, version] {
                            if (version != s_version)
                                return;
                            s_signed = feed;
                            s_feed   = url;
                            check();
                        });
                    };
                    if (certificate.empty()) {
                        decide({});
                        return;
                    }
                    Http::get(url + ".p7s")
                        .tls_verify(true)
                        .timeout_max(60)
                        .size_limit(Updater::CERTIFICATE_SIGNATURE_MAX)
                        .on_error([fail](std::string, std::string error, unsigned status) { fail("the feed's signature by the certificate did not come: HTTP " + std::to_string(status) + ", " + error); })
                        .on_complete([decide](std::string by_certificate, unsigned) { decide(by_certificate); })
                        .perform();
                })
                .perform();
        })
        .perform();
}

bool install(std::string& error)
{
    if (s_go == nil) {
        error = "Sparkle has nothing ready";
        return false;
    }
    // Closes the app through its own quit, opens the new one, and leaves the old one in place if it can't.
    std::exchange(s_go, nil)(SPUUserUpdateChoiceInstall);
    return true;
}

}}} // namespace Slic3r::GUI::MacSparkle

#else

namespace Slic3r { namespace GUI { namespace MacSparkle {

void fetch(const std::string&, const std::string&, std::function<void(int)>, std::function<void(const std::string&)> done) { done("this build has no Sparkle"); }
bool install(std::string& error)
{
    error = "this build has no Sparkle";
    return false;
}

}}} // namespace Slic3r::GUI::MacSparkle

#endif
