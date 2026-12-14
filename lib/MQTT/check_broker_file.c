#include <stdio.h>
#include <string.h>

#include "check_broker_file.h"
#include "esp_random.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
#include "mbedtls/error.h"

#define __check_broker_priv_lib__ static inline

__check_broker_priv_lib__ size_t document_length_(const char *data){
    if(!data){
        return 0;
    }

    for(size_t i = 0; i < CHECK_BROKER_FILE_MAX_SIZE; i++){
        if(!data[i]){
            return i;
        }
    }

    return 0;
}

__check_broker_priv_lib__ const char *skip_space_(const char *data){
    while(*data == ' ' || *data == '\t' || *data == '\r' || *data == '\n'){
        data++;
    }

    return data;
}

/* Mbed TLS may skip text outside PEM blocks; require the whole document. */
__check_broker_priv_lib__ bool pem_envelope_(const char *data, const char *begin, const char *end, bool chain){
    if(!document_length_(data)){
        return false;
    }

    const char *cursor = skip_space_(data);
    size_t begin_len = strlen(begin);

    do {
        if(strncmp(cursor, begin, begin_len)){
            return false;
        }

        cursor += begin_len;

        if(*cursor != '\r' && *cursor != '\n'){
            return false;
        }

        const char *last = strstr(cursor, end);

        if(!last){
            return false;
        }

        cursor = skip_space_(last + strlen(end));

        if(*cursor && !chain){
            return false;
        }
    } while(*cursor);

    return true;
}

__check_broker_priv_lib__ bool certificate_envelope_(const char *cert){
    return pem_envelope_(cert, "-----BEGIN CERTIFICATE-----", "-----END CERTIFICATE-----", true);
}

__check_broker_priv_lib__ bool private_key_envelope_(const char *priv){
    return pem_envelope_(priv, "-----BEGIN PRIVATE KEY-----", "-----END PRIVATE KEY-----", false) ||
           pem_envelope_(priv, "-----BEGIN RSA PRIVATE KEY-----", "-----END RSA PRIVATE KEY-----", false) ||
           pem_envelope_(priv, "-----BEGIN EC PRIVATE KEY-----", "-----END EC PRIVATE KEY-----", false);
}

__check_broker_priv_lib__ int random_bytes_(void *context, unsigned char *data, size_t size){
    (void)context;
    esp_fill_random(data, size);
    return 0;
}

__check_broker_priv_lib__ void log_error_(const char *kind, int ret){
    char error[128] = { 0 };
    mbedtls_strerror(ret, error, sizeof(error));
    printf("[BROKER]> %s rejected (%d): %s\n", kind, ret, error);
}

bool is_valid_certificate(const char *cert){
    if(!certificate_envelope_(cert)){
        return false;
    }

    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);
    int ret = mbedtls_x509_crt_parse(&crt, (const unsigned char*)cert, strlen(cert) + 1);

    if(ret){
        log_error_("Certificate", ret);
    }

    mbedtls_x509_crt_free(&crt);
    return ret == 0;
}

bool is_valid_private_key(const char *priv){
    if(!private_key_envelope_(priv)){
        return false;
    }

    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int ret = mbedtls_pk_parse_key(&key, (const unsigned char*)priv, strlen(priv) + 1, NULL, 0, random_bytes_, NULL);

    if(!ret){
        ret = mbedtls_pk_check_pair(&key, &key, random_bytes_, NULL);
    }

    if(ret){
        log_error_("Private key", ret);
    }

    mbedtls_pk_free(&key);
    return ret == 0;
}

bool is_valid_certificate_key_pair(const char *cert, const char *priv){
    if(!certificate_envelope_(cert) || !private_key_envelope_(priv)){
        return false;
    }

    mbedtls_x509_crt crt;
    mbedtls_pk_context key;
    mbedtls_x509_crt_init(&crt);
    mbedtls_pk_init(&key);
    int ret = mbedtls_x509_crt_parse(&crt, (const unsigned char*)cert, strlen(cert) + 1);

    if(!ret){
        ret = mbedtls_pk_parse_key(&key, (const unsigned char*)priv, strlen(priv) + 1, NULL, 0, random_bytes_, NULL);
    }

    if(!ret){
        ret = mbedtls_pk_check_pair(&crt.pk, &key, random_bytes_, NULL);
    }

    if(ret){
        log_error_("Certificate/key pair", ret);
    }

    mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&crt);
    return ret == 0;
}
