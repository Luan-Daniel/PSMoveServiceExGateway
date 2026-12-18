#ifndef PSGW_GATEWAY_H
#define PSGW_GATEWAY_H

#include <uv.h>

typedef struct {
    const char *listen;          /* link address, default "0.0.0.0:9513" */
    const char *psms;            /* PSMoveServiceEx address, default "127.0.0.1:9512" */
    const char *token;           /* shared secret; NULL or "" disables authentication */
    unsigned max_sessions;       /* 0 = default (64) */
    unsigned hello_timeout_ms;   /* 0 = default (5000) */
} psgw_gateway_config;

typedef struct psgw_gateway psgw_gateway;

/* Starts listening on loop. Returns 0 or a libuv error code. */
int psgw_gateway_create(uv_loop_t *loop, const psgw_gateway_config *cfg, psgw_gateway **out);

/* Port actually bound for the link (useful when cfg->listen asks for port 0). */
int psgw_gateway_port(const psgw_gateway *gw);

unsigned psgw_gateway_session_count(const psgw_gateway *gw);

/* Closes every handle. Memory is released once the loop has run the close callbacks. */
void psgw_gateway_destroy(psgw_gateway *gw);

#endif
