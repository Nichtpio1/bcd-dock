/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Nichtpino1 (Crystall)
 * Steam Remote Play host, the part Valve's desktop UI does for its client: it
 * says that this device may stream, hands over the pairing code the player
 * types, and names the port the picture is sent from. The sender itself is the
 * app's; both sides exchange two small files. Optional: with an unpinned client
 * build or a method mismatch it reports stream-available=0 and does nothing. */
#ifndef MADEIRA_DOCK_REMOTE_PLAY_H
#define MADEIRA_DOCK_REMOTE_PLAY_H
#include "session.h"
#include "client_layout.h"

/* C:\crystall-stream.bin, written by this host (little endian, one write, renamed into place) */
#define SH_STREAM_FEED_MAGIC "CRSTR001"
enum sh_stream_state {
    SH_STREAM_READY = 1,      /* waiting for a device */
    SH_STREAM_CODE = 2,       /* a device shows a code: the player has to type it */
    SH_STREAM_START = 3,      /* send picture and sound: session, key and sizes are set */
    SH_STREAM_STOPPED = 4,    /* the session `session` is over */
};
#pragma pack(push, 1)
struct sh_stream_feed {
    char magic[8];
    uint32_t sequence, state, session;
    uint64_t game;
    uint32_t channels, gamepads, width, height, transport, key_size;
    uint8_t video, audio, input, restricted;
    uint8_t key[32];
    char address[64], device[128];
};
/* C:\crystall-stream-cmd.bin, written by the app */
#define SH_STREAM_COMMAND_MAGIC "CRSCM001"
enum sh_stream_op {
    SH_STREAM_ALLOW = 1,         /* text: the code */
    SH_STREAM_REFUSE = 2,
    SH_STREAM_PORT = 3,          /* a: session, b: UDP port */
    SH_STREAM_CONNECTED = 4,     /* a: session */
    SH_STREAM_DISCONNECTED = 5,  /* a: session */
    SH_STREAM_SHUTDOWN = 6,      /* a: session */
    SH_STREAM_STOP = 7,          /* a: session: the player ends the stream here */
};
struct sh_stream_command {
    char magic[8];
    uint32_t sequence, op, a, b;
    char text[16];
};
#pragma pack(pop)
_Static_assert(sizeof(struct sh_stream_feed) == 280, "feed");
_Static_assert(sizeof(struct sh_stream_command) == 40, "command");

struct sh_stream {
    const struct sh_observer *o;
    const struct sh_stream_layout *layout;
    void *manager;
    struct sh_stream_feed feed;
    uint8_t player[36];
    int32_t form_factor;
    uint32_t last_command;
    uint64_t next_ms;
    bool unwritten;
};
void sh_stream_init(struct sh_stream *s, HMODULE module, void *engine, int32_t pipe,
                    const struct dock_client_layout *layout, const struct sh_observer *o);
void sh_stream_callback(struct sh_stream *s, int32_t id, const void *data, int32_t size);
void sh_stream_poll(struct sh_stream *s);
void sh_stream_end(struct sh_stream *s);
#endif
