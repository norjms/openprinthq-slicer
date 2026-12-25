#include <catch2/catch_all.hpp>

#include "catch2/catch_test_macros.hpp"
#include "slic3r/UpdateHelper/InstallDecision.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"

using namespace Slic3r;

// A per-user tree, which is what a fresh install is, is writable by the account
// that runs the application.
TEST_CASE("An install into a writable tree runs without the administrator prompt", "[UpdateHelper]")
{
    CHECK_FALSE(Slic3r::Updater::install_needs_elevation(true));
}

TEST_CASE("An install into a tree this user cannot write goes through the prompt", "[UpdateHelper]")
{
    CHECK(Slic3r::Updater::install_needs_elevation(false));
}

// OpenPrintHQ: the signature on a release. Test vectors 2 and 1 of RFC 8032, section 7.1.
TEST_CASE("Only the release key's signature over the same bytes is accepted", "[UpdateHelper]")
{
    using Slic3r::Updater::release_signature_valid;
    const std::string key       = "PUAXw+hDiVqStwqnTRt+vJyYLM8uxJaMwM1V8Sr0Zgw=";
    const std::string signature = "kqAJqfDUyrhyDoILX2QlQKKye1QWUD+Ps3YiI+vbadoIWsHkPhWZbkWPNhPQ8R2MOHsurrQwKu6wDSkWErsMAA==";
    const std::string other_key = "11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=";
    CHECK(release_signature_valid("r", signature, key));
    CHECK(release_signature_valid("r", signature + "\r\n", key));
    CHECK_FALSE(release_signature_valid("s", signature, key));
    CHECK_FALSE(release_signature_valid("", signature, key));
    CHECK_FALSE(release_signature_valid("r", signature, other_key));
    CHECK_FALSE(release_signature_valid("r", signature.substr(4), key));
    CHECK_FALSE(release_signature_valid("r", "", key));
    CHECK_FALSE(release_signature_valid("r", "Not Found", key));
    CHECK_FALSE(release_signature_valid("r", signature, ""));
}
