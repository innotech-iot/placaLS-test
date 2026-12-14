#ifndef __libcheckfile_broker_file_h__
#define __libcheckfile_broker_file_h__

#include <stdbool.h>

#define CHECK_BROKER_FILE_MAX_SIZE 4096

#ifdef __cplusplus
extern "C" {
#endif

/* Validate complete, NUL-terminated PEM documents, including their contents. */
bool is_valid_certificate(const char *cert);
bool is_valid_private_key(const char *priv);
bool is_valid_certificate_key_pair(const char *cert, const char *priv);

#ifdef __cplusplus
}
#endif

#endif // __libcheckfile_broker_file_h__
