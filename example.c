#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define MAGIC 0xA7F09C3D

static void decode_string(char *out, const unsigned char *encoded, size_t len) {
    for (size_t i = 0; i < len; i++) {
        out[i] = (char)(encoded[i] ^ 0x5Au);
    }
    out[len] = '\0';
}

static int has_prefix(const char *license) {
    static const unsigned char prefix_enc[] = {
        0x17, 0x15, 0x0e, 0x13, 0x15, 0x14, 0x77
    };
    char prefix[sizeof(prefix_enc) + 1];
    decode_string(prefix, prefix_enc, sizeof(prefix_enc));
    return strncmp(license, prefix, sizeof(prefix_enc)) == 0;
}

static void print_message(const unsigned char *encoded, size_t len) {
    char message[32];
    if (len >= sizeof(message)) {
        return;
    }
    decode_string(message, encoded, len);
    printf("%s", message);
}

static int check_license(const char *license) {
    // Check prefix
    if (!has_prefix(license)) {
        return 0;
    }

    // Parse hex value after prefix
    const char *hex_part = license + 7;
    char *endptr;
    uint32_t value = (uint32_t)strtoul(hex_part, &endptr, 16);

    // Must have consumed exactly 8 hex chars and nothing more
    if (endptr != hex_part + 8 || *endptr != '\0') {
        return 0;
    }

    volatile uint32_t decoy_a = value ^ 0x13579BDFu;
    volatile uint32_t decoy_b = value + 0x10203040u;

    if (decoy_a == 0x2468ACE0u) {
        return 0;
    }

    if (decoy_b == 0x55667788u) {
        return 0;
    }

    // The magic check - this will be obfuscated!
    if (value != MAGIC) {
        return 0;
    }

    return 1;
}

int main(int argc, char *argv[]) {
    char license[64];

    if (argc > 1) {
        strncpy(license, argv[1], sizeof(license) - 1);
        license[sizeof(license) - 1] = '\0';
    } else {
        static const unsigned char prompt_enc[] = {
            0x16, 0x33, 0x39, 0x3f, 0x34, 0x29, 0x3f, 0x60, 0x7a
        };
        print_message(prompt_enc, sizeof(prompt_enc));
        if (fgets(license, sizeof(license), stdin) == NULL) {
            static const unsigned char error_enc[] = {
                0x1f, 0x28, 0x28, 0x35, 0x28, 0x7a, 0x28, 0x3f,
                0x3b, 0x3e, 0x33, 0x34, 0x3d, 0x7a, 0x33, 0x34,
                0x2a, 0x2f, 0x2e, 0x50
            };
            print_message(error_enc, sizeof(error_enc));
            return 1;
        }
        license[strcspn(license, "\n")] = '\0';
    }

    if (check_license(license)) {
        static const unsigned char granted_enc[] = {
            0x1b, 0x39, 0x39, 0x3f, 0x29, 0x29, 0x7a, 0x3d,
            0x28, 0x3b, 0x34, 0x2e, 0x3f, 0x3e, 0x74, 0x50
        };
        print_message(granted_enc, sizeof(granted_enc));
        return 0;
    } else {
        static const unsigned char denied_enc[] = {
            0x1b, 0x39, 0x39, 0x3f, 0x29, 0x29, 0x7a, 0x3e,
            0x3f, 0x34, 0x33, 0x3f, 0x3e, 0x74, 0x50
        };
        print_message(denied_enc, sizeof(denied_enc));
        return 1;
    }
}
