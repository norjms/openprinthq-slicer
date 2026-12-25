#ifndef slic3r_Updater_ReleaseSignature_hpp_
#define slic3r_Updater_ReleaseSignature_hpp_

// OpenPrintHQ: who made a release. Every download carries an Ed25519 signature over its exact bytes, made with a key
// that is kept away from GitHub, and the app carries the public half. Sparkle checks it on the Mac (the appcast has it);
// the Windows helper checks the same signature here, from the file "<download>.sig" beside the download on the release.

#include <string>
#include <vector>

#include <openssl/evp.h>

namespace Slic3r {
namespace Updater {

// The bytes a base64 text of exactly `size` bytes stands for. Empty for anything else.
inline std::vector<unsigned char> decode_base64(std::string text, size_t size)
{
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
        text.pop_back();
    if (text.size() != (size + 2) / 3 * 4)
        return {};
    std::vector<unsigned char> bytes(text.size() / 4 * 3);
    if (EVP_DecodeBlock(bytes.data(), reinterpret_cast<const unsigned char*>(text.data()), int(text.size())) != int(bytes.size()))
        return {};
    bytes.resize(size);
    return bytes;
}

// True when `signature` (base64) is the key's signature over `content`.
inline bool release_signature_valid(const std::string& content, const std::string& signature, const std::string& public_key)
{
    const std::vector<unsigned char> key = decode_base64(public_key, 32);
    const std::vector<unsigned char> sig = decode_base64(signature, 64);
    if (key.empty() || sig.empty())
        return false;
    EVP_PKEY*   pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, key.data(), key.size());
    EVP_MD_CTX* ctx  = EVP_MD_CTX_new();
    const bool  ok   = pkey != nullptr && ctx != nullptr && EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, pkey) == 1 &&
                    EVP_DigestVerify(ctx, sig.data(), sig.size(), reinterpret_cast<const unsigned char*>(content.data()), content.size()) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    return ok;
}

} // namespace Updater
} // namespace Slic3r

#endif // slic3r_Updater_ReleaseSignature_hpp_
