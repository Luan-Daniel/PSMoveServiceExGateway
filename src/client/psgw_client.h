#ifndef PSGW_CLIENT_H
#define PSGW_CLIENT_H

#include <uv.h>

typedef struct {
    const char *listen;     /* local address that impersonates PSMS, default "127.0.0.1:9512" */
    const char *gateway;    /* gateway address, e.g. "192.168.0.10:9513" (required) */
    const char *token;      /* shared secret expected by the gateway, may be NULL */
    const char *group;      /* device group requested from the gateway, may be NULL */
} psgw_client_config;

typedef struct psgw_client psgw_client;

int psgw_client_create(uv_loop_t *loop, const psgw_client_config *cfg, psgw_client **out);
int psgw_client_port(const psgw_client *c);
unsigned psgw_client_session_count(const psgw_client *c);
void psgw_client_destroy(psgw_client *c);

#endif
