// app_secrets.h - pulls in your secrets.h, with a friendly error if it's missing.
#pragma once
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h is missing. Copy secrets_template.h to secrets.h and fill it in (README: Setup, step 4)."
#endif

#if !defined(WIFI_SSID) || !defined(WIFI_PASS) || !defined(CLIENT_ID) || !defined(CLIENT_SECRET) || !defined(REFRESH_TOKEN)
#error "secrets.h must define WIFI_SSID, WIFI_PASS, CLIENT_ID, CLIENT_SECRET and REFRESH_TOKEN."
#endif
