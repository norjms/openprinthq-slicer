#include "HubCode.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <regex>
#include <vector>

namespace Slic3r { namespace OpenPrintHQ {

namespace {

constexpr const char* DIGITS = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr const char* PREFIX = "OPHQ1";

enum Flags : uint8_t { fPort = 1, fFingerprint = 2, fHttp = 4 };
constexpr size_t SECRET_BYTES = 10, FINGERPRINT_BYTES = 16;

uint16_t crc16(const uint8_t* data, size_t size)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= uint16_t(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = uint16_t((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

int digit_value(char c)
{
    switch (c) {
    case 'O': return 0;
    case 'I':
    case 'L': return 1;
    default: break;
    }
    for (int i = 0; i < 32; ++i)
        if (DIGITS[i] == c)
            return i;
    return -1;
}

std::string to_hex(const uint8_t* data, size_t size)
{
    static const char* hex = "0123456789abcdef";
    std::string        out;
    for (size_t i = 0; i < size; ++i) {
        out += hex[data[i] >> 4];
        out += hex[data[i] & 15];
    }
    return out;
}

bool from_hex(const std::string& text, size_t bytes, std::vector<uint8_t>& out)
{
    if (text.size() != bytes * 2)
        return false;
    for (size_t i = 0; i < text.size(); i += 2) {
        int value = 0;
        for (size_t k = 0; k < 2; ++k) {
            const char c = char(std::tolower((unsigned char) text[i + k]));
            const int  d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0)
                return false;
            value = value * 16 + d;
        }
        out.push_back(uint8_t(value));
    }
    return true;
}

bool host_name(const std::string& host)
{
    if (host.empty() || host.size() > 253 || host.front() == '.' || host.front() == '-' || host.back() == '-')
        return false;
    return std::all_of(host.begin(), host.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '.' || c == '-'; });
}

// The bytes of a code's digits, or false where they don't add up to a whole code.
bool read_code(const std::string& digits, HubInvite& out)
{
    std::vector<uint8_t> bytes;
    uint32_t             buffer = 0;
    int                  bits   = 0;
    for (char c : digits) {
        buffer = (buffer << 5) | uint32_t(digit_value(c));
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            bytes.push_back(uint8_t(buffer >> bits));
            buffer &= (1u << bits) - 1;
        }
    }
    // A code has no digit to spare, and the bits left over are zero.
    if (bits >= 5 || buffer != 0 || bytes.size() < 1 + SECRET_BYTES + 1 + 2)
        return false;
    const size_t body = bytes.size() - 2;
    if (crc16(bytes.data(), body) != uint16_t(bytes[body] << 8 | bytes[body + 1]))
        return false;
    const uint8_t flags = bytes[0];
    if (flags & ~(fPort | fFingerprint | fHttp))
        return false;
    size_t       at     = 1;
    const size_t fixed  = 1 + SECRET_BYTES + ((flags & fPort) ? 2 : 0) + ((flags & fFingerprint) ? FINGERPRINT_BYTES : 0);
    if (body <= fixed)
        return false;
    out.secret = to_hex(bytes.data() + at, SECRET_BYTES);
    at += SECRET_BYTES;
    int port = 0;
    if (flags & fPort) {
        port = bytes[at] << 8 | bytes[at + 1];
        at += 2;
    }
    if (flags & fFingerprint) {
        out.fingerprint = to_hex(bytes.data() + at, FINGERPRINT_BYTES);
        at += FINGERPRINT_BYTES;
    }
    const std::string host(bytes.begin() + at, bytes.begin() + body);
    if (!host_name(host))
        return false;
    out.hub  = std::string((flags & fHttp) ? "http://" : "https://") + host + (port ? ":" + std::to_string(port) : "");
    out.kind = HubInvite::Kind::Code;
    return true;
}

} // namespace

std::string hub_address(const std::string& typed)
{
    static const std::regex address(R"(^\s*(?:(https?)://)?([A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?)(?::(\d{1,5}))?(?:[/?#]\S*)?\s*$)", std::regex::icase);
    std::smatch             m;
    if (!std::regex_match(typed, m, address))
        return {};
    std::string scheme = m[1].matched ? m[1].str() : "https";
    std::string host   = m[2].str();
    std::transform(scheme.begin(), scheme.end(), scheme.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::transform(host.begin(), host.end(), host.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    // One word is a hub's address only when it says so: "http://printbox", "printbox:8080" or "localhost".
    if (host.find('.') == std::string::npos && !m[1].matched && !m[3].matched && host != "localhost")
        return {};
    std::string out = scheme + "://" + host;
    if (m[3].matched) {
        const int port = std::stoi(m[3].str());
        if (port < 1 || port > 65535)
            return {};
        if (port != (scheme == "https" ? 443 : 80))
            out += ":" + std::to_string(port);
    }
    return out;
}

HubInvite read_invite(const std::string& text)
{
    HubInvite out;

    // A code, with whatever a mail program put between its parts.
    std::string upper(text);
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    const auto skipped = [](unsigned char c) { return std::isspace(c) || c == '"' || c == '\'' || c == '>' || c == '-' || c == '=' || c >= 0x80; };
    bool       damaged = false;
    for (size_t start = 0; start < upper.size(); ++start) {
        if (upper[start] != 'O')
            continue;
        size_t at = start, matched = 0;
        while (at < upper.size() && matched < 5) {
            if (matched > 0 && skipped(upper[at])) {
                ++at;
                continue;
            }
            if (upper[at] != PREFIX[matched])
                break;
            ++matched;
            ++at;
        }
        if (matched < 5)
            continue;
        damaged = true;
        // The text after a code runs on in letters too, so every length is tried; the check part tells which one is it.
        std::string digits;
        for (; at < upper.size() && digits.size() < 600; ++at) {
            if (skipped(upper[at]))
                continue;
            if (digit_value(upper[at]) < 0)
                break;
            digits += upper[at];
            if (digits.size() >= 23 && read_code(digits, out))
                return out;
        }
    }

    static const std::regex pairing(R"((https?://[A-Za-z0-9.-]+(?::\d{1,5})?)/pair/?\?(?:[^\s"'<>]*&)?code=([A-Za-z0-9_-]{16,}))", std::regex::icase);
    std::smatch             m;
    if (std::regex_search(text, m, pairing)) {
        out.kind   = HubInvite::Kind::Pairing;
        out.hub    = hub_address(m[1].str());
        out.secret = m[2].str();
        return out;
    }
    if (damaged) {
        out.kind = HubInvite::Kind::Damaged;
        return out;
    }
    out.hub = hub_address(text);
    if (out.hub.empty()) {
        static const std::regex link(R"(https?://[A-Za-z0-9.-]+(?::\d{1,5})?)", std::regex::icase);
        if (std::regex_search(text, m, link))
            out.hub = hub_address(m[0].str());
    }
    out.kind = out.hub.empty() ? HubInvite::Kind::None : HubInvite::Kind::Address;
    return out;
}

HubTrouble hub_trouble(const std::string& http_error)
{
    const auto says = [&http_error](const char* words) { return http_error.find(words) != std::string::npos; };
    // CURLE_PEER_FAILED_VERIFICATION; the reason is OpenSSL's, or curl's own for the name.
    if (says("[Error 60]")) {
        if (says("has expired"))
            return HubTrouble::Expired;
        if (says("not yet valid"))
            return HubTrouble::NotYetValid;
        if (says("does not match") || says("no alternative certificate subject name"))
            return HubTrouble::OtherName;
        return HubTrouble::UnknownCertificate;
    }
    // CURLE_SSL_CONNECT_ERROR with something there that speaks another language. Cut off halfway is not that.
    if (says("[Error 35]") && (says("wrong version number") || says("packet length too long") || says("http request") || says("unknown protocol") || says("record layer failure")))
        return HubTrouble::NotSecure;
    return HubTrouble::None;
}

std::string write_setup_code(const std::string& hub, const std::string& secret, const std::string& fingerprint)
{
    const std::string address = hub_address(hub);
    if (address.empty())
        return {};
    const bool  http = address.compare(0, 7, "http://") == 0;
    std::string host = address.substr(http ? 7 : 8);
    int         port = 0;
    if (const size_t colon = host.find(':'); colon != std::string::npos) {
        port = std::stoi(host.substr(colon + 1));
        host.erase(colon);
    }
    std::vector<uint8_t> bytes{uint8_t((port ? fPort : 0) | (fingerprint.empty() ? 0 : fFingerprint) | (http ? fHttp : 0))};
    if (!from_hex(secret, SECRET_BYTES, bytes))
        return {};
    if (port) {
        bytes.push_back(uint8_t(port >> 8));
        bytes.push_back(uint8_t(port));
    }
    if (!fingerprint.empty() && !from_hex(fingerprint, FINGERPRINT_BYTES, bytes))
        return {};
    bytes.insert(bytes.end(), host.begin(), host.end());
    const uint16_t crc = crc16(bytes.data(), bytes.size());
    bytes.push_back(uint8_t(crc >> 8));
    bytes.push_back(uint8_t(crc));

    std::string out    = PREFIX;
    uint32_t    buffer = 0;
    int         bits   = 0;
    for (uint8_t byte : bytes) {
        buffer = (buffer << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out += DIGITS[(buffer >> bits) & 31];
        }
        buffer &= (1u << bits) - 1;
    }
    if (bits > 0)
        out += DIGITS[(buffer << (5 - bits)) & 31];
    return out;
}

}} // namespace Slic3r::OpenPrintHQ
