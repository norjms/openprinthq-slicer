#include <catch2/catch_all.hpp>

#include "libslic3r/OpenPrintHQ/HubCode.hpp"

using namespace Slic3r::OpenPrintHQ;
using Kind = HubInvite::Kind;

static const std::string secret = "00112233445566778899";

TEST_CASE("A setup code names the hub and its secret", "[OpenPrintHQ]")
{
    const std::string fingerprint = "00ff10ef20df30cf40bf50af609f708f";
    for (const std::string& hub : {"https://hub.example.com", "https://hub.example.com:8443", "http://192.168.1.20:3000", "http://printbox"})
        for (const std::string& print : {std::string(), fingerprint}) {
            const std::string code = write_setup_code(hub, secret, print);
            CAPTURE(hub, code);
            REQUIRE(code.compare(0, 5, "OPHQ1") == 0);
            REQUIRE(code.find_first_not_of("0123456789ABCDEFGHJKMNOPQRSTVWXYZ") == std::string::npos);
            const HubInvite invite = read_invite(code);
            CHECK(invite.kind == Kind::Code);
            CHECK(invite.hub == hub);
            CHECK(invite.secret == secret);
            CHECK(invite.fingerprint == print);
        }
}

TEST_CASE("A setup code is found in a whole email", "[OpenPrintHQ]")
{
    const std::string code = write_setup_code("https://hub.example.com", secret);
    // Wrapped by a mail program, quoted, in small letters, and with words before and after it.
    std::string wrapped;
    for (size_t i = 0; i < code.size(); ++i)
        wrapped += (i && i % 20 == 0 ? std::string("\r\n> ") : std::string()) + code[i];
    for (const std::string& text : {"Hi Sam,\n\nhere is your code: \"" + code + "\" It works once.\nJames", "Your code:\n" + wrapped + "\nthanks and see you Monday",
                                    "  " + code + "  ", "code " + code + " works for one hour", "\xE2\x80\x9C" + code + "\xE2\x80\x9D"}) {
        CAPTURE(text);
        const HubInvite invite = read_invite(text);
        CHECK(invite.kind == Kind::Code);
        CHECK(invite.hub == "https://hub.example.com");
    }
    std::string small(code);
    for (char& c : small)
        c = char(std::tolower((unsigned char) c));
    CHECK(read_invite(small).kind == Kind::Code);
}

TEST_CASE("A code with a part missing or wrong says so", "[OpenPrintHQ]")
{
    std::string code = write_setup_code("https://hub.example.com", secret);
    CHECK(read_invite(code.substr(0, code.size() - 4)).kind == Kind::Damaged);
    std::swap(code[12], code[13]);
    code[20] = code[20] == '7' ? '8' : '7';
    CHECK(read_invite(code).kind == Kind::Damaged);
    CHECK(read_invite("OPHQ1").kind == Kind::Damaged);
}

TEST_CASE("Links and addresses", "[OpenPrintHQ]")
{
    HubInvite invite = read_invite("open https://hub.example.com/pair?code=AbC_def-0123456789xyz please");
    CHECK(invite.kind == Kind::Pairing);
    CHECK(invite.hub == "https://hub.example.com");
    CHECK(invite.secret == "AbC_def-0123456789xyz");

    CHECK(read_invite("hub.example.com").hub == "https://hub.example.com");
    CHECK(read_invite(" HTTPS://Hub.Example.com:443/printers?x=1 ").hub == "https://hub.example.com");
    CHECK(read_invite("http://printbox").hub == "http://printbox");
    CHECK(read_invite("printbox:8080").hub == "https://printbox:8080");
    CHECK(read_invite("hello").kind == Kind::None);
    CHECK(read_invite("").kind == Kind::None);
    CHECK(read_invite("https://hub.example.com:99999").kind != Kind::Pairing);
}

TEST_CASE("What stands between the app and a hub has a name", "[OpenPrintHQ]")
{
    // The texts of Http::priv::curl_error(): curl's own sentence, what it or OpenSSL said, and the number.
    const auto error = [](const char* said, int number) { return std::string("curl:SSL peer certificate or SSH remote key was not OK:\n") + said + "\n[Error " + std::to_string(number) + "]"; };
    CHECK(hub_trouble(error("SSL certificate problem: unable to get local issuer certificate", 60)) == HubTrouble::UnknownCertificate);
    CHECK(hub_trouble(error("SSL certificate problem: self-signed certificate", 60)) == HubTrouble::UnknownCertificate);
    CHECK(hub_trouble(error("SSL certificate OpenSSL verify result: unable to get local issuer certificate (20)", 60)) == HubTrouble::UnknownCertificate);
    CHECK(hub_trouble(error("SSL certificate problem: certificate has expired", 60)) == HubTrouble::Expired);
    CHECK(hub_trouble(error("SSL certificate OpenSSL verify result: certificate is not yet valid (9)", 60)) == HubTrouble::NotYetValid);
    CHECK(hub_trouble(error("SSL: no alternative certificate subject name matches target hostname 'a.example.com'", 60)) == HubTrouble::OtherName);
    CHECK(hub_trouble(error("SSL: certificate subject name 'b' does not match target hostname 'a'", 60)) == HubTrouble::OtherName);
    CHECK(hub_trouble(error("TLS connect error: error:0A0000C6:SSL routines::packet length too long", 35)) == HubTrouble::NotSecure);
    CHECK(hub_trouble(error("TLS connect error: error:0A00010B:SSL routines::wrong version number", 35)) == HubTrouble::NotSecure);
    CHECK(hub_trouble(error("Recv failure: Connection reset by peer", 35)) == HubTrouble::None);
    CHECK(hub_trouble(error("Could not resolve host: a.example.com", 6)) == HubTrouble::None);
    CHECK(hub_trouble(error("Failed to connect to a.example.com port 443", 7)) == HubTrouble::None);
    CHECK(hub_trouble("") == HubTrouble::None);
}
