/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/shadow/content/fetchers/curl.h - stands in for NetSurf's curl fetcher header, which
 * content/fetch.c always includes: Aurora68 Browser has no libcurl; its http and https fetcher (http.c) is
 * registered under the curl fetcher's name, so NetSurf's core needs no change.
 */
#ifndef NETSURF_CONTENT_FETCHERS_FETCH_CURL_H
#define NETSURF_CONTENT_FETCHERS_FETCH_CURL_H
#include "utils/errors.h"
nserror fetch_curl_register(void);
#endif
