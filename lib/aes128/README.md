# AES-128

`aes128_save_file()` initializes a random 16-byte key in eFuse and writes an
authenticated AES-128-GCM document. Call it with Wi-Fi active so the ESP hardware
random generator has its RF entropy source, as in the MQTT provisioning callback.
`aes128_load_file()` only reads the existing key; it never burns eFuse.

The library reserves USER_DATA / EFUSE_BLK3 on ESP32-S3. The key occupies bits
0–127. An existing nonzero key is reused. Before the first burn, the entire
256-bit block must be zero: RS-coded blocks cannot be programmed incrementally.
Do not share this block with custom MAC addresses or other application data.
Writing eFuse is permanent. This key remains software-readable, as required for
decryption; the library does not enable read protection.

File format: 4-byte version marker (`41 47 43 01`), 12-byte random nonce,
16-byte authentication tag, then ciphertext. The marker is authenticated too.
Plaintext documents must contain 1–4095 bytes; the output buffer must also have
space for the terminating zero. A failed authentication clears the output.

Factory firmware uses embedded bootstrap TLS credentials and encrypts the CA,
device certificate and private key received from the broker. Production firmware
loads and decrypts those files from `/lfs/broker/`. Existing plaintext PEM files
must be provisioned again. No plaintext fallback is accepted.
