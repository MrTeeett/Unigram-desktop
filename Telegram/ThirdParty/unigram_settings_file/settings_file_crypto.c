#include "settings_file_crypto.h"

#include <sodium.h>
#include <string.h>

static const unsigned char magic[8] = {'N', 'X', 'S', 'E', 'T', '0', '0', '1'};

static uint32_t read32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
        | ((uint32_t)p[2] << 8) | p[3];
}

static void write32(unsigned char *p, uint32_t n) {
    p[0] = (unsigned char)(n >> 24);
    p[1] = (unsigned char)(n >> 16);
    p[2] = (unsigned char)(n >> 8);
    p[3] = (unsigned char)n;
}

static int valid_password(const unsigned char *password, size_t size) {
    return password != NULL && size > 0 && size <= UNIGRAM_SETTINGS_FILE_MAX_PASSWORD_BYTES;
}

int unigram_settings_file_payload_size(const unsigned char *file, size_t file_size,
                                  size_t *payload_size) {
    uint32_t length, ops, memory;
    if (payload_size == NULL) return UNIGRAM_SETTINGS_FILE_INVALID;
    *payload_size = 0;
    if (file == NULL || file_size < 160 || file_size > UNIGRAM_SETTINGS_FILE_MAX_BYTES
        || memcmp(file, magic, 8) != 0
        || file[8] != 0 || file[9] != 1
        || file[10] != 0 || file[11] != 1
        || file[12] != 0 || file[13] != 1
        || file[14] != 0 || file[15] != 1
        || read32(file + 28) != 0) return UNIGRAM_SETTINGS_FILE_INVALID;
    ops = read32(file + 16);
    memory = read32(file + 20);
    length = read32(file + 24);
    if (ops < 2 || ops > 4 || memory < 65536 || memory > 262144
        || memory % 1024 != 0 || length == 0
        || length > UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES
        || file_size != UNIGRAM_SETTINGS_FILE_HEADER_BYTES + (size_t)length + 16) {
        return UNIGRAM_SETTINGS_FILE_INVALID;
    }
    *payload_size = length;
    return UNIGRAM_SETTINGS_FILE_OK;
}

void unigram_settings_file_wipe(void *bytes, size_t size) {
    if (bytes != NULL) sodium_memzero(bytes, size);
}

int unigram_settings_file_seal(const unsigned char *payload, size_t payload_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *file, size_t file_capacity) {
    unsigned char wrapping_key[32] = {0}, data_key[32] = {0};
    int result = UNIGRAM_SETTINGS_FILE_CRYPTO_UNAVAILABLE;
    if (payload == NULL || payload_size == 0
        || payload_size > UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES
        || !valid_password(password, password_size) || file == NULL
        || file_capacity < UNIGRAM_SETTINGS_FILE_HEADER_BYTES + payload_size + 16) {
        return UNIGRAM_SETTINGS_FILE_INVALID;
    }
    if (sodium_init() < 0 || strcmp(sodium_version_string(), "1.0.22") != 0) {
        return UNIGRAM_SETTINGS_FILE_CRYPTO_UNAVAILABLE;
    }
    memset(file, 0, UNIGRAM_SETTINGS_FILE_HEADER_BYTES);
    memcpy(file, magic, 8);
    file[9] = file[11] = file[13] = file[15] = 1;
    write32(file + 16, 2);
    write32(file + 20, 65536);
    write32(file + 24, (uint32_t)payload_size);
    randombytes_buf(file + 32, 64);
    randombytes_buf(data_key, sizeof data_key);
    if (crypto_pwhash(wrapping_key, sizeof wrapping_key, (const char *)password,
                      password_size, file + 32, 2, 64U * 1024U * 1024U,
                      crypto_pwhash_ALG_ARGON2ID13) != 0) goto done;
    if (crypto_aead_xchacha20poly1305_ietf_encrypt(file + 96, NULL, data_key,
            sizeof data_key, file, 96, NULL, file + 48, wrapping_key) != 0) goto done;
    if (crypto_aead_xchacha20poly1305_ietf_encrypt(file + 144, NULL, payload,
            payload_size, file, 144, NULL, file + 72, data_key) != 0) goto done;
    result = UNIGRAM_SETTINGS_FILE_OK;
done:
    sodium_memzero(wrapping_key, sizeof wrapping_key);
    sodium_memzero(data_key, sizeof data_key);
    if (result != UNIGRAM_SETTINGS_FILE_OK) sodium_memzero(file, 160 + payload_size);
    return result;
}

int unigram_settings_file_open(const unsigned char *file, size_t file_size,
                          const unsigned char *password, size_t password_size,
                          unsigned char *payload, size_t payload_capacity) {
    unsigned char wrapping_key[32] = {0}, data_key[32] = {0};
    size_t length = 0;
    int result = unigram_settings_file_payload_size(file, file_size, &length);
    if (result != UNIGRAM_SETTINGS_FILE_OK || !valid_password(password, password_size)
        || payload == NULL || payload_capacity < length) return UNIGRAM_SETTINGS_FILE_INVALID;
    if (sodium_init() < 0 || strcmp(sodium_version_string(), "1.0.22") != 0) {
        return UNIGRAM_SETTINGS_FILE_CRYPTO_UNAVAILABLE;
    }
    result = UNIGRAM_SETTINGS_FILE_CRYPTO_UNAVAILABLE;
    if (crypto_pwhash(wrapping_key, sizeof wrapping_key, (const char *)password,
            password_size, file + 32, read32(file + 16),
            (size_t)read32(file + 20) * 1024,
            crypto_pwhash_ALG_ARGON2ID13) != 0) goto done;
    result = UNIGRAM_SETTINGS_FILE_AUTHENTICATION_FAILED;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(data_key, NULL, NULL,
            file + 96, 48, file, 96, file + 48, wrapping_key) != 0) goto done;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(payload, NULL, NULL,
            file + 144, length + 16, file, 144, file + 72, data_key) != 0) goto done;
    result = UNIGRAM_SETTINGS_FILE_OK;
done:
    sodium_memzero(wrapping_key, sizeof wrapping_key);
    sodium_memzero(data_key, sizeof data_key);
    if (result != UNIGRAM_SETTINGS_FILE_OK) sodium_memzero(payload, length);
    return result;
}
