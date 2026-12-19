#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RD_PROJECT "thermal-imager-esp32"
#define RD_TARGET "esp32-s3"
#define RD_APP "mlx90642_es3x28p"
enum { RD_SLOT_SIZE=0x400000, RD_MANIFEST_MAX=32*1024, RD_ENVELOPE_MAX=44*1024 };
typedef struct {
    uint32_t build, size;
    uint8_t sha256[32];
    char version[16], notes[2048];
} rd_release_t;

bool rd_version_build(const char *version,uint32_t *build);
bool rd_manifest(const char *envelope,size_t size,const uint8_t public_key[32],rd_release_t *release);
