#include <algorithm>

#include <catch2/catch_all.hpp>

#include "catch2/catch_test_macros.hpp"
#include "slic3r/UpdateHelper/InstallDecision.hpp"
#include "slic3r/UpdateHelper/ReleaseSignature.hpp"

#include "libslic3r/OpenPrintHQ/Updates.hpp"
#include "libslic3r_version.h"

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

// Made with openssl for this test, as release.py makes a .p7s: openssl cms -sign -binary -outform DER -md sha256. Neither key
// was kept.
namespace {
const std::string TEST_SIGNER = "-----BEGIN CERTIFICATE-----\n"
    "MIIDDTCCAfWgAwIBAgIUR/VGZC62NqOY8Gj8CPnn8zvd4fAwDQYJKoZIhvcNAQEL\n"
    "BQAwFjEUMBIGA1UEAwwLVGVzdCBzaWduZXIwHhcNMjcwMTAyMDExNTUxWhcNNDYx\n"
    "MjI4MDExNTUxWjAWMRQwEgYDVQQDDAtUZXN0IHNpZ25lcjCCASIwDQYJKoZIhvcN\n"
    "AQEBBQADggEPADCCAQoCggEBAL2cNX+Ju2FNqCf72IQhAyKhLJc3EIye5KPRfpjI\n"
    "QQfr0cuEFLkZyLxkNvhNQzd2OID4bFC7rmHmNoR4kDlY74l+3zyYmrHlNUGc7/Xl\n"
    "fanOVumbsyQoP4Rr6niNLaECUYGyZe0QWrAfDlBPO3zh4/C7bjRuWseel2JrDgfy\n"
    "Lr8ra6TlQIkcrCAV2WwSzSnYvdUUx9MsbRTUEoaCbLv2uiOe9R066SZ9vikwTQPP\n"
    "efRDXTaiaXNkLZS+O4a0a7/VKLv0uRi/xoGgzbc7FtEVvayuK/clvcApkfPsXn3X\n"
    "ogw9YP/Ho9gOCt/7a+Mfs6fklSjjA41nc4den+4dKnIQAnECAwEAAaNTMFEwHQYD\n"
    "VR0OBBYEFBKXTuVqdpNwAR2QlCZctc1qzmQkMB8GA1UdIwQYMBaAFBKXTuVqdpNw\n"
    "AR2QlCZctc1qzmQkMA8GA1UdEwEB/wQFMAMBAf8wDQYJKoZIhvcNAQELBQADggEB\n"
    "AHrc5y9UNxvS8VfwuRDS/19+PIH9Mi2BAQmuSr8GbpTjeX0dT5xU8eNQZEQP9Vq6\n"
    "nNfk1Jfmapm2sU3TyfmqcExYpEGMKGX6fiPxBcQPTLW+F5vu/qWonmr3FVt6eKBE\n"
    "ZFjYcHwrh8w097wxIZ9poDfCN+IAcJfufF5JqNDWdZJLce/CRPrfMFQexr2aVAR6\n"
    "jBtKlQHPtEV24DUvqw4anr7Jc3wqjquwV3Bc4+pcAq8T+viODpD/X9Oq89HsIpjJ\n"
    "w5v7/Pg30Y1M8XQJa7XA/SpiEoL0CnxzQoCnzr1jaL+Stpp8LlZgKYLGwOmCTv1h\n"
    "jb8MNLLm1kqcxv0zLkKVWJk=\n"
    "-----END CERTIFICATE-----\n";
const std::string SOMEBODY_ELSE = "-----BEGIN CERTIFICATE-----\n"
    "MIIDETCCAfmgAwIBAgIUKjHUG2RoSrMz/3GM1tQjtlP8SuAwDQYJKoZIhvcNAQEL\n"
    "BQAwGDEWMBQGA1UEAwwNU29tZWJvZHkgZWxzZTAeFw0yNzAxMDIwMTE1NTJaFw00\n"
    "NjEyMjgwMTE1NTJaMBgxFjAUBgNVBAMMDVNvbWVib2R5IGVsc2UwggEiMA0GCSqG\n"
    "SIb3DQEBAQUAA4IBDwAwggEKAoIBAQC6if1Ou3hJYBkM7byB1aOAUpLpVoTM6nnR\n"
    "Q3B9uMpv7bpb/2xqJknQeRvwx/JE53J1kyAaf/3mCO4Qd+AwV19sNMqY267xEQtB\n"
    "HteYj2iNtJM6NAsFUBN5OG1M6/QEwexE+62SJ5xJqunfrgnHlQRTixQ9p8aKPyuI\n"
    "eXgF4dZGZ5d6arz/fWzz9Nzlo10ElsYCP5KTYT76FNEKHwg92YqZ9dobdaK4G+Tu\n"
    "j3vsqd9lik75Sd3/MKdwyua/plJ6EZFOcnwScEye9THUr6DB4eUBxLYq0IJk9KIa\n"
    "WMX/+2xq+up2ZxT5tAoXL+2gFrqDptmD/9GD36o0rB1YCrkpG0WbAgMBAAGjUzBR\n"
    "MB0GA1UdDgQWBBR09WfyNTnJWuVBDEfJk1dfQ3ZiMjAfBgNVHSMEGDAWgBR09Wfy\n"
    "NTnJWuVBDEfJk1dfQ3ZiMjAPBgNVHRMBAf8EBTADAQH/MA0GCSqGSIb3DQEBCwUA\n"
    "A4IBAQBI+lt9vsV7SYlKa7bzZthp81q31NUKWZlgeasT17MLEts9Z7hs105y38Xy\n"
    "l0JJqu08+M3Jryx9qOfuCVHjckjoTMPd8dWUfMn955b0cVFRJ4hZmM5czbZ+/XBa\n"
    "G4ZAbLpHNOMzG8c+HQ+t2wkFnrZxEDW7Jezfv88rZdFWrCMq1itaVqNDO4927xhy\n"
    "ALSqY33/FLqfJoNtLoI+zYFqZiBdS8RFt9Wxsh84R7OB1YGHY2sadAoixhGvOSmn\n"
    "RvOTUSJdmeBqUvWDJgM9fA/n7XWl7u/FNiWMqOKmcpXNTw0p9f4twaCv0aj4oZhX\n"
    "B3ul1dSs271ymJHlutKvrD1WxztJ\n"
    "-----END CERTIFICATE-----\n";
const std::string SIGNED_RELEASE =
    "MIIFiQYJKoZIhvcNAQcCoIIFejCCBXYCAQExDTALBglghkgBZQMEAgEwCwYJKoZIhvcNAQcBoIIDETCCAw0wggH1oAMCAQICFEf1RmQutjajmPBo/Aj55/M7"
    "3eHwMA0GCSqGSIb3DQEBCwUAMBYxFDASBgNVBAMMC1Rlc3Qgc2lnbmVyMB4XDTI3MDEwMjAxMTU1MVoXDTQ2MTIyODAxMTU1MVowFjEUMBIGA1UEAwwLVGVz"
    "dCBzaWduZXIwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQC9nDV/ibthTagn+9iEIQMioSyXNxCMnuSj0X6YyEEH69HLhBS5Gci8ZDb4TUM3djiA"
    "+GxQu65h5jaEeJA5WO+Jft88mJqx5TVBnO/15X2pzlbpm7MkKD+Ea+p4jS2hAlGBsmXtEFqwHw5QTzt84ePwu240blrHnpdiaw4H8i6/K2uk5UCJHKwgFdls"
    "Es0p2L3VFMfTLG0U1BKGgmy79rojnvUdOukmfb4pME0Dz3n0Q102omlzZC2UvjuGtGu/1Si79LkYv8aBoM23OxbRFb2sriv3Jb3AKZHz7F5916IMPWD/x6PY"
    "Dgrf+2vjH7On5JUo4wONZ3OHXp/uHSpyEAJxAgMBAAGjUzBRMB0GA1UdDgQWBBQSl07lanaTcAEdkJQmXLXNas5kJDAfBgNVHSMEGDAWgBQSl07lanaTcAEd"
    "kJQmXLXNas5kJDAPBgNVHRMBAf8EBTADAQH/MA0GCSqGSIb3DQEBCwUAA4IBAQB63OcvVDcb0vFX8LkQ0v9ffjyB/TItgQEJrkq/Bm6U43l9HU+cVPHjUGRE"
    "D/VaupzX5NSX5mqZtrFN08n5qnBMWKRBjChl+n4j8QXED0y1vheb7v6lqJ5q9xVbenigRGRY2HB8K4fMNPe8MSGfaaA3wjfiAHCX7nxeSajQ1nWSS3HvwkT6"
    "3zBUHsa9mlQEeowbSpUBz7RFduA1L6sOGp6+yXN8Ko6rsFdwXOPqXAKvE/r4jg6Q/1/TqvPR7CKYycOb+/z4N9GNTPF0CWu1wP0qYhKC9Ap8c0KAp869Y2i/"
    "kraafC5WYCmCxsDpgk79YY2/DDSy5tZKnMb9My5ClViZMYICPjCCAjoCAQEwLjAWMRQwEgYDVQQDDAtUZXN0IHNpZ25lcgIUR/VGZC62NqOY8Gj8CPnn8zvd"
    "4fAwCwYJYIZIAWUDBAIBoIHkMBgGCSqGSIb3DQEJAzELBgkqhkiG9w0BBwEwHAYJKoZIhvcNAQkFMQ8XDTI3MDEwMjAxMTU1MlowLwYJKoZIhvcNAQkEMSIE"
    "IKTUUewjRjcm9yxD1kxxCWj2tgLNZTtN6K3uG1ViQKgpMHkGCSqGSIb3DQEJDzFsMGowCwYJYIZIAWUDBAEqMAsGCWCGSAFlAwQBFjALBglghkgBZQMEAQIw"
    "CgYIKoZIhvcNAwcwDgYIKoZIhvcNAwICAgCAMA0GCCqGSIb3DQMCAgFAMAcGBSsOAwIHMA0GCCqGSIb3DQMCAgEoMA0GCSqGSIb3DQEBAQUABIIBADYbsuHF"
    "PEmOKmdD/nALr13KB7K4yFZHm5+Ya+Uh2hrM4EIwueE0QqrxipMjJveoPodlaNE4sU0qHQKTyRNmQ799bqd+k+srsJZN6wWqh6vS2nMYc4Lu34XBYheJXvxS"
    "IyFXNymKvUObUrUZZnUD0G+5snxd1/SfdAhZBQyvsZaZrV/Tx5Uitaq0bRv2mchUf2MJacYCgs+uRB3F0vCMQRs3k+1i8U1MiwTz6G5quxcZFbs5CYNbyB+i"
    "PWML4oSc4p93knVj/v/9EgR9DrT2s0nJu8/qDs7kbUNcSgnTZgMtcWBTrbo2O634wm+hBiDMFosNCHCfPK00W8eU+nb1H2U=";
} // namespace

