#ifndef NX_SETTINGS_FILE_CRYPTO_H
#define NX_SETTINGS_FILE_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NX_SETTINGS_FILE_HEADER_BYTES 144U
#define NX_SETTINGS_FILE_MAX_PAYLOAD_BYTES 2097152U
#define NX_SETTINGS_FILE_MAX_BYTES (NX_SETTINGS_FILE_MAX_PAYLOAD_BYTES + 160U)
#define NX_SETTINGS_FILE_MAX_PASSWORD_BYTES 1024U

enum nx_settings_file_result {
    NX_SETTINGS_FILE_OK = 0,
    NX_SETTINGS_FILE_INVALID = 1,
    NX_SETTINGS_FILE_AUTHENTICATION_FAILED = 2,
    NX_SETTINGS_FILE_CRYPTO_UNAVAILABLE = 3
};

int nx_settings_file_payload_size(const unsigned char *file, size_t file_size,
                                  size_t *payload_size);
int nx_settings_file_seal(const unsigned char *payload, size_t payload_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *file, size_t file_capacity);
int nx_settings_file_open(const unsigned char *file, size_t file_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *payload, size_t payload_capacity);
void nx_settings_file_wipe(void *bytes, size_t size);

#ifdef __cplusplus
}
#endif
#endif
