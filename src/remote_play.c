/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Nichtpino1 (Crystall)
 * See remote_play.h. Slots and RVAs were found by name in each pinned build
 * (crystall-games tools/steam-remote-layout.py) and are checked before use. */
#include "remote_play.h"
#include <stdio.h>
#include <string.h>

static const wchar_t feed_path[] = L"C:\\crystall-stream.bin";
static const wchar_t feed_temp[] = L"C:\\crystall-stream.tmp";
static const wchar_t command_path[] = L"C:\\crystall-stream-cmd.bin";
static const wchar_t command_taken[] = L"C:\\crystall-stream-cmd.taken";

/* IClientRemoteClientManager callbacks */
enum { LAUNCH_APP = 1100005, START_STREAM = 1100011, STOP_STREAM = 1100012, CODE_WANTED = 1100019,
       CODE_CANCELLED = 1100020, DRIVERS_WANTED = 1100021, AUDIO_WANTED = 1100023 };

enum method { UI_READY, AUDIO_READY, AVAILABLE, SHUTDOWN, CONNECTED, DISCONNECTED, IS_ENABLED, SET_ENABLED,
              STOP_SESSION, LAUNCH_RESULT, AUTHORIZED, DRIVERS_READY, METHODS };
struct sh_stream_layout {
    int revision;
    unsigned device, form, transport;   /* where RemoteClientStartStreamSession_t has them */
    unsigned engine_slot;
    uintptr_t engine_manager;
    struct { unsigned slot; uintptr_t rva; } method[METHODS];
};
static const struct sh_stream_layout layouts[] = {
    /* UI ready, audio ready, available, shutdown, connected, disconnected, is enabled, set enabled, stop session,
     * launch result, authorized, drivers ready */
    {202601, 156, 412, 432, 56, 0x944460, {{0, 0x84f260}, {1, 0x856ad0}, {3, 0x823ea0}, {4, 0x824350}, {6, 0x824030}, {10, 0x8241e0}, {59, 0x718b80}, {60, 0x84de30}, {68, 0x856370}, {70, 0x81bba0}, {86, 0x84a8a0}, {87, 0x84dcc0}}},
    {202609, 168, 424, 456, 56, 0x972310, {{0, 0x873d50}, {1, 0x87ba10}, {3, 0x847920}, {4, 0x847dd0}, {6, 0x847ab0}, {10, 0x847c60}, {71, 0x734ec0}, {72, 0x8728e0}, {80, 0x87b290}, {82, 0x83f460}, {99, 0x86f0f0}, {101, 0x872770}}},
    {202611, 168, 424, 456, 56, 0x9a97d0, {{0, 0x8aa390}, {1, 0x8b2250}, {3, 0x87da70}, {4, 0x87df20}, {6, 0x87dc00}, {10, 0x87ddb0}, {78, 0x75ce90}, {79, 0x8a8f20}, {88, 0x8b1ad0}, {91, 0x875290}, {110, 0x8a5730}, {112, 0x8a8db0}}},
};

typedef void *(__thiscall *get_manager_fn)(void *, int32_t);
typedef void (__thiscall *flag_fn)(void *, bool);
typedef bool (__thiscall *ask_fn)(void *);
typedef void (__thiscall *one_fn)(void *, uint32_t);
typedef void (__thiscall *two_fn)(void *, uint32_t, uint32_t);
/* session, port, ERemoteClientLaunchResult (202609 and later; 202601 does not read it) */
typedef void (__thiscall *available_fn)(void *, uint32_t, uint32_t, uint32_t);
typedef void (__thiscall *connected_fn)(void *, uint32_t, const void *, int32_t);
typedef void (__thiscall *authorized_fn)(void *, bool, const char *);
#define CALL(s, m, type) ((type)(*(void ***)(s)->manager)[(s)->layout->method[m].slot])

static uint32_t u32(const void *data, unsigned at) { uint32_t v; memcpy(&v, (const char *)data + at, 4); return v; }

static void copy_text(char *out, size_t cap, const void *data, unsigned at, unsigned length)
{
    size_t n = 0;
    const char *text = (const char *)data + at;
    while (n < length && n + 1 < cap && text[n]) { out[n] = text[n]; ++n; }
    memset(out + n, 0, cap - n);
}

static void publish(struct sh_stream *s, uint32_t state)
{
    s->feed.state = state;
    ++s->feed.sequence;
    s->unwritten = true;
}

