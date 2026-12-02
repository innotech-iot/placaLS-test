#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "mbedtls/x509_crt.h"
#include "mbedtls/error.h"

#define __vbase64char__(c) ( \
    ((c) >= '0' && (c) <= '9') || \
    ((c) >= 'A' && (c) <= 'Z') || \
    ((c) >= 'a' && (c) <= 'z') || \
    ((c) == '+' || (c) == '-') || \
    ((c) == '/' || (c) == '_') || \
    ((c) == '=') \
)

bool is_valid_certificate(const char *cert){
    if(cert == NULL){
        printf("CERTIFICATE is invalid: NULL\n");
        return false;
    }

    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);

    int ret = mbedtls_x509_crt_parse(
        &crt,
        (const unsigned char *)cert,
        strlen(cert) + 1
    );

    if(ret != 0){
        char err_buf[100];

        mbedtls_strerror(
            ret,
            err_buf,
            sizeof(err_buf)
        );

        printf(
            "CERTIFICATE is invalid: -0x%04X: %s\n",
            -ret,
            err_buf
        );

        mbedtls_x509_crt_free(&crt);
        return false;
    }

    printf("CERTIFICATE is valid\n");
    mbedtls_x509_crt_free(&crt);

    return true;
}

bool is_valid_private_key(const char *priv){
    static const char *BEGIN = "-----BEGIN RSA PRIVATE KEY-----";
    static const char *END   = "-----END RSA PRIVATE KEY-----";

    if(priv == NULL){
        printf("PRIVATE KEY is invalid: NULL\n");
        return false;
    }

    const char *begin = strstr(priv, BEGIN);
    const char *end   = strstr(priv, END);

    if(begin == NULL || end == NULL){
        printf("PRIVATE KEY is invalid: format\n");
        return false;
    }

    begin += strlen(BEGIN);

    if(end <= begin){
        printf("PRIVATE KEY is invalid: format\n");
        return false;
    }

    for(const char *p = begin; p < end; p++){
        char ch = *p;

        if(ch == '\r' || ch == '\n'){
            continue;
        }

        if(!__vbase64char__(ch)){
            printf("PRIVATE KEY is invalid: format\n");
            return false;
        }
    }

    return true;
}
