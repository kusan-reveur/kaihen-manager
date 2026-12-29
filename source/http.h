// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Takes the next bytes of a reply. False stops the download.
typedef bool (*HttpSink)(void* context, const void* bytes, size_t size);

/// Downloads a http:// or https:// URL and follows redirects. False on any
/// failure, also when the connection ends early; error then says why.
bool httpGet(const char* url, HttpSink sink, void* context, char* error, size_t error_size);

typedef enum {
    HttpReach_No,
    HttpReach_Unproven, ///< It answers, but its certificate is not the host's.
    HttpReach_Yes,
} HttpReach;

/// Whether the server of a http:// or https:// URL answers. It gets no request.
/// Gives up sooner than a download.
HttpReach httpReach(const char* url);
