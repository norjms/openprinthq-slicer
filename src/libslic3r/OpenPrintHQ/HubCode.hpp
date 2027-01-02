#ifndef slic3r_OpenPrintHQ_HubCode_hpp_
#define slic3r_OpenPrintHQ_HubCode_hpp_

#include <string>

// What a person pastes into "Connect to your hub": a setup code from the hub, a link from its Connect a phone page, or
// the hub's own address. Text around it, line breaks and quotes don't matter: a whole email can be pasted.
namespace Slic3r { namespace OpenPrintHQ {

struct HubInvite
{
    enum class Kind {
        None,    // nothing in the text says where a hub is
        Damaged, // a setup code is there, but a part is missing or wrong
        Code,    // a setup code: hub and secret
        Pairing, // a link https://<hub>/pair?code=...: hub and secret
        Address  // a hub's address
    };
    Kind        kind{Kind::None};
    std::string hub;         // scheme://host[:port], no path and no trailing slash
    std::string secret;      // Code: the code's secret in lowercase hex; Pairing: the link's code
    std::string fingerprint; // Code: the first 16 bytes of the hub's certificate's SHA-256 in lowercase hex, when the
                             // hub's certificate is one the computer would not trust by itself
};

HubInvite read_invite(const std::string& text);

// A setup code, "OPHQ1" and then only digits and capital letters without I, L, O and U (Crockford's base 32), so it is
// one word that a double click selects. The bytes: flags (1: port, 2: fingerprint, 4: http), the secret's 10 bytes, the
// port's 2 bytes when it isn't the usual one, the fingerprint's 16 bytes when there is one, the host's name, and a
// CRC-16/CCITT-FALSE of all before it.
// Empty when `hub`, `secret` (20 hex digits) or `fingerprint` (32, or none) can't be written.
std::string write_setup_code(const std::string& hub, const std::string& secret, const std::string& fingerprint = {});

// scheme://host[:port] of an address as a person types it ("hub.example.com", "https://hub.example.com/printers");
// empty when it is none. https unless http is written out.
std::string hub_address(const std::string& typed);

// Why a hub gave no answer, from what curl said of the request (Http's error text). None: nobody is there.
enum class HubTrouble { None, UnknownCertificate, Expired, NotYetValid, OtherName, NotSecure };

HubTrouble hub_trouble(const std::string& http_error);

}} // namespace Slic3r::OpenPrintHQ

#endif
