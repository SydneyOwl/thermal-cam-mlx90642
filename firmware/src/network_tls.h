#pragma once
#include "esp_http_client.h"
#include "esp_tls_errors.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509.h"
#include "network_memory.h"

typedef enum {
    HTTPS_OK, HTTPS_FAILED, HTTPS_NO_MEMORY, HTTPS_TIMEOUT, HTTPS_CERTIFICATE, HTTPS_DNS
} https_result_t;

// Read the transport cause before cleanup. ESP-TLS saves positive magnitudes
// for mbedTLS codes. Never report an unclassified connection error as a bad cert.
static inline https_result_t network_open(esp_http_client_handle_t client,int size,const char *op)
{
    network_memory(op,"opening");
    unsigned mark=network_dma_mark();
    esp_err_t err=esp_http_client_open(client,size);
    network_memory(op,err==ESP_OK ? "connected" : "failed");
    if (err==ESP_OK) return HTTPS_OK;
    if (err==ESP_ERR_NO_MEM || network_dma_failed(mark)) return HTTPS_NO_MEMORY;
    int code=0,flags=0;
    esp_err_t cause=esp_http_client_get_and_clear_last_tls_error(client,&code,&flags);
    if (cause==ESP_ERR_NO_MEM || code==-MBEDTLS_ERR_SSL_ALLOC_FAILED ||
        code==-MBEDTLS_ERR_X509_ALLOC_FAILED) return HTTPS_NO_MEMORY;
    // All bits set is mbedTLS's "no verification result available".
    if ((flags && flags!=-1) || code==-MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
        return HTTPS_CERTIFICATE;
    if (err==ESP_ERR_HTTP_EAGAIN || cause==ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT ||
        cause==ESP_ERR_ESP_TLS_SERVER_HANDSHAKE_TIMEOUT || code==-MBEDTLS_ERR_SSL_TIMEOUT)
        return HTTPS_TIMEOUT;
    if (cause==ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME) return HTTPS_DNS;
    return HTTPS_FAILED;
}
