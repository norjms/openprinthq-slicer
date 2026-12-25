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
