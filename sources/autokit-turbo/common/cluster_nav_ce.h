#ifndef CLUSTER_NAV_CE_H
#define CLUSTER_NAV_CE_H

#include <windows.h>
#include "cluster_nav.h"

typedef struct {
    DWORD writer, reader, read_at;
    NavInstruction instruction;
} NavShared;

typedef struct {
    HANDLE mapping, mutex, changed;
    NavShared *shared;
} NavMailbox;

static __inline void nav_mailbox_close(NavMailbox *box)
{
    if (box->shared)
        UnmapViewOfFile(box->shared);
    if (box->mapping)
        CloseHandle(box->mapping);
    if (box->mutex)
        CloseHandle(box->mutex);
    if (box->changed)
        CloseHandle(box->changed);
    memset(box, 0, sizeof(*box));
}

static __inline BOOL nav_mailbox_open(NavMailbox *box)
{
    /* v2 adds text-only instructions; a v1 reader always sends an arrow. */
    box->mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0,
                                      sizeof(NavShared), L"AKTurbo/ClusterNav.v2");
    box->mutex = CreateMutexW(NULL, FALSE, L"AKTurbo/ClusterNavLock.v2");
    box->changed = CreateEventW(NULL, FALSE, FALSE, L"AKTurbo/ClusterNavChanged.v2");
    if (box->mapping && box->mutex && box->changed)
        box->shared = MapViewOfFile(box->mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(NavShared));
    if (box->shared)
        return TRUE;
    nav_mailbox_close(box);
    return FALSE;
}

static __inline BOOL nav_mailbox_lock(NavMailbox *box, DWORD wait)
{
    DWORD result = WaitForSingleObject(box->mutex, wait);
    if (result == WAIT_ABANDONED)
        memset(box->shared, 0, sizeof(*box->shared));
    return result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
}

#endif
