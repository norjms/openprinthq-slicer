#ifndef slic3r_Updater_ReleaseSignature_hpp_
#define slic3r_Updater_ReleaseSignature_hpp_

// OpenPrintHQ: who made a release. Every download carries an Ed25519 signature over its exact bytes, made with a key
// that is kept away from GitHub, and the app carries the public half. Sparkle checks it on the Mac (the appcast has it);
// the Windows helper checks the same signature here, from the file "<download>.sig" beside the download on the release.
// A Beta and a Release carry a second one, "<download>.p7s", made with the project's certificate: anyone can check it with
// openssl (CODE_SIGNING.md), and the app does too.

#include <string>
#include <vector>

#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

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

constexpr int CERTIFICATE_SIGNATURE_MAX = 64 * 1024; // bytes of a .p7s; one has about 3000

// A PEM text's certificate, or null. The caller frees it.
inline X509* read_certificate(const std::string& pem)
{
    BIO*  in   = BIO_new_mem_buf(pem.data(), int(pem.size()));
    X509* cert = in != nullptr ? PEM_read_bio_X509(in, nullptr, nullptr, nullptr) : nullptr;
    BIO_free(in);
    return cert;
}

// The SHA-256 fingerprint as people compare it: "53:AF:...". Empty when there is no certificate in `pem`.
inline std::string certificate_fingerprint(const std::string& pem)
{
    X509*         cert = read_certificate(pem);
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int  size = 0;
    std::string   text;
    if (cert != nullptr && X509_digest(cert, EVP_sha256(), digest, &size) == 1)
        for (unsigned int i = 0; i < size; ++i) {
            text += i > 0 ? ":" : "";
            text += "0123456789ABCDEF"[digest[i] >> 4];
            text += "0123456789ABCDEF"[digest[i] & 15];
        }
    X509_free(cert);
    return text;
}

// True when `signature` (CMS, DER) is `certificate`'s over `content`. The certificate the signature brings along counts for
// nothing: only the one given here does. Nobody has to trust it on this computer, and its dates don't matter, because what
// says which certificate is ours is the app.
inline bool certificate_signature_valid(const std::string& content, const std::string& signature, const std::string& certificate)
{
    if (content.empty() || signature.empty())
        return false;
    X509*           cert  = read_certificate(certificate);
    STACK_OF(X509)* ours  = sk_X509_new_null();
    BIO*            der   = BIO_new_mem_buf(signature.data(), int(signature.size()));
    BIO*            bytes = BIO_new_mem_buf(content.data(), int(content.size()));
    CMS_ContentInfo* cms  = der != nullptr ? d2i_CMS_bio(der, nullptr) : nullptr;
    const bool      ok    = cert != nullptr && ours != nullptr && bytes != nullptr && cms != nullptr && sk_X509_push(ours, cert) > 0 &&
                    CMS_verify(cms, ours, nullptr, bytes, nullptr, CMS_BINARY | CMS_NOINTERN | CMS_NO_SIGNER_CERT_VERIFY) == 1;
    CMS_ContentInfo_free(cms);
    BIO_free(bytes);
    BIO_free(der);
    sk_X509_free(ours);
    X509_free(cert);
    ERR_clear_error();
    return ok;
}

// The one question the three callers have: did this project make `content`? `certificate` is empty where none is needed.
inline bool made_by_us(const std::string& content, const std::string& signature, const std::vector<std::string>& keys, const std::string& by_certificate, const std::string& certificate)
{
    bool signed_with_key = false;
    for (const std::string& key : keys)
        signed_with_key = signed_with_key || release_signature_valid(content, signature, key);
    return signed_with_key && (certificate.empty() || certificate_signature_valid(content, by_certificate, certificate));
}

} // namespace Updater
} // namespace Slic3r

#endif // slic3r_Updater_ReleaseSignature_hpp_
