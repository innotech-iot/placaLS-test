#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aes128.h"
#include "esp_efuse.h"
#include "esp_random.h"
#include "mbedtls/gcm.h"
#include "mbedtls/platform_util.h"

#define __aes128_priv_lib__ static inline
#define AES128_NONCE_SZ 12
#define AES128_TAG_SZ 16

/* USER_DATA (BLK3) is reserved for this library, including its RS coding unit. */
static const uint8_t file_magic[4] = { 'A', 'G', 'C', 1 };

__aes128_priv_lib__ bool key_empty_(const uint8_t *key, size_t len){
    for(size_t i = 0; i < len; i++){
        if(key[i]){
            return false;
        }
    }

    return true;
}

__aes128_priv_lib__ esp_err_t read_key_(uint8_t *key){
    esp_err_t err = esp_efuse_read_block(EFUSE_BLK3, key, 0, AES128_KEY_SZ * 8);

    if(err){
        return err;
    }

    return key_empty_(key, AES128_KEY_SZ) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t aes128_key_init(void){
    uint8_t block[32] = { 0 };
    uint8_t key[AES128_KEY_SZ] = { 0 };
    esp_err_t err = esp_efuse_read_block(EFUSE_BLK3, block, 0, sizeof(block) * 8);

    if(err){
        return err;
    }

    if(!key_empty_(block, AES128_KEY_SZ)){
        mbedtls_platform_zeroize(block, sizeof(block));
        return ESP_OK;
    }

    if(!key_empty_(block, sizeof(block))){
        return ESP_ERR_INVALID_STATE;
    }

    do {
        esp_fill_random(key, sizeof(key));
    } while(key_empty_(key, sizeof(key)));

    err = esp_efuse_write_block(EFUSE_BLK3, key, 0, sizeof(key) * 8);

    if(!err){
        err = read_key_(block);

        if(!err && memcmp(block, key, sizeof(key))){
            err = ESP_ERR_INVALID_STATE;
        }
    }

    mbedtls_platform_zeroize(key, sizeof(key));
    mbedtls_platform_zeroize(block, sizeof(block));
    return err;
}

esp_err_t aes128_save_file(const char *path, const char *data, size_t len){
    if(!path || !data || !len || len >= AES128_DOCUMENT_SZ){
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = aes128_key_init();

    if(err){
        return err;
    }

    uint8_t key[AES128_KEY_SZ] = { 0 };
    err = read_key_(key);
    uint8_t *buf = malloc(len + AES128_FILE_OVERHEAD);

    if(err || !buf){
        mbedtls_platform_zeroize(key, sizeof(key));
        free(buf);
        return err ? err : ESP_ERR_NO_MEM;
    }

    memcpy(buf, file_magic, sizeof(file_magic));
    esp_fill_random(buf + 4, AES128_NONCE_SZ);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    int ret = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 128);

    if(!ret){
        ret = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, len,
            buf + 4, AES128_NONCE_SZ, buf, 4, (const uint8_t*)data,
            buf + AES128_FILE_OVERHEAD, AES128_TAG_SZ, buf + 16);
    }

    mbedtls_gcm_free(&ctx);
    mbedtls_platform_zeroize(key, sizeof(key));
    err = ESP_FAIL;

    if(!ret){
        FILE *file = fopen(path, "wb");

        if(file){
            size_t written = fwrite(buf, 1, len + AES128_FILE_OVERHEAD, file);
            int closed = fclose(file);
            err = written == len + AES128_FILE_OVERHEAD && !closed ? ESP_OK : ESP_FAIL;
        }
    }

    free(buf);
    return err;
}

esp_err_t aes128_load_file(const char *path, char *data, size_t data_sz){
    if(!path || !data || data_sz < 2){
        return ESP_ERR_INVALID_ARG;
    }

    data[0] = '\0';
    FILE *file = fopen(path, "rb");

    if(!file){
        return ESP_ERR_NOT_FOUND;
    }

    uint8_t *buf = malloc(AES128_DOCUMENT_SZ + AES128_FILE_OVERHEAD);

    if(!buf){
        fclose(file);
        return ESP_ERR_NO_MEM;
    }

    size_t len = fread(buf, 1, AES128_DOCUMENT_SZ + AES128_FILE_OVERHEAD, file);
    bool failed = ferror(file) || !feof(file);
    fclose(file);
    esp_err_t err = ESP_ERR_INVALID_SIZE;

    if(failed || len <= AES128_FILE_OVERHEAD || len - AES128_FILE_OVERHEAD >= data_sz){
        free(buf);
        return err;
    }

    if(memcmp(buf, file_magic, sizeof(file_magic))){
        free(buf);
        return ESP_ERR_INVALID_RESPONSE;
    }

    uint8_t key[AES128_KEY_SZ] = { 0 };
    err = read_key_(key);

    if(!err){
        mbedtls_gcm_context ctx;
        mbedtls_gcm_init(&ctx);
        int ret = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key, 128);

        if(!ret){
            ret = mbedtls_gcm_auth_decrypt(&ctx, len - AES128_FILE_OVERHEAD,
                buf + 4, AES128_NONCE_SZ, buf, 4, buf + 16, AES128_TAG_SZ,
                buf + AES128_FILE_OVERHEAD, (uint8_t*)data);
        }

        mbedtls_gcm_free(&ctx);
        err = ret ? ESP_FAIL : ESP_OK;
    }

    if(err){
        mbedtls_platform_zeroize(data, data_sz);
    }

    else {
        data[len - AES128_FILE_OVERHEAD] = '\0';
    }

    mbedtls_platform_zeroize(key, sizeof(key));
    free(buf);
    return err;
}
