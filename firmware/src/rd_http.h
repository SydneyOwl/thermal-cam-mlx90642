#pragma once
#include "rd_manifest.h"
#include "rd_config.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "network_tls.h"

#define RD_ORIGIN RD_BASE_URL "/api/v1/projects/" RD_PROJECT

bool rd_time_ready(void);

// Keep the HTTP receive buffer small even for a multi-MiB artifact. The HTTP
// client can fill a larger caller-supplied block over multiple TLS reads.
enum { RD_HTTP_RX=2048 };

static inline esp_http_client_handle_t rd_client(esp_http_client_config_t *cfg)
{
    cfg->buffer_size=RD_HTTP_RX;
    cfg->crt_bundle_attach=esp_crt_bundle_attach;
    cfg->disable_auto_redirect=true;
    cfg->timeout_ms=4500;
    esp_http_client_handle_t http=esp_http_client_init(cfg);
    if (http && esp_http_client_set_header(http,"Authorization",RD_BEARER)!=ESP_OK) {
        esp_http_client_cleanup(http);
        return NULL;
    }
    return http;
}
