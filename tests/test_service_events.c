// Repeatedly attach and close a service event, without booting the game.
#include "../runtime/kernel.c"
#include "../runtime/ipc.h"

// Exercise the applet manager directly, without registering services.
#undef SERVICE
#define SERVICE(name, fn) static void fn(Service *s, IpcReq *req, IpcResp *resp)
#include "../runtime/services/am.c"

void kmutex_lock(KMutex *m) { pthread_mutex_lock(&m->pm); }
void kmutex_unlock(KMutex *m) { pthread_mutex_unlock(&m->pm); }
void kcond_signal(KCond *c) { abort(); }  // no waiters
uint64_t rt_log_bytes;
void rt_log_capped(void) {}
const char *plat_symbol(uint64_t pc, uint64_t *off) { return NULL; }
static int closed;
void rt_fatal(const char *fmt, ...) {
    fprintf(stderr, "after %d closes: ", closed);
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    exit(1);
}

static int test_applet_queries(void) {
    IpcReq req = {.cmd = 50};
    IpcResp resp = {0};
    common_state_getter(NULL, &req, &resp);
    if (resp.result || resp.data_size != 1 || resp.data[0] || resp.ncopy) return 1;

    req.cmd = 90;
    resp = (IpcResp){0};
    self_controller(NULL, &req, &resp);
    uint64_t ticks;
    memcpy(&ticks, resp.data, sizeof ticks);
    if (resp.result || resp.data_size != sizeof ticks || ticks || resp.ncopy) return 1;

    req.cmd = 91;
    resp = (IpcResp){0};
    self_controller(NULL, &req, &resp);
    if (resp.result || resp.ncopy != 1 || resp.nmove || resp.data_size) return 1;
    klock();
    uint32_t h = resp.copy_handles[0];
    KObject *ev = handle_get(h);
    if (!ev || ev->type != KOBJ_EVENT || ev->signaled) return 1;
    handle_close(h);
    kunlock();
    if (ev->refs) return 1;
    free(ev);
    return 0;
}

int main(void) {
    if (test_applet_queries()) return 1;
    for (; closed < MAX_HANDLES * 2; closed++) {
        bool signaled = closed % 2;
        uint32_t h;
        if (signaled) {
            h = new_signaled_event();
        } else {
            IpcReq req = {.cmd = 9};
            IpcResp resp = {0};
            self_controller(NULL, &req, &resp);
            if (resp.result || resp.ncopy != 1) return 1;
            h = resp.copy_handles[0];
        }
        klock();
        KObject *ev = handle_get(h);
        if (!ev || ev->type != KOBJ_EVENT || ev->signaled != signaled) return 1;
        handle_close(h);
        if (handle_get(h)) return 1;
        kunlock();
        if (!ev->refs) free(ev);  // no host service retains this event
    }
    for (int i = 1; i < MAX_HANDLES; i++)
        if (handles[i]) return 1;
    printf("service event handles: %d closes, no handles left open\n", closed);
    return 0;
}
