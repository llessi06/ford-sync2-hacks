/* CarlinKit MediaData subtype 200 -> the VNISending proxy's mailbox. */
#include "akt_files.h"
#include "cluster_nav_ce.h"
#include "nav_bridge.h"

#define NAV_MEDIA_MAX (16 * 1024)

static CRITICAL_SECTION g_lock;
static HANDLE g_countdown_wake;
static NavMailbox g_box;
static NavBridge g_bridge;
static BOOL g_carplay;
static uint8_t g_imperial, g_extra, g_progress;
static BOOL g_logged_reader, g_logged_instruction;
static DWORD g_media_count;
static BYTE g_media[NAV_MEDIA_MAX];

void nav_bridge_init(void)
{
    InitializeCriticalSection(&g_lock);
}

static BOOL publish(BOOL claim)
{
    BOOL written = FALSE;
    BOOL reader_seen = FALSE;
    if (g_box.shared && nav_mailbox_lock(&g_box, 15)) {
        DWORD self = GetCurrentProcessId();
        if (claim || !g_box.shared->writer || g_box.shared->writer == self) {
            g_box.shared->writer = self;
            g_bridge.instruction.imperial = g_imperial;
            g_bridge.instruction.extra = g_extra;
            g_bridge.instruction.progress_view = g_progress;
            g_box.shared->instruction = g_bridge.instruction;
            written = TRUE;
        }
        reader_seen = g_box.shared->reader && GetTickCount() - g_box.shared->read_at < NAV_DATA_MS;
        ReleaseMutex(g_box.mutex);
        if (written)
            SetEvent(g_box.changed);
    }
    if (reader_seen && !g_logged_reader) {
        g_logged_reader = TRUE;
        OutputDebugStringW(L"AKD cluster nav: repeater arbiter responding\r\n");
    }
    if (written && g_bridge.instruction.valid && !g_logged_instruction) {
        g_logged_instruction = TRUE;
        OutputDebugStringW(L"AKD cluster nav: first complete phone instruction published\r\n");
    }
    return written;
}

static DWORD WINAPI countdown_worker(LPVOID arg)
{
    HANDLE wake = (HANDLE)arg;
    DWORD wait = INFINITE;

    while (WaitForSingleObject(wake, wait) != WAIT_FAILED) {
        DWORD now;
        EnterCriticalSection(&g_lock);
        now = GetTickCount();
        if (nav_settle_countdown(&g_bridge, now))
            publish(FALSE);
        wait = g_bridge.pending_meters < 0 ? INFINITE : NAV_PAIR_MS - (now - g_bridge.pending_at);
        LeaveCriticalSection(&g_lock);
    }
    return 0;
}

/* The USB proxy is pinned by host_init. Keep one waiter across reconnects. */
static void start_countdown_worker(void)
{
    HANDLE thread;
    if (g_countdown_wake)
        return;
    g_countdown_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_countdown_wake) {
        thread = CreateThread(NULL, 0, countdown_worker, g_countdown_wake, 0, NULL);
        if (thread) {
            CloseHandle(thread);
            return;
        }
        CloseHandle(g_countdown_wake);
        g_countdown_wake = NULL;
    }
    OutputDebugStringW(L"AKD cluster nav: countdown waiter unavailable\r\n");
}

static void reset_session(BOOL carplay)
{
    g_carplay = carplay;
    g_media_count = 0;
    g_logged_reader = g_logged_instruction = FALSE;
    nav_reset(&g_bridge);
    publish(FALSE);
}

void nav_host_up(BOOL up)
{
    HMODULE self = GetModuleHandleW(L"libBoxUSB.dll");
    EnterCriticalSection(&g_lock);
    reset_session(FALSE);
    nav_mailbox_close(&g_box);
    if (up && akt_has(self, L"cluster_nav")) {
        g_imperial = (uint8_t)akt_has(self, L"cluster_nav_imperial");
        g_extra = (uint8_t)akt_has(self, L"cluster_nav_extra");
        g_progress = (uint8_t)akt_has(self, L"cluster_nav_progress");
        if (nav_mailbox_open(&g_box) && publish(TRUE)) {
            start_countdown_worker();
            OutputDebugStringW(L"AKD cluster nav: phone publisher ready\r\n");
        } else {
            nav_mailbox_close(&g_box);
            OutputDebugStringW(L"AKD cluster nav: could not open the mailbox\r\n");
        }
    }
    LeaveCriticalSection(&g_lock);
}

BOOL nav_dashboard_enabled(void)
{
    BOOL enabled;
    EnterCriticalSection(&g_lock);
    enabled = g_box.shared != NULL;
    LeaveCriticalSection(&g_lock);
    return enabled;
}

void nav_phone_up(DWORD type)
{
    EnterCriticalSection(&g_lock);
    reset_session(g_box.shared && (type == 3 || type == 8));
    LeaveCriticalSection(&g_lock);
}

void nav_phone_link(const char *link)
{
    EnterCriticalSection(&g_lock);
    if (link && !strcmp(link, "CarPlay") && !g_carplay)
        reset_session(g_box.shared != NULL);
    LeaveCriticalSection(&g_lock);
}

void nav_phone_end(void)
{
    EnterCriticalSection(&g_lock);
    reset_session(FALSE);
    LeaveCriticalSection(&g_lock);
}

/* Collect a complete bounded packet even when the 512-byte diagnostic preview
   ends mid-JSON. Called only by the USB reader. */
void nav_media_bytes(DWORD pos, const BYTE *bytes, DWORD count, DWORD length)
{
    NavUpdate update;
    EnterCriticalSection(&g_lock);
    if (!pos)
        g_media_count = 0;
    if (!g_carplay || length < 7 || length >= sizeof(g_media)
            || pos != g_media_count || pos > length || count > length - pos)
        goto done;
    memcpy(g_media + pos, bytes, count);
    g_media_count += count;
    if (g_media_count != length || memcmp(g_media, "\xC8\0\0\0", 4))
        goto done;
    g_media[length] = 0;
    if (!nav_parse((const char *)g_media + 4, &update)) {
        g_bridge.pending_meters = -1;
        g_bridge.instruction.valid = 0;
        publish(FALSE);
        goto done;
    }
    nav_update(&g_bridge, &update, GetTickCount());
    publish(FALSE);
    if (g_bridge.pending_meters >= 0 && g_countdown_wake)
        SetEvent(g_countdown_wake);
done:
    LeaveCriticalSection(&g_lock);
}
