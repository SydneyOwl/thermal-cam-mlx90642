#pragma once
#include "ui.h"

#define MEDIA_ROOT "/sd"
#define CAMERA_ROOT MEDIA_ROOT "/thermal-cam"
#define PHOTO_DIR CAMERA_ROOT "/photos"
#define VIDEO_DIR CAMERA_ROOT "/videos"
#define CAMERA_EXPORTS CAMERA_ROOT "/exports"

void media_init(app_t *a);
void media_poll(app_t *a,const thermal_t *visible);
const thermal_t *media_frame(void);
void media_capture(const thermal_t *f,uint32_t ms,int hz,int address);
// The result path is valid for the duration of the call.
void media_observe_exports(void (*observer)(const char *path));
