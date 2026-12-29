// SPDX-License-Identifier: GPL-2.0-only
// What the host test has instead of libnx.
#pragma once
#include <stdbool.h>
#include <stdlib.h>
#include <openssl/sha.h>

typedef SHA256_CTX Sha256Context;
#define sha256ContextCreate SHA256_Init
#define sha256ContextUpdate SHA256_Update
#define sha256ContextGetHash(context, hash) SHA256_Final(hash, context)

static inline bool hostIsOnline(void) { return !getenv("OFFLINE"); }
