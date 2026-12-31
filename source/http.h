// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Ends the errors of a console that may be offline: what to do before it goes online.
#define HTTP_BEFORE_ONLINE \
    "\nBefore you connect: set the DNS to 90DNS or a private DNS that blocks Nintendo, and " \
    "turn off IPv6. Without this, the console may be banned.\nGuide: gitlab.com/a/90dns"

/// Takes the next bytes of a reply. False stops the download.
typedef bool (*HttpSink)(void* context, const void* bytes, size_t size);

/// Downloads a http:// or https:// URL and follows redirects, through the proxy of
/// the console's internet settings if that is on. False on any
/// failure, also when the connection ends early; error then says why.
bool httpGet(const char* url, HttpSink sink, void* context, char* error, size_t error_size);