static void write_feed(struct sh_stream *s)
{
    HANDLE file = CreateFileW(feed_temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    bool ok = WriteFile(file, &s->feed, sizeof s->feed, &written, NULL) && written == sizeof s->feed;
    CloseHandle(file);
    if (ok && MoveFileExW(feed_temp, feed_path, MOVEFILE_REPLACE_EXISTING)) s->unwritten = false;
    else DeleteFileW(feed_temp);
}

void sh_stream_init(struct sh_stream *s, HMODULE module, void *engine, int32_t pipe,
                    const struct dock_client_layout *layout, const struct sh_observer *o)
{
    memset(s, 0, sizeof *s);
    s->o = o;
    DeleteFileW(feed_path);
    DeleteFileW(command_path);
    DeleteFileW(command_taken);
    uintptr_t base = (uintptr_t)module;
    for (unsigned i = 0; layout && i < sizeof layouts / sizeof layouts[0]; ++i)
        if (layouts[i].revision == layout->revision) s->layout = &layouts[i];
    if (!s->layout || !dock_method_is(base, engine, s->layout->engine_slot, s->layout->engine_manager)) {
        o->event("stream-available", 0);
        return;
    }
    void *manager = ((get_manager_fn)(*(void ***)engine)[s->layout->engine_slot])(engine, pipe);
    for (unsigned i = 0; i < METHODS; ++i)
        if (!dock_method_is(base, manager, s->layout->method[i].slot, s->layout->method[i].rva)) {
            o->event("stream-available", 0);
            return;
        }
    s->manager = manager;
    if (!CALL(s, IS_ENABLED, ask_fn)(manager)) CALL(s, SET_ENABLED, flag_fn)(manager, true);
    CALL(s, DRIVERS_READY, flag_fn)(manager, true);
    CALL(s, UI_READY, flag_fn)(manager, true);
    memcpy(s->feed.magic, SH_STREAM_FEED_MAGIC, 8);
    o->event("stream-available", 1);
    publish(s, SH_STREAM_READY);
}

void sh_stream_callback(struct sh_stream *s, int32_t id, const void *data, int32_t size)
{
    if (!s->manager) return;
    switch (id) {
        case LAUNCH_APP:   /* the game the device wants is the one that runs */
            if (size >= 4) CALL(s, LAUNCH_RESULT, two_fn)(s->manager, u32(data, 0), 1);
            break;
        case DRIVERS_WANTED:
            CALL(s, DRIVERS_READY, flag_fn)(s->manager, true);
            break;
        case AUDIO_WANTED:   /* the app takes the sound where the game mixes it */
            CALL(s, AUDIO_READY, flag_fn)(s->manager, true);
            break;
        case CODE_WANTED:
            publish(s, SH_STREAM_CODE);
            break;
        case CODE_CANCELLED:
            if (s->feed.state == SH_STREAM_CODE) publish(s, SH_STREAM_READY);
            break;
        case START_STREAM: {
            /* RemoteClientStartStreamSession_t: session, player[36], game 40, 48, video 52, audio, input, restricted,
             * address[64] 56, key[32] 120, key size 152, (a text pointer in newer builds), device[128], version[128],
             * form factor, channels, gamepads, width, height, ..., transport */
            const struct sh_stream_layout *l = s->layout;
            if (size < (int32_t)l->transport + 4) { s->o->event("stream-start-size", size); break; }
            struct sh_stream_feed *f = &s->feed;
            f->session = u32(data, 0);
            memcpy(s->player, (const char *)data + 4, sizeof s->player);
            memcpy(&f->game, (const char *)data + 40, 8);
            memcpy(&f->video, (const char *)data + 52, 4);
            copy_text(f->address, sizeof f->address, data, 56, 64);
            memcpy(f->key, (const char *)data + 120, 32);
            f->key_size = u32(data, 152);
            copy_text(f->device, sizeof f->device, data, l->device, 128);
            s->form_factor = (int32_t)u32(data, l->form);
            f->channels = u32(data, l->form + 4);
            f->gamepads = u32(data, l->form + 8);
            f->width = u32(data, l->form + 12);
            f->height = u32(data, l->form + 16);
            f->transport = u32(data, l->transport);
            s->o->event("stream-start-transport", (int32_t)f->transport);
            publish(s, SH_STREAM_START);
            break;
        }
        case STOP_STREAM:
            if (size >= 4 && s->feed.state == SH_STREAM_START && u32(data, 0) == s->feed.session) {
                memset(s->feed.key, 0, sizeof s->feed.key);
                publish(s, SH_STREAM_STOPPED);
            }
            break;
    }
}

static void read_command(struct sh_stream *s)
{
    if (!MoveFileExW(command_path, command_taken, MOVEFILE_REPLACE_EXISTING)) return;
    HANDLE file = CreateFileW(command_taken, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    struct sh_stream_command c;
    DWORD size = 0;
    bool read = file != INVALID_HANDLE_VALUE && ReadFile(file, &c, sizeof c, &size, NULL);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    DeleteFileW(command_taken);
    if (!read || size != sizeof c || memcmp(c.magic, SH_STREAM_COMMAND_MAGIC, 8) || c.sequence == s->last_command) return;
    s->last_command = c.sequence;
    c.text[sizeof c.text - 1] = 0;
    s->o->event("stream-command", (int32_t)c.op);
    void *m = s->manager;
    switch (c.op) {
        case SH_STREAM_ALLOW:
        case SH_STREAM_REFUSE:
            CALL(s, AUTHORIZED, authorized_fn)(m, c.op == SH_STREAM_ALLOW, c.op == SH_STREAM_ALLOW ? c.text : "");
            if (s->feed.state == SH_STREAM_CODE) publish(s, SH_STREAM_READY);
            break;
        case SH_STREAM_PORT: CALL(s, AVAILABLE, available_fn)(m, c.a, c.b, 1); break;
        case SH_STREAM_CONNECTED:
            if (c.a == s->feed.session) CALL(s, CONNECTED, connected_fn)(m, c.a, s->player, s->form_factor);
            break;
        case SH_STREAM_DISCONNECTED: CALL(s, DISCONNECTED, one_fn)(m, c.a); break;
        case SH_STREAM_SHUTDOWN: CALL(s, SHUTDOWN, one_fn)(m, c.a); break;
        case SH_STREAM_STOP: CALL(s, STOP_SESSION, one_fn)(m, c.a); break;
    }
}

void sh_stream_poll(struct sh_stream *s)
{
    if (!s->manager) return;
    if (s->unwritten) write_feed(s);
    uint64_t now = s->o->now_ms();
    if (now < s->next_ms) return;
    s->next_ms = now + 100;
    read_command(s);
}

void sh_stream_end(struct sh_stream *s)
{
    if (s->manager) CALL(s, UI_READY, flag_fn)(s->manager, false);
    s->manager = NULL;
    DeleteFileW(feed_path);
    DeleteFileW(command_path);
}
