#pragma once
#include "ui.h"
#include <stdio.h>

enum { MOVIE_SEGMENT_MS=600000 };

// Binary layout, little endian on ESP32-S3. All fields use fixed widths.
typedef struct {
    char magic[4];
    uint16_t version, cols, rows, units_per_c, bytes, kind;
    uint32_t reserved, crc;
} media_header_t;
typedef struct {
    uint32_t ms;
    prefs_t prefs;
    int16_t spot, corner, low, high;
    uint8_t hz, address, frozen, full;
    uint16_t raw[PIXELS];
    uint8_t valid[PIXELS/8];
    uint32_t crc;
} sample_t;

uint32_t checksum(uint32_t previous,const void *data,size_t bytes);
// The catalog is sorted by file number in ascending order.
void archive_list(album_t *album,const entry_t *entries,size_t count);
bool write_header(FILE *file,bool video);
bool check_header(FILE *file,bool video);
bool read_photo(FILE *file,sample_t *sample,thermal_t *frame);
bool photo_recover(const char *staged_data,const char *staged_image,const char *data,const char *image,
                   sample_t *sample,thermal_t *frame);
void sample_encode(sample_t *p,const app_t *a,const thermal_t *f,uint32_t ms);
bool sample_decode(const sample_t *p,thermal_t *f);
bool write_bmp(FILE *file,const uint16_t *pixels);
// Pass NULL to validate the complete BMP without retaining its pixels.
bool read_bmp(FILE *file,uint16_t *pixels);
bool write_csv(FILE *file,const sample_t *s);
bool write_comparison_csv(FILE *file,const point_comparison_t *comparison);
bool write_trend_csv(FILE *file,const trend_t *trend,trend_source_t source);
bool movie_read(FILE *fp,unsigned index,sample_t *s);
bool movie_find(FILE *fp,unsigned count,unsigned *index,bool reverse,sample_t *sample);
unsigned movie_count(FILE *fp,sample_t *last);
bool movie_seek(FILE *fp,unsigned count,uint32_t ms,unsigned *index,sample_t *s);
