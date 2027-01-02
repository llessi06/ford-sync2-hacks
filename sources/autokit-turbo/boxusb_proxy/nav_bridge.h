#ifndef NAV_BRIDGE_H
#define NAV_BRIDGE_H

#include <windows.h>

void nav_bridge_init(void);
void nav_host_up(BOOL up);
BOOL nav_dashboard_enabled(void);
void nav_phone_up(DWORD type);
void nav_phone_link(const char *link);
void nav_phone_end(void);
void nav_media_bytes(DWORD pos, const BYTE *bytes, DWORD count, DWORD length);

#endif