TEST_CASE("Only the project certificate's signature over the same bytes is accepted", "[UpdateHelper][OpenPrintHQ]")
{
    using namespace Slic3r::Updater;
    std::string signature(SIGNED_RELEASE.size() / 4 * 3, '\0');
    REQUIRE(EVP_DecodeBlock(reinterpret_cast<unsigned char*>(signature.data()), reinterpret_cast<const unsigned char*>(SIGNED_RELEASE.data()), int(SIGNED_RELEASE.size())) > 0);
    signature.resize(signature.size() - std::count(SIGNED_RELEASE.begin(), SIGNED_RELEASE.end(), '='));
    CHECK(certificate_signature_valid("release", signature, TEST_SIGNER));
    CHECK_FALSE(certificate_signature_valid("releasf", signature, TEST_SIGNER));
    CHECK_FALSE(certificate_signature_valid("", signature, TEST_SIGNER));
    // It brings its own certificate along, which must not count.
    CHECK_FALSE(certificate_signature_valid("release", signature, SOMEBODY_ELSE));
    CHECK_FALSE(certificate_signature_valid("release", signature, OPHQ_CERTIFICATE));
    CHECK_FALSE(certificate_signature_valid("release", signature, ""));
    CHECK_FALSE(certificate_signature_valid("release", "", TEST_SIGNER));
    CHECK_FALSE(certificate_signature_valid("release", "Not Found", TEST_SIGNER));
    CHECK_FALSE(certificate_signature_valid("release", signature.substr(0, signature.size() - 40), TEST_SIGNER));
    std::string changed = signature;
    changed[changed.size() - 5] ^= 1;
    CHECK_FALSE(certificate_signature_valid("release", changed, TEST_SIGNER));

    // Both are needed, unless the version has no certificate's.
    const std::string key = "PUAXw+hDiVqStwqnTRt+vJyYLM8uxJaMwM1V8Sr0Zgw=";
    const std::string ed  = "kqAJqfDUyrhyDoILX2QlQKKye1QWUD+Ps3YiI+vbadoIWsHkPhWZbkWPNhPQ8R2MOHsurrQwKu6wDSkWErsMAA==";
    CHECK(made_by_us("r", ed, {key}, "", ""));
    CHECK_FALSE(made_by_us("r", ed, {key}, "", TEST_SIGNER));
    CHECK_FALSE(made_by_us("r", ed, {key}, signature, TEST_SIGNER));
    CHECK_FALSE(made_by_us("release", ed, {key}, signature, TEST_SIGNER));
    CHECK_FALSE(made_by_us("r", ed, {}, "", ""));
}

TEST_CASE("The certificate in the app is the one the policy names", "[UpdateHelper][OpenPrintHQ]")
{
    CHECK(Slic3r::Updater::certificate_fingerprint(OPHQ_CERTIFICATE) == "53:AF:2A:62:BE:A5:A3:EF:B2:EE:30:DA:31:7E:91:DE:4D:12:21:40:E1:D9:C3:D3:F6:59:7E:91:68:F7:71:67");
    CHECK(Slic3r::Updater::certificate_fingerprint("nothing").empty());
    CHECK(Slic3r::OpenPrintHQ::update_certificate("0.2.0") == OPHQ_CERTIFICATE);
    CHECK(Slic3r::OpenPrintHQ::update_certificate("1.0.0") == OPHQ_CERTIFICATE);
    CHECK(Slic3r::OpenPrintHQ::update_certificate("") == OPHQ_CERTIFICATE);
    CHECK(Slic3r::OpenPrintHQ::update_certificate("0.2.1").empty());
}
