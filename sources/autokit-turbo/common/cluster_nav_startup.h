#ifndef CLUSTER_NAV_STARTUP_H
#define CLUSTER_NAV_STARTUP_H

#include <windows.h>

#define NAV_FLASH_EXTENSIONS L"SOFTWARE\\Ford\\Sync\\FlashExtensions"
#define NAV_TRIAL_PLUGIN L"S2HNavTrial.dll"
#define NAV_LEGACY_PLUGIN L"S2HNav.dll"

/* Keep the index stable if Desktop is enumerating FlashExtensions. */
static __inline LONG nav_disable_startup(const WCHAR *name, BOOL *changed)
{
    HKEY key;
    DWORD value, type, size = sizeof(value);
    const DWORD disabled = 0;
    LONG status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, NAV_FLASH_EXTENSIONS, 0, 0, &key);

    *changed = FALSE;
    if (status == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (status != ERROR_SUCCESS)
        return status;
    status = RegQueryValueExW(key, name, NULL, &type, (BYTE *)&value, &size);
    if (status == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(key);
        return ERROR_SUCCESS;
    }
    if (status == ERROR_MORE_DATA ||
            (status == ERROR_SUCCESS && (type != REG_DWORD || size != sizeof(value) || value != 0))) {
        status = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&disabled, sizeof(disabled));
        *changed = status == ERROR_SUCCESS;
    }
    if (status == ERROR_SUCCESS)
        status = RegFlushKey(key);
    RegCloseKey(key);
    return status;
}

#endif
