# Broker credential validation

`check_broker_file` validates complete PEM documents with Mbed TLS. Its C API
also has C++ linkage guards for the factory provisioning callback.

- `is_valid_certificate()` parses every certificate in a PEM bundle. Any failed
  block, malformed content or non-whitespace outside the blocks rejects it.
- `is_valid_private_key()` parses an unencrypted PKCS#8, PKCS#1 RSA or SEC1 EC
  private key. It also checks consistency between its public and private parts;
  PEM markers and Base64 characters alone are insufficient.
- `is_valid_certificate_key_pair()` checks the first certificate's public key
  against the private key. Unsupported or unverifiable combinations are rejected.

These checks establish parseability and key consistency. They do not establish
certificate trust, hostname validity, revocation status or validity dates. Server
certificate authentication remains the TLS client's responsibility using the
configured CA; the broker authenticates the client certificate. Password-protected
private keys are unsupported because no key password is configured.

## Connection

In production, `mqtt_connection()` decrypts the three LittleFS documents, then
validates both certificate documents, the private key and their correspondence
before creating the MQTT client. Invalid material returns an error without
initializing a connection. A failed validation clears the private-key buffer.
Plain MQTT connections do not require certificates.

The factory bootstrap connection uses the same validation. Embedded binary PEM
files are copied using their linker-provided lengths into bounded, terminated
buffers, since `embed_files` does not append a NUL byte. Both builds pass explicit
PEM lengths, including the terminator, to the MQTT client.

## Factory provisioning

The broker's JSON `document` must be a nonempty string with no embedded NUL.
Certificates and keys are validated before any encrypted write or eFuse-key
initialization by the AES library. When the matching document has already arrived,
the callback decrypts it and checks the certificate/key pair before accepting the
candidate. Certificate-first and key-first delivery are supported.

Accepted documents are encrypted into a temporary file and renamed over the final
file. A receive flag is set only after successful replacement. Invalid documents,
mismatched pairs and failed writes do not replace existing credentials.

Documents must contain fewer than 4096 bytes. The complete JSON message, including
escaping and envelope fields, must also fit the MQTT payload buffer of 4096 bytes.
MQTT fragments are assembled in order and dispatched only when complete. Invalid
offsets, oversized payloads/topics and raw NUL bytes in a payload are rejected.

## Validation

```sh
python3 test/broker/run_host.py
```

The native test builds Mbed TLS from the locally installed ESP-IDF sources, uses
OpenSSL-generated temporary credentials, and executes the real validator, MQTT
initialization/event handler and factory callback. It covers RSA/EC formats,
inconsistent private keys, malformed bundles, mismatched pairs, both delivery
orders, write/rename failures, embedded NUL, payload limits and fragmentation.
It also checks the repository's bootstrap certificate/key pair without printing
the credential contents.

The test requires C/C++ compilers, CMake, OpenSSL, ArduinoJson dependencies and
the ESP-IDF Mbed TLS sources. Override `MBEDTLS_SOURCE` when needed. Address,
undefined-behavior and leak sanitizers are enabled; LeakSanitizer requires an
environment without ptrace restrictions. No network broker, board, eFuse or
production filesystem is accessed by this test.
