#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "card_share.h"

// IPv4 addresses in network byte order. One worker serializes all FAT access.
typedef struct {
    const char *root;
    uint32_t ip,mask;
    uint16_t port;
    share_view_t view;
    unsigned (*clock_ms)(void);
    bool (*running)(void);
    bool (*confirm)(const share_view_t *);
    void (*publish)(const share_view_t *);
} ftp_host_t;

typedef enum { FTP_FAILED, FTP_CLOSED, FTP_TIMEOUT, FTP_LOCKED, FTP_DENIED } ftp_result_t;
ftp_result_t ftp_serve(ftp_host_t *host);
