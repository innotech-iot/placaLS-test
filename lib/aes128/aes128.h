#ifndef __libaes128_aes128_h__
#define __libaes128_aes128_h__

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define AES128_KEY_SZ 16
#define AES128_FILE_OVERHEAD 32
#define AES128_DOCUMENT_SZ 4096

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t aes128_key_init(void);
esp_err_t aes128_save_file(const char *path, const char *data, size_t len);
esp_err_t aes128_load_file(const char *path, char *data, size_t data_sz);

#ifdef __cplusplus
}
#endif

#endif
