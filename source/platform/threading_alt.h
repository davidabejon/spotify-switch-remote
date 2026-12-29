/* mbedTLS's mutex on the console (MBEDTLS_THREADING_ALT): a libnx mutex,
 * whose unlocked value is 0. tls.c installs the functions. */
#ifndef THREADING_ALT_H
#define THREADING_ALT_H

#include <stdint.h>

typedef struct {
	uint32_t lock;
} mbedtls_threading_mutex_t;

#endif
