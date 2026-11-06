#ifndef UNIGRAM_SETTINGS_SYNC_CRYPTO_H
#define UNIGRAM_SETTINGS_SYNC_CRYPTO_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UNIGRAM_SYNC_MAX_BYTES 1048576U
#define UNIGRAM_SYNC_BOX_OVERHEAD 40U
#define UNIGRAM_SYNC_LOCAL_MAX_BYTES 8388608U
int unigram_sync_random(unsigned char *bytes, size_t size);
int unigram_sync_public(const unsigned char *seed, unsigned char *public_key);
int unigram_sync_sign(const unsigned char *seed, const unsigned char *message, size_t size,
                 unsigned char *signature);
int unigram_sync_verify(const unsigned char *public_key, const unsigned char *message,
                   size_t size, const unsigned char *signature);
int unigram_sync_hash(const unsigned char *bytes, size_t size, unsigned char *digest);
/* Context 1: settings envelopes, 2: invitation boxes, 3: local checkpoints.
   These derive different subkeys from independent 256-bit roots. */
int unigram_sync_seal(const unsigned char *root, unsigned int context,
                 const unsigned char *aad, size_t aad_size,
                 const unsigned char *payload, size_t size, unsigned char *box);
int unigram_sync_open(const unsigned char *root, unsigned int context,
                 const unsigned char *aad, size_t aad_size,
                 const unsigned char *box, size_t size, unsigned char *payload);

#ifdef __cplusplus
}
#endif
#endif
