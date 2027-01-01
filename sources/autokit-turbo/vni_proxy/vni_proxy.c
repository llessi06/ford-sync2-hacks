/* Factory navigation repeater arbiter. */
#include "akt_files.h"
#include "cluster_nav_ce.h"
#ifndef VNI_EXTENSION
#include "vni_exports.h"
#endif

enum {
#define VNI_REPEATER(name, ordinal, rva, symbol) vni_slot_##name = (ordinal) - 1,
#include "repeater.inc"
#undef VNI_REPEATER
};

#ifdef VNI_EXTENSION
static FARPROC vni_targets[vni_slot_waypoints_active + 1];
#else
/* The generated ARM thunks use zero-based export ordinal slots. */
FARPROC vni_targets[VNI_EXPORT_COUNT];
#endif

static HMODULE g_self, g_real;
/* One lock for every stock repeater call and the worker's entire redraw. */
static CRITICAL_SECTION g_output;
static NavMailbox g_box;
static NavInstruction g_phone;
static NavOwnership g_owner;
static BOOL g_worker;

static BOOL load_original(HMODULE self)
{
#ifdef VNI_EXTENSION
    (void)self;
    g_real = LoadLibraryW(L"VNISending.dll");
    if (!g_real)
        return FALSE;
#define VNI_REPEATER(name, ordinal, rva, symbol)                                \
    if (!(vni_targets[vni_slot_##name] = GetProcAddressW(g_real, symbol)))       \
        goto failed;
#include "repeater.inc"
#undef VNI_REPEATER
#else
    WCHAR path[MAX_PATH];
    int i;

    if (!akt_path(self, path, L"VNISending_real.dll") || !(g_real = LoadLibraryW(path)))
        return FALSE;
    if (g_real == self)
        goto failed;
    for (i = 0; i < VNI_EXPORT_COUNT; ++i) {
        vni_targets[i] = GetProcAddressW(g_real, vni_names[i]);
        if (!vni_targets[i])
            goto failed;
    }
#endif
    return TRUE;

failed:
    FreeLibrary(g_real);
    g_real = NULL;
    return FALSE;
}

BOOL WINAPI DllMain(HANDLE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
#ifndef VNI_EXTENSION
        if (!load_original((HMODULE)inst))
            return FALSE;
#endif
        g_self = (HMODULE)inst;
        InitializeCriticalSection(&g_output);
    } else if (reason == DLL_PROCESS_DETACH && g_self) {
        /* Once the worker starts this DLL stays loaded until process exit. */
        DeleteCriticalSection(&g_output);
        if (g_real)
            FreeLibrary(g_real);
    }
    return TRUE;
}

/* Phone output uses the stock targets directly under g_output. */
#define VNI_STOCK(name, signature, args)                       \
    static __inline void stock_##name signature                \
    {                                                         \
        typedef void (*StockFn) signature;                     \
        ((StockFn)(void *)vni_targets[vni_slot_##name]) args;   \
    }

#define VNI_WRAP(name, signature, args)                         \
    VNI_STOCK(name, signature, args)                            \
    void vni_wrap_##name signature                             \
    {                                                         \
        EnterCriticalSection(&g_output);                       \
        if (!g_owner.phone_owned)                              \
            stock_##name args;                                 \
        LeaveCriticalSection(&g_output);                       \
    }

VNI_WRAP(cancel_waypoint, (int value), (value))
VNI_WRAP(current_street_a,
         (BYTE id, BYTE mode, BYTE time, const char *street), (id, mode, time, street))
VNI_WRAP(current_street_w,
         (BYTE id, BYTE mode, BYTE time, const WCHAR *street), (id, mode, time, street))
VNI_WRAP(destination_info_a,
         (BYTE id, BYTE units, WORD distance, WORD time, const char *name), (id, units, distance, time, name))
VNI_WRAP(destination_info_w,
         (BYTE id, BYTE units, WORD distance, WORD time, const WCHAR *name), (id, units, distance, time, name))
VNI_WRAP(distance_to_dest, (int distance, int unit), (distance, unit))
VNI_WRAP(nav_error, (int value), (value))
VNI_WRAP(symbol_info,
         (BYTE regime, BYTE view, WORD distance, BYTE progress, BYTE count, BYTE *directions, BYTE *shapes),
         (regime, view, distance, progress, count, directions, shapes))
VNI_WRAP(remain_time, (int days, int hours, int minutes), (days, hours, minutes))
VNI_STOCK(route_active, (int value), (value))
VNI_WRAP(street_a, (BYTE id, const char *street), (id, street))
VNI_WRAP(street_w, (BYTE id, const WCHAR *street), (id, street))
VNI_WRAP(unit_of_length, (int value), (value))
VNI_WRAP(waypoints_active, (int value), (value))

static void draw_phone(const NavInstruction *phone)
{
    WCHAR street[NAV_STREET_UNITS], name[NAV_DEST_UNITS];
    BYTE regime, progress, unit, direction = phone->direction, shape = phone->shape;
    BYTE count = shape != 0;
    WORD distance = nav_turn_value(phone, &regime, &progress);

    memcpy(street, phone->street, sizeof(street));
    memcpy(name, phone->destination, sizeof(name));
    street[NAV_STREET_UNITS - 1] = name[NAV_DEST_UNITS - 1] = 0;
    stock_route_active(1);
    stock_waypoints_active(1);
    /* A zero-count payload carries distance and progress but no turn arrow. */
    stock_symbol_info(regime, !phone->progress_view, distance, progress, count, &direction, &shape);
    stock_street_w(0, street);
    if (phone->destination_meters >= 0) {
        DWORD value = nav_distance_value((DWORD)phone->destination_meters, phone->imperial, phone->extra, &unit);
        stock_distance_to_dest((int)value, unit);
    }
    if (phone->eta_seconds >= 0) {
        DWORD minutes = ((DWORD)phone->eta_seconds + 30u) / 60u;
        stock_remain_time(minutes / 1440, minutes / 60 % 24, minutes % 60);
    }
    if (phone->destination_meters >= 0 && phone->eta_seconds >= 0) {
        DWORD tenths = (DWORD)phone->destination_meters / (phone->imperial ? 160u : 100u);
        DWORD minutes = (DWORD)phone->eta_seconds / 60u;
        stock_destination_info_w(1, !phone->imperial, tenths > 65535u ? 65535u : (WORD)tenths,
                                 minutes > 65535u ? 65535u : (WORD)minutes, name);
    } else {
        stock_destination_info_w(0, 0, 0, 0, L"");
    }
}

/* Caller holds g_output. Return NAV_CLEAR if this already sent the idle zero. */
static enum NavAction refresh(void)
{
    enum NavAction action;
    if (nav_mailbox_lock(&g_box, 0)) {
        g_phone = g_box.shared->instruction;
        g_box.shared->reader = GetCurrentProcessId();
        g_box.shared->read_at = GetTickCount();
        ReleaseMutex(g_box.mutex);
    }
    action = nav_refresh(&g_owner, &g_phone, GetTickCount());
    if (action == NAV_DRAW) {
        draw_phone(&g_phone);
    } else if (action == NAV_CLEAR) {
        stock_route_active(0);
        stock_street_w(0, L"");
        stock_destination_info_w(0, 0, 0, 0, L"");
    }
    return action;
}

static DWORD WINAPI phone_worker(LPVOID arg)
{
    (void)arg;
    for (;;) {
        WaitForSingleObject(g_box.changed, 100);
        EnterCriticalSection(&g_output);
        if (g_owner.factory_idle)
            refresh();
        LeaveCriticalSection(&g_output);
    }
    return 0;
}

static HMODULE pin_self(void)
{
    WCHAR path[MAX_PATH];
    DWORD length = GetModuleFileNameW(g_self, path, MAX_PATH);
    return length && length < MAX_PATH ? LoadLibraryW(path) : NULL;
}

#ifndef VNI_EXTENSION
/* Called after the loader has returned, from the factory route-state export.
   The reader belongs to the NavPlugin process, never the USB publisher. */
static void start_worker(void)
{
    HMODULE pin;
    HANDLE worker;

    if (!GetModuleHandleW(L"NavPlugin.dll") || !nav_mailbox_open(&g_box))
        return;
    pin = pin_self();
    worker = pin ? CreateThread(NULL, 0, phone_worker, NULL, 0, NULL) : NULL;
    if (worker) {
        g_worker = TRUE;
        CloseHandle(worker);
        OutputDebugStringW(L"AKD cluster nav: repeater arbiter ready\r\n");
    } else {
        if (pin)
            FreeLibrary(pin);
        nav_mailbox_close(&g_box);
    }
}
#endif

void vni_wrap_route_active(int value)
{
    EnterCriticalSection(&g_output);
#ifndef VNI_EXTENSION
    if (!g_worker)
        start_worker();
#endif
    g_owner.factory_idle = value == 0;
    if (value) {
        g_owner.phone_owned = 0;
        stock_route_active(value);
    } else if (!g_worker || (refresh() != NAV_CLEAR && !g_owner.phone_owned)) {
        stock_route_active(0);
    }
    LeaveCriticalSection(&g_output);
}

#ifdef VNI_EXTENSION
typedef struct {
    unsigned slot;
    DWORD rva;
    void *wrapper;
} RepeaterHook;

static const RepeaterHook hooks[] = {
#define VNI_REPEATER(name, ordinal, rva, symbol) {vni_slot_##name, rva, (void *)vni_wrap_##name},
#include "repeater.inc"
#undef VNI_REPEATER
};

/* Same IAT layout and InitPlugin RVA in the inspected European 3.8 and 3.10.
   The export gives the relocated base when the stock ROM PE header isn't mapped. */
static BOOL redirect_repeater(HMODULE nav)
{
    FARPROC init = GetProcAddressW(nav, L"InitPlugin");
    BYTE *base, *first;
    MEMORY_BASIC_INFORMATION memory;
    DWORD old_protection, write_protection, unused;
    unsigned i;
    BOOL change_protection;
    const DWORD span = 0xA62F0 - 0xA62C0;

    if (!init)
        return FALSE;
    base = (BYTE *)((uintptr_t)init - 0x4794C);
    first = base + 0xA62C0;
    if (!VirtualQuery(first, &memory, sizeof(memory)) || memory.State != MEM_COMMIT
            || (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || memory.RegionSize < span
            || (uintptr_t)first - (uintptr_t)memory.BaseAddress > memory.RegionSize - span)
        return FALSE;
    for (i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        if (hooks[i].rva && *(FARPROC *)(base + hooks[i].rva) != vni_targets[hooks[i].slot])
            return FALSE;
    }
    change_protection = memory.Protect != PAGE_READWRITE && memory.Protect != PAGE_EXECUTE_READWRITE;
    write_protection = memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY)
                      ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE;
    if (change_protection && !VirtualProtect(first, span, write_protection, &old_protection))
        return FALSE;

    for (i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        if (hooks[i].rva && hooks[i].slot != vni_slot_route_active)
            InterlockedExchange((LONG *)(base + hooks[i].rva), (LONG)hooks[i].wrapper);
    }
    g_worker = TRUE;
    InterlockedExchange((LONG *)(base + 0xA62D8), (LONG)vni_wrap_route_active);
    if (change_protection && !VirtualProtect(first, span, old_protection, &unused))
        OutputDebugStringW(L"AKD cluster nav: could not restore NavPlugin IAT page protection\r\n");
    return TRUE;
}

static DWORD WINAPI extension_worker(LPVOID arg)
{
    HMODULE nav = NULL;
    unsigned i;
    BOOL installed = FALSE;
    (void)arg;
    /* FlashExtensions enumerates independent plugins in registry order. */
    for (i = 0; i < 100; ++i) {
        nav = GetModuleHandleW(L"NavPlugin.dll");
        if (nav)
            break;
        Sleep(100);
    }
    if (nav && load_original(g_self) && nav_mailbox_open(&g_box)) {
        EnterCriticalSection(&g_output);
        installed = redirect_repeater(nav);
        LeaveCriticalSection(&g_output);
    }
    if (!installed) {
        nav_mailbox_close(&g_box);
        OutputDebugStringW(L"AKD cluster nav: stock navigation imports unavailable or layout changed\r\n");
        return 0;
    }
    OutputDebugStringW(L"AKD cluster nav: repeater arbiter ready\r\n");
    return phone_worker(NULL);
}

/* Desktop asks each FlashExtensions DLL for a UI object. Stay resident for
   the repeater hooks, and return no object to add to Ford's UI chain. */
__declspec(dllexport) void *InitPlugin(void *flash, void *context)
{
    static LONG started;
    HMODULE pin;
    HANDLE worker;
    (void)flash;
    (void)context;

    if (InterlockedExchange(&started, 1))
        return NULL;
    pin = pin_self();
    if (pin) {
        worker = CreateThread(NULL, 0, extension_worker, NULL, 0, NULL);
        if (worker)
            CloseHandle(worker);
        else
            FreeLibrary(pin);
    }
    return NULL;
}
#endif
