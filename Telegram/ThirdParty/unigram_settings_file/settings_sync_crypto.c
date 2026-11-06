#include "settings_sync_crypto.h"
#include <sodium.h>
#include <string.h>

static int ready(void) {
    return sodium_init() >= 0 && strcmp(sodium_version_string(), "1.0.22") == 0;
}

int unigram_sync_random(unsigned char *bytes, size_t size) {
    if (!bytes || !size || size > UNIGRAM_SYNC_MAX_BYTES || !ready()) return -1;
    randombytes_buf(bytes, size);
    return 0;
}

int unigram_sync_public(const unsigned char *seed, unsigned char *public_key) {
    unsigned char secret[64];
    int result;
    if (!seed || !public_key || !ready()) return -1;
    result = crypto_sign_seed_keypair(public_key, secret, seed);
    sodium_memzero(secret, sizeof secret);
    return result;
}

int unigram_sync_sign(const unsigned char *seed, const unsigned char *message, size_t size,
                 unsigned char *signature) {
    unsigned char secret[64], public_key[32];
    int result;
    if (!seed || !message || !signature || size > UNIGRAM_SYNC_MAX_BYTES || !ready()) return -1;
    result = crypto_sign_seed_keypair(public_key, secret, seed);
    if (result == 0) result = crypto_sign_detached(signature, NULL, message, size, secret);
    sodium_memzero(secret, sizeof secret);
    return result;
}

int unigram_sync_verify(const unsigned char *public_key, const unsigned char *message,
                   size_t size, const unsigned char *signature) {
    if (!public_key || !message || !signature || size > UNIGRAM_SYNC_MAX_BYTES || !ready()) return -1;
    return crypto_sign_verify_detached(signature, message, size, public_key);
}

int unigram_sync_hash(const unsigned char *bytes, size_t size, unsigned char *digest) {
    if (!bytes || !digest || size > UNIGRAM_SYNC_MAX_BYTES || !ready()) return -1;
    return crypto_hash_sha256(digest, bytes, size);
}

static int key(const unsigned char *root, unsigned int context, unsigned char *out) {
    if (!root || context < 1 || context > 3 || !ready()) return -1;
    return crypto_kdf_derive_from_key(out, 32, context, "NXSyncV1", root);
}

int unigram_sync_seal(const unsigned char *root, unsigned int context,
                 const unsigned char *aad, size_t aad_size,
                 const unsigned char *payload, size_t size, unsigned char *box) {
    unsigned char derived[32];
    int result;
    if (!payload || !box || !size || size > (context == 3 ? UNIGRAM_SYNC_LOCAL_MAX_BYTES : UNIGRAM_SYNC_MAX_BYTES) - UNIGRAM_SYNC_BOX_OVERHEAD
        || !aad || aad_size > 65536 || key(root, context, derived)) return -1;
    randombytes_buf(box, 24);
    result = crypto_aead_xchacha20poly1305_ietf_encrypt(box + 24, NULL, payload,
                 size, aad, aad_size, NULL, box, derived);
    sodium_memzero(derived, sizeof derived);
    return result;
}

int unigram_sync_open(const unsigned char *root, unsigned int context,
                 const unsigned char *aad, size_t aad_size,
                 const unsigned char *box, size_t size, unsigned char *payload) {
    unsigned char derived[32];
    int result;
    if (!box || !payload || size <= UNIGRAM_SYNC_BOX_OVERHEAD || size > (context == 3 ? UNIGRAM_SYNC_LOCAL_MAX_BYTES : UNIGRAM_SYNC_MAX_BYTES)
        || !aad || aad_size > 65536 || key(root, context, derived)) return -1;
    result = crypto_aead_xchacha20poly1305_ietf_decrypt(payload, NULL, NULL,
                 box + 24, size - 24, aad, aad_size, box, derived);
    sodium_memzero(derived, sizeof derived);
    if (result) sodium_memzero(payload, size - UNIGRAM_SYNC_BOX_OVERHEAD);
    return result;
}
