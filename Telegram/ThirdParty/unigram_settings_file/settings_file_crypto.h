#ifndef UNIGRAM_SETTINGS_FILE_CRYPTO_H
#define UNIGRAM_SETTINGS_FILE_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UNIGRAM_SETTINGS_FILE_HEADER_BYTES 144U
#define UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES 2097152U
#define UNIGRAM_SETTINGS_FILE_MAX_BYTES (UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES + 160U)
#define UNIGRAM_SETTINGS_FILE_MAX_PASSWORD_BYTES 1024U

enum unigram_settings_file_result {
    UNIGRAM_SETTINGS_FILE_OK = 0,
    UNIGRAM_SETTINGS_FILE_INVALID = 1,
    UNIGRAM_SETTINGS_FILE_AUTHENTICATION_FAILED = 2,
    UNIGRAM_SETTINGS_FILE_CRYPTO_UNAVAILABLE = 3
};

int unigram_settings_file_payload_size(const unsigned char *file, size_t file_size,
                                  size_t *payload_size);
int unigram_settings_file_seal(const unsigned char *payload, size_t payload_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *file, size_t file_capacity);
int unigram_settings_file_open(const unsigned char *file, size_t file_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *payload, size_t payload_capacity);
void unigram_settings_file_wipe(void *bytes, size_t size);

#ifdef __cplusplus
}
#endif
#endif
