// rev T1 (Lakeside demo): the crash rules the relay keeps, numbered as in wire-ledger.table.md. Scratch only.
// m is one datagram whose size the caller has checked (F12), in a buffer longer than any case reads: u16 header, then
// OT's unpacked fields, little endian. Returns 0 to pass it on, the rule number to drop it, RELAY_OFF_LIST for a header
// the demo never sends.
#define RELAY_OFF_LIST 99
#define RELAY_SKILL_MAX 0xDAA // 005a6a10 asserts [0xf35] past this, and it holds F7's top 4 bits clear
enum { RELAY_LIVE = 1, RELAY_SPEED = 2 };

// milestone: the router. The logic port is one UDP socket and its datagrams end with the INSTANCE TAG (u32, the GameSrv's server_id) after the target: the engine learns it
// from the fork's forwards (they end with it too) and its hello at a join. One reader at a time (whichever instance thread holds relay_reader) takes every datagram off
// the socket and puts it in the inbox of the instance the tag names, without the tag; each instance pops its own and routes it as before. A tag with no live instance
// is dropped and logged. The client's player and agent ids stay as GW has them: only our wire carries the tag.
#define RELAY_INST_MAX 16
static GameSrv *relay_inst[RELAY_INST_MAX];
static pthread_mutex_t relay_inst_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t relay_reader = PTHREAD_MUTEX_INITIALIZER;

static void relay_inbox_init(GameSrv *srv) { pthread_mutex_init(&srv->relay.inbox.mtx, NULL); } // once per instance: attach can run again on the same one, and a live mutex is not re-initialised
static bool relay_attach(GameSrv *srv)
{
    pthread_mutex_lock(&relay_inst_mtx);
    size_t i = 0;
    while (i < RELAY_INST_MAX && relay_inst[i] != NULL) ++i;
    if (i < RELAY_INST_MAX) relay_inst[i] = srv;
    else log_error("milestone: %d live instances already, instance %u gets no logic port (its datagrams are dropped)", RELAY_INST_MAX, srv->server_id);
    bool ok = i < RELAY_INST_MAX;
    pthread_mutex_unlock(&relay_inst_mtx);
    return ok;
}
static void relay_detach(GameSrv *srv)
{
    pthread_mutex_lock(&relay_inst_mtx);
    for (size_t i = 0; i < RELAY_INST_MAX; ++i) if (relay_inst[i] == srv) relay_inst[i] = NULL;
    pthread_mutex_unlock(&relay_inst_mtx);
    pthread_mutex_lock(&srv->relay.inbox.mtx);
    free(srv->relay.inbox.buf), srv->relay.inbox.buf = NULL, srv->relay.inbox.cap = srv->relay.inbox.head = srv->relay.inbox.len = 0; // the fields, not a copy of the struct: the mutex is locked
    pthread_mutex_unlock(&srv->relay.inbox.mtx);
}
static size_t relay_inbox_max = RELAY_INBOX_MAX; // a variable so a test can make an inbox small; the row is RELAY_INBOX_MAX (GameSrv.h)
// 1 stored; -1 the inbox is at its cap: nothing is dropped, the caller holds the datagram and its reads (milestone)
static int relay_inbox_put(RelayInbox *in, const uint8_t *d, size_t n)
{
    size_t need = sizeof(uint16_t) + n;
    pthread_mutex_lock(&in->mtx);
    int ok = -1;
    if (in->head + in->len + need > in->cap) {
        memmove(in->buf, in->buf + in->head, in->len), in->head = 0;
        if (in->len + need > in->cap) {
            size_t cap = in->cap < 4096 ? 4096 : in->cap;
            while (cap < in->len + need) cap *= 2;
            uint8_t *nb = cap <= relay_inbox_max ? realloc(in->buf, cap) : NULL;
            if (nb != NULL) in->buf = nb, in->cap = cap;
        }
    }
    if (in->head + in->len + need <= in->cap) {
        uint16_t l = (uint16_t) n;
        memcpy(in->buf + in->head + in->len, &l, sizeof(l)), memcpy(in->buf + in->head + in->len + sizeof(l), d, n);
        in->len += need, ok = 1;
    }
    pthread_mutex_unlock(&in->mtx);
    return ok;
}
// One datagram [message, target, tag] to the live instance its tag names (the tag cut off). 1 delivered; 0 no such instance (routing: dropped and logged by the caller); -1 its inbox is full.
static int relay_deliver(const uint8_t *d, size_t n)
{
    uint32_t tag;
    if (n < 6 || n - 4 > MSG_MAX_BUFFER_SIZE) return 0;
    memcpy(&tag, d + n - 4, sizeof(tag));
    int ok = 0;
    pthread_mutex_lock(&relay_inst_mtx);
    for (size_t i = 0; i < RELAY_INST_MAX && tag != 0; ++i) {
        GameSrv *srv = relay_inst[i];
        if (srv == NULL || srv->server_id != tag) continue;
        ok = relay_inbox_put(&srv->relay.inbox, d, n - 4);
        break;
    }
    pthread_mutex_unlock(&relay_inst_mtx);
    return ok;
}
static bool relay_inbox_pop(GameSrv *srv, uint8_t *d, size_t *n)
{
    RelayInbox *in = &srv->relay.inbox;
    bool got = false;
    pthread_mutex_lock(&in->mtx);
    if (in->len != 0) {
        uint16_t l;
        memcpy(&l, in->buf + in->head, sizeof(l)), memcpy(d, in->buf + in->head + sizeof(l), l);
        *n = l, in->head += sizeof(l) + l, in->len -= sizeof(l) + l, got = true;
        if (in->len == 0) in->head = 0;
    }
    pthread_mutex_unlock(&in->mtx);
    return got;
}

// milestone: the logic wire is ONE TCP connection on 127.0.0.1:6620, the engine connecting, both directions, frames [u32 length][the datagram of milestone: message, target, tag]. TCP
// makes a full buffer BACKPRESSURE and not loss (the UDP wire dropped a 300-datagram load burst without a word: lanes CO). The reader thread (relay_link_main) owns the listener and the
// connection: it reads, peels frames and puts each in the inbox of the instance its tag names (relay_deliver), touching no relay_* state. If that inbox is at its cap it keeps the
// frame and STOPS READING, so the engine's send buffer fills and the engine holds the rest (nothing drops); it goes on flushing the outbound frames meanwhile. A wedged instance
// thread therefore stalls the reads for every instance (co-op, a hop's old and new instance) and the warn says so: an inbox is 4 MB and popped every game frame.
#define RELAY_FRAME_MAX (MSG_MAX_BUFFER_SIZE + 8)
static uint16_t relay_u16(const uint8_t *p);
static uint32_t relay_u32(const uint8_t *p);
static bool relay_live(GameSrv *srv, uint32_t id);
typedef struct RelayLink {
    pthread_mutex_t mtx;               // guards conn_fd and the outbound buffer
    int             listen_fd, conn_fd, wake[2];
    uint8_t        *ob;                // outbound frames the socket has not taken (fork -> engine)
    size_t          ob_head, ob_len, ob_cap;
    volatile bool   hold;              // a test holds the reader's reads
    uint8_t        *ib;                // the reader's inbound bytes (reader thread only)
    size_t          ib_len, ib_cap;
    uint32_t        no_engine;         // forwards dropped for want of a connection
} RelayLink;
static RelayLink relay_link = { .mtx = PTHREAD_MUTEX_INITIALIZER, .listen_fd = -1, .conn_fd = -1, .wake = { -1, -1 } };

// Opens the listener on `port` (0: any, for a test) and the wake pipe; returns the bound port or 0.
static uint16_t relay_link_listen(RelayLink *l, uint16_t port)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t al = sizeof(a);
    int one = 1;
    l->listen_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (l->listen_fd < 0) return 0;
    setsockopt(l->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind(l->listen_fd, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(l->listen_fd, 4) != 0 || getsockname(l->listen_fd, (struct sockaddr *)&a, &al) != 0 || pipe(l->wake) != 0) {
        close(l->listen_fd), l->listen_fd = -1;
        return 0;
    }
    fcntl(l->wake[0], F_SETFL, O_NONBLOCK), fcntl(l->wake[1], F_SETFL, O_NONBLOCK);
    return ntohs(a.sin_port);
}

// Under l->mtx: writes what the socket takes of the outbound buffer; the rest waits (the reader polls POLLOUT).
static void relay_link_flush_locked(RelayLink *l)
{
    while (l->conn_fd >= 0 && l->ob_len != 0) {
        ssize_t n = send(l->conn_fd, l->ob + l->ob_head, l->ob_len, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (n <= 0) break;
        l->ob_head += (size_t) n, l->ob_len -= (size_t) n;
    }
    if (l->ob_len == 0) l->ob_head = 0;
}

// One frame to the engine, from any thread: appended under the lock, written at once if the socket takes it, else left for the reader's POLLOUT. -1: no engine connected.
static ssize_t relay_link_send(RelayLink *l, const uint8_t *d, size_t n, uint32_t tag)
{
    uint32_t len = (uint32_t) (n + sizeof(tag));
    if (len > RELAY_FRAME_MAX) return -1;
    pthread_mutex_lock(&l->mtx);
    if (l->conn_fd < 0) {
        if (l->no_engine++ % 100 == 0) log_warn("milestone logic wire: no engine is connected: a forward (0x%X) is dropped (%u so far)", n >= 2 ? relay_u16(d) : 0, l->no_engine);
        pthread_mutex_unlock(&l->mtx);
        return -1;
    }
    if (l->ob_head + l->ob_len + sizeof(len) + len > l->ob_cap) {
        memmove(l->ob, l->ob + l->ob_head, l->ob_len), l->ob_head = 0;
        if (l->ob_len + sizeof(len) + len > l->ob_cap) {
            size_t cap = l->ob_cap < 4096 ? 4096 : l->ob_cap;
            while (cap < l->ob_len + sizeof(len) + len) cap *= 2;
            l->ob = realloc(l->ob, cap), l->ob_cap = cap;
        }
    }
    uint8_t *o = l->ob + l->ob_head + l->ob_len;
    memcpy(o, &len, sizeof(len)), memcpy(o + sizeof(len), d, n), memcpy(o + sizeof(len) + n, &tag, sizeof(tag));
    bool was_waiting = l->ob_len != 0;
    l->ob_len += sizeof(len) + len;
    relay_link_flush_locked(l);
    if (l->ob_len != 0 && !was_waiting) (void) !write(l->wake[1], "x", 1); // the reader must poll POLLOUT now
    pthread_mutex_unlock(&l->mtx);
    return (ssize_t) n;
}

static void relay_link_drop_conn(RelayLink *l, const char *why)
{
    pthread_mutex_lock(&l->mtx);
    if (l->conn_fd >= 0) {
        log_warn("milestone logic wire: the engine connection closed (%s); %zu B of forwards were still waiting and are dropped", why, l->ob_len);
        close(l->conn_fd), l->conn_fd = -1;
    }
    l->ob_head = l->ob_len = 0;
    pthread_mutex_unlock(&l->mtx);
    l->ib_len = 0;
}

// The reader thread: accept, read, peel, deliver, flush outbound. `blocked`: a frame is held for a full inbox and reads wait for it.
static void *relay_link_main(void *arg)
{
    RelayLink *l = arg;
    bool blocked = false;
    size_t off = 0; // consumed bytes of ib
    for (;;) {
        struct pollfd p[3] = { { .fd = l->listen_fd, .events = POLLIN }, { .fd = l->wake[0], .events = POLLIN }, { .fd = -1 } };
        pthread_mutex_lock(&l->mtx);
        int cfd = l->conn_fd;
        bool pending = l->ob_len != 0;
        pthread_mutex_unlock(&l->mtx);
        p[2].fd = cfd, p[2].events = (pending ? POLLOUT : 0) | (l->hold || blocked ? 0 : POLLIN);
        poll(p, 3, blocked || l->hold ? 10 : 200);
        if (p[1].revents & POLLIN) { char c[64]; while (read(l->wake[0], c, sizeof(c)) > 0) {} }
        if (p[0].revents & POLLIN) {
            int nfd = accept(l->listen_fd, NULL, NULL);
            if (nfd >= 0) {
                fcntl(nfd, F_SETFL, O_NONBLOCK);
                int one = 1;
                setsockopt(nfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                if (cfd >= 0) relay_link_drop_conn(l, "a second engine connected");
                pthread_mutex_lock(&l->mtx);
                l->conn_fd = cfd = nfd;
                pthread_mutex_unlock(&l->mtx);
                l->ib_len = off = 0, blocked = false;
                log_info("milestone logic wire: the engine connected");
            }
        }
        if (cfd < 0 || cfd != l->conn_fd) continue;
        if (p[2].revents & POLLOUT) {
            pthread_mutex_lock(&l->mtx);
            relay_link_flush_locked(l);
            pthread_mutex_unlock(&l->mtx);
        }
        if (!l->hold && !blocked && (p[2].revents & (POLLIN | POLLHUP | POLLERR))) {
            if (l->ib_cap - l->ib_len < 65536) l->ib = realloc(l->ib, l->ib_cap = l->ib_len + 65536);
            ssize_t n = recv(cfd, l->ib + l->ib_len, l->ib_cap - l->ib_len, MSG_DONTWAIT);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { relay_link_drop_conn(l, n == 0 ? "end of stream" : "read error"); off = 0, blocked = false; continue; }
            if (n > 0) l->ib_len += (size_t) n;
        }
        for (;;) { // peel and deliver the whole frames
            uint32_t len;
            if (l->ib_len - off < sizeof(len)) break;
            memcpy(&len, l->ib + off, sizeof(len));
            if (len < 6 || RELAY_FRAME_MAX < len) { // desynchronised: no way to find the next frame
                log_warn("milestone logic wire: a frame of %u B (limit %d): the stream is out of step, the connection is closed (the engine connects again)", len, RELAY_FRAME_MAX);
                relay_link_drop_conn(l, "bad frame length");
                off = 0, blocked = false;
                break;
            }
            if (l->ib_len - off < sizeof(len) + len) break;
            const uint8_t *f = l->ib + off + sizeof(len);
            int r = relay_deliver(f, len);
            if (r < 0) {
                if (!blocked) log_warn("milestone logic wire: an instance's inbox is full (%zu B): the reads are held (every instance waits, the engine's frames queue on its side), nothing is dropped", relay_inbox_max);
                blocked = true;
                break;
            }
            if (blocked) log_info("milestone logic wire: the inbox has room again: the reads go on"), blocked = false;
            if (r == 0) {
                uint32_t tag = relay_u32(f + len - 4);
                static uint32_t dropped_tag = ~0u;
                if (tag == 0) log_debug("milestone logic port: dropped 0x%X, %u B before the hello (tag 0; the bridge sends its notes again after it)", relay_u16(f), len);
                else if (tag != dropped_tag) log_warn("milestone logic port: dropped 0x%X, %u B: no live instance with tag %u (its datagrams are dropped until one is up)", relay_u16(f), len, tag);
                dropped_tag = tag;
            }
            off += sizeof(len) + len;
        }
        if (off != 0) memmove(l->ib, l->ib + off, l->ib_len - off), l->ib_len -= off, off = 0;
    }
    return NULL;
}

static void relay_reset(GameSrv *srv)
{
    memset(srv->relay.agents, 0, sizeof(srv->relay.agents));
    memset(srv->relay.heroes, 0, sizeof(srv->relay.heroes));
    memset(srv->relay.npcs, 0, sizeof(srv->relay.npcs));
    memset(srv->relay.linked, 0, sizeof(srv->relay.linked));
    memset(srv->relay.streams, 0, sizeof(srv->relay.streams));
    memset(srv->relay.nolink, 0, sizeof(srv->relay.nolink));
    memset(srv->relay.points, 0, sizeof(srv->relay.points));
    memset(srv->relay.items, 0, sizeof(srv->relay.items));
    memset(srv->relay.players, 0, sizeof(srv->relay.players));
    memset(srv->relay.gadgets, 0, sizeof(srv->relay.gadgets));
}

static uint32_t relay_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, sizeof(v)); return v; }
static uint16_t relay_u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, sizeof(v)); return v; }
static float relay_f32(const uint8_t *p) { float v; memcpy(&v, p, sizeof(v)); return v; }

// The player's max energy, its regen (0xA2 43), max health and morale at a load, live's order (log 7: 0x9F 41, 0xA2 43, 0x9F 42, then the player's 0x20):
// the 0x9F 41, 0xA2 43, 0x9F 42 and the 0x9C, each only once the logic gave one. A client never told its regen regenerates nothing.
static void relay_send_own(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    uint32_t props[2][2] = {{AgentProperty_Energy, relay_own_of(srv, conn->player_id, 1)}, {AgentProperty_Health, relay_own_of(srv, conn->player_id, 0)}};
    for (size_t i = 0; i < ARRAY_SIZE(props); ++i) {
        if (props[i][1] == 0) {
            log_warn("rev load: no max %s from the logic yet, 0x9F %u not sent", i == 0 ? "energy" : "health", props[i][0]);
            continue;
        }
        GameSrv_UpdateAgentIntProperty *msg = &GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_PROPERTY_UPDATE_INT)->update_agent_int_property;
        msg->agent_id = agent->agent_id;
        msg->prop_id = props[i][0];
        msg->value = props[i][1];
        GameConnection_SendMessage(conn, &srv->srv_msg, sizeof(*msg));
        if (i == 0 && relay_regen_of(srv, conn->player_id) != 0) {
            GameSrv_UpdateAgentFloatProperty *rg = &GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_PROPERTY_UPDATE_FLOAT)->update_agent_float_property;
            rg->agent_id = agent->agent_id;
            rg->prop_id = AgentProperty_EnergyRegen;
            uint32_t bits = relay_regen_of(srv, conn->player_id);
            memcpy(&rg->value, &bits, sizeof(bits));
            GameConnection_SendMessage(conn, &srv->srv_msg, sizeof(*rg));
        }
    }
    if (relay_own_of(srv, conn->player_id, 2) == 0) {
        log_warn("rev load: no morale from the logic yet, 0x9C not sent");
        return;
    }
    GameSrv_UpdateAgentMorale *msg = &GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_UPDATE_MORALE)->update_agent_morale;
    msg->agent_id = agent->agent_id;
    msg->morale = relay_own_of(srv, conn->player_id, 2);
    GameConnection_SendMessage(conn, &srv->srv_msg, sizeof(*msg));
}

// A load (0x90) waits for the logic's notes: its port opens at Play, ~1.2 s before the load, and the notes come every 0.25 s (run ro1c: in 0.32 s
// ahead, a race). The bridge sends the body's notes first and the 0x9C last, so a morale means the body is in too. None in RELAY_LOAD_HOLD_MS
// (a logic that sends none): today's path, without them. True: hold the load.
#define RELAY_LOAD_HOLD_MS 3000
// milestone: one clock, uint64 ms from sys_get_monotonic_time_ms. A since is read only by the thread that wrote it, so since <= now; a since ahead of now counts as 0 elapsed, never as a wrap.
static uint64_t relay_elapsed(uint64_t now, uint64_t since) { return now >= since ? now - since : 0; }
// milestone: each player's own clock (RelayNote.hold_since, slot 0 for an id past the table); a leaving player's slot is cleared, so the next load of the id starts fresh,
// and a load the notes released starts fresh too.
static bool relay_hold_load(GameSrv *srv, uint64_t now, uint16_t player_id)
{
    uint64_t *since = &srv->relay.note[player_id < ARRAY_SIZE(srv->relay.note) ? player_id : 0].hold_since;
    bool *fresh = &srv->relay.note[player_id < ARRAY_SIZE(srv->relay.note) ? player_id : 0].fresh; // milestone: a morale since THIS load, not any stored one (single-player notes land in slot 0, which stays set after the first load)
    bool *fresh0 = &srv->relay.note[0].fresh;
    if ((*fresh || *fresh0) && relay_own_of(srv, player_id, 2) != 0) return *since = 0, *fresh = *fresh0 = false, false;
    if (*since == 0) *since = now;
    uint64_t held = relay_elapsed(now, *since);
    if (held < RELAY_LOAD_HOLD_MS) return true;
    if (held < RELAY_LOAD_HOLD_MS + 50) log_warn("rev load: no notes from the logic in %d ms, loading without them", RELAY_LOAD_HOLD_MS);
    return false;
}

// Keeps the player's max health, max energy, energy regen and morale from the logic's 0x9F 42, 41, 0xA2 43 and 0x9C, for its target (0: the default
// for every player). True: the agent-0 note, not for the client.
static bool relay_own(GameSrv *srv, const uint8_t *m, uint16_t to)
{
    uint16_t h = relay_u16(m);
    if (h == 0xE9) { // the engine's whole record before any client (to 0): xp, level and skill points for SendPlayerFactions; a later 0xE9 (to a player) is for the client
        if (to >= ARRAY_SIZE(srv->relay.note) || (to != 0 && srv->relay.note[to].loaded)) return false; // to a player that loaded: the client's record
        for (size_t i = 0; i < 15; ++i) srv->relay.note[to].xp[i] = relay_u32(m + 2 + 4 * i);
        srv->relay.note[to].xp_ok = true;
        return true;
    }
    if (h == 0x9F && relay_u32(m + 2) == 36 && relay_u32(m + 6) == 0) { // the player's level, before any client
        if (to >= ARRAY_SIZE(srv->relay.note)) return false;
        srv->relay.note[to].level = relay_u32(m + 10);
        srv->relay.note[to].level_ok = true;
        return true;
    }
    if (h == 0x22 && to < ARRAY_SIZE(srv->relay.note)) { // milestone: the agent this player's client controls at its load (the engine's hero); a batch without one: its own agent
        if (to != 0 && srv->relay.note[to].playing) { // spec: a player in the map: the switch itself, to that client now (relay_check), and its moves follow it (relay_drives_other)
            GmPlayer *p = GameSrv_GetPlayer(srv, to);
            uint32_t a = relay_u32(m + 2);
            if (relay_u32(m + 6) != 1 || (!relay_live(srv, a) && (p == NULL || a != p->agent_id))) { // 1: live's mid-map value (3, the load's, asserted mid-map 11-08); a live agent or the player's own
                log_warn("spec drive: 0x22 {%u, %u} to player %u refused (not a live agent or field not 1)", a, relay_u32(m + 6), to);
                return true;
            }
            srv->relay.note[to].drive = a;
            srv->relay.note[to].drive_ok = true;
            log_info("spec drive: player %u's client controls agent %u", to, a);
            return false;
        }
        srv->relay.note[to].drive_next = relay_u32(m + 2);
        return true;
    }
    if (h == 0x9C && relay_u32(m + 2) == 0 && to < ARRAY_SIZE(srv->relay.note) && !srv->relay.note[to].playing) { // the last note of a batch (the player's morale, agent 0; a hero's 0x9C [90, 100] is not the batch's end, milestone) takes the batch's 0x22, or none; spec: not in the map, where it leaves the drive
        srv->relay.note[to].drive = srv->relay.note[to].drive_next;
        srv->relay.note[to].drive_next = 0;
        srv->relay.note[to].drive_ok = true;
    }
    if (h == 0x37 && relay_u32(m + 2) == 0) { // the player's unused and used attribute points
        if (to >= ARRAY_SIZE(srv->relay.note)) return false;
        srv->relay.note[to].attr[0] = m[6]; // two u8: unused, used
        srv->relay.note[to].attr[1] = m[7];
        srv->relay.note[to].attr_ok = true;
        return true;
    }
    bool morale = h == 0x9C, max = h == 0x9F && (relay_u32(m + 2) == 41 || relay_u32(m + 2) == 42), regen = h == 0xA2 && relay_u32(m + 2) == 43;
    if ((!morale && !max && !regen) || to >= ARRAY_SIZE(srv->relay.note)) return false;
    uint32_t agent = relay_u32(morale ? m + 2 : m + 6), value = relay_u32(morale ? m + 6 : m + 10);
    GmAgent *a = agent == 0 ? NULL : GameSrv_GetAgent(srv, agent);
    if (agent != 0 && (a == NULL || (a->model_id & CHAR_CLASS_BASE_MASK) != CHAR_CLASS_PLAYER_BASE)) return false;
    if (morale) {
        srv->relay.note[to].own[2] = value;
        srv->relay.note[to].fresh = true;
    } else if (regen) {
        srv->relay.note[to].regen = value;
    } else if (relay_u32(m + 2) == 42) {
        srv->relay.note[to].own[0] = value;
        if (a != NULL) a->health_max = value;
    } else {
        srv->relay.note[to].own[1] = value;
        if (a != NULL) a->energy_max = value;
    }
    return agent == 0;
}

// The player's body (playable-roster): the logic's 0xAE [0, npc] note, then that npc's 0x56 and 0x57, kept (not passed on)
// and sent at each load right after the player's 0x20, the 0xAE on the player's agent: no default body first. True: kept.
// milestone: by target like the other notes (RelayNote.body: slot `to`, 0 the default a load without its own body takes).
static bool relay_note_body(GameSrv *srv, const uint8_t *m, size_t n, uint16_t to)
{
    uint16_t h = relay_u16(m);
    int i = h == 0xAE ? 0 : h == 0x56 ? 1 : h == 0x57 ? 2 : -1;
    if (i < 0 || to >= ARRAY_SIZE(srv->relay.note)) return false;
    RelayNote *r = &srv->relay.note[to];
    if (sizeof(r->body[i]) < n) return false;
    if (i == 0 ? relay_u32(m + 2) != 0 : r->body_n[0] == 0 || relay_u32(m + 2) != relay_u32(r->body[0] + 6)) return false;
    memcpy(r->body[i], m, n);
    r->body_n[i] = n;
    return true;
}

static void relay_send_body(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    const RelayNote *r = conn->player_id < ARRAY_SIZE(srv->relay.note) && srv->relay.note[conn->player_id].body_n[0] != 0 ? &srv->relay.note[conn->player_id] : &srv->relay.note[0];
    if (r->body_n[0] == 0 || r->body_n[1] == 0) return; // no body noted: the player's own look
    uint32_t npc = relay_u32(r->body[0] + 6);
    if (npc < ARRAY_SIZE(srv->relay.npcs)) srv->relay.npcs[npc] = true; // F10 for the logic's later 0xAE on it
    for (size_t k = 1; k <= 3; ++k) {
        size_t i = k % 3; // 0x56, 0x57, then the 0xAE
        if (r->body_n[i] == 0) continue;
        memcpy(srv->srv_msg.buffer, r->body[i], r->body_n[i]);
        if (i == 0) memcpy(srv->srv_msg.buffer + 2, &agent->agent_id, sizeof(agent->agent_id));
        GameConnection_SendMessage(conn, &srv->srv_msg, r->body_n[i]);
    }
}

static bool relay_live(GameSrv *srv, uint32_t id)
{
    if (id == 0) return false; // OT's zeroed slot 0 answers to its own id
    return (id < ARRAY_SIZE(srv->relay.agents) && (srv->relay.agents[id] & RELAY_LIVE)) || GameSrv_GetAgent(srv, id) != NULL;
}

// F19 (milestone): a skillbar message (0xDA, 0xD9) is for a player's own agent or one a 0x72 linked in THIS instance. The client's skill-list user is the player (0) or its hero link + 1,
// and no link asserts [GmCtlSkListContext.cpp(574)]. Loud, never the fix: a dropped bar leaves her panel empty, so the log line names the missing link.
static bool relay_has_link(GameSrv *srv, uint32_t id)
{
    if (id < ARRAY_SIZE(srv->relay.linked) && srv->relay.linked[id]) return true;
    for (uint32_t p = 1; p < 0x100; ++p) {
        GmPlayer *player = GameSrv_GetPlayer(srv, p);
        if (player != NULL && player->agent_id == id) return true;
    }
    return false;
}

// A flag point: a place, or both words +inf, the client's own no-flag value (0094767c).
static bool relay_flag(const uint8_t *p)
{
    float x = relay_f32(p), y = relay_f32(p + 4);
    return (isfinite(x) && isfinite(y)) || (isinf(x) && isinf(y) && 0.f < x && 0.f < y);
}

// F14: p is a u32 length, then u16 slots: a name or a text, read by the client with no check of its own. Empty fails it.
static bool relay_coded(const uint8_t *p, uint32_t cap)
{
    uint16_t first;
    memcpy(&first, p + 4, sizeof(first));
    return 0 < relay_u32(p) && relay_u32(p) < cap && 0x100 <= (first & 0x7FFF);
}

static int relay_check(GameSrv *srv, const uint8_t *m)
{
    uint16_t h;
    memcpy(&h, m, sizeof(h));
    uint32_t a = relay_u32(m + 2), b = relay_u32(m + 6); // first and second u32 field of most headers
    switch (h) {
    case 0xE9:
        return 0;
    case 0x22: // agent, u32 1: spec, a mid-map control switch (relay_own passes only a playing player's, checked there)
        return b == 1 ? 0 : 6;
    case 0x9C: // agent, value: milestone round 2: an agent whose skillbar was refused for want of a link has no skill-list user either
        return a < ARRAY_SIZE(srv->relay.nolink) && srv->relay.nolink[a] ? 19 : 0;
    case 0xEF: // two u32 (255, 255), right after every 0xE9 in protocol notes (9 of 9, 6 logs): the record's end marker, say
        return 0;
    case 0x56:
        if (!relay_coded(m + 28, 8)) return 14;
        if (a < ARRAY_SIZE(srv->relay.npcs)) srv->relay.npcs[a] = true;
        return 0;
    case 0x57: // npc, count, files
        return a < ARRAY_SIZE(srv->relay.npcs) && srv->relay.npcs[a] && 0 < b && b <= 8 ? 0 : 10;
    case 0xAE: // agent, npc; 0 clears. Not run with an npc that had no 0x56
        if (!relay_live(srv, a)) return 1;
        return b == 0 || (b < ARRAY_SIZE(srv->relay.npcs) && srv->relay.npcs[b]) ? 0 : 10;
    case 0x5D: case 0x80: // a chat line; a dialog body
        return relay_coded(m + 2, 122) ? 0 : 14;
    case 0x180: // string_16[122] label, u8, u32, u32 ms: the resurrection countdown (protocol notes and 7: 2 s after the death, 10000 ms)
        return relay_coded(m + 2, 122) ? 0 : 14;
    case 0x17E: // its stop, 10 s later and right before the resurrect
        return 0;
    case 0x7E: // u8 kind, string_16[128] label, u32 id (the 0x3B answer), u32
        return relay_coded(m + 3, 128) ? 0 : 14;
    case 0x81: // the speaker: shows the dialog the 0x80s built
        return relay_live(srv, a) ? 0 : 1;
    case 0x20:
        if (m[10] < 1 || 4 < m[10] || relay_f32(m + 47) > relay_f32(m + 39)) return 13; // the client's +0xC, +0x3C, +0x34
        if ((m[10] == 2 || m[10] == 3) && (ARRAY_SIZE(srv->relay.gadgets) <= b || !srv->relay.gadgets[b])) return 27; // a gadget's model is its 0x107 index
        if (m[10] == 4 && (ARRAY_SIZE(srv->relay.items) <= b || !srv->relay.items[b])) return 22; // a ground item's model is its item id
        if ((b >> 28) == 3 && GameSrv_GetPlayer(srv, b & 0xFFFFFFF) == NULL && (ARRAY_SIZE(srv->relay.players) <= (b & 0xFFFFFFF) || !srv->relay.players[b & 0xFFFFFFF])) return 60;
        if (!isfinite(relay_f32(m + 12)) || !isfinite(relay_f32(m + 16))) return 5;
        if (ARRAY_SIZE(srv->relay.agents) <= a || relay_live(srv, a)) return 1;
        srv->relay.agents[a] = RELAY_LIVE;
        return 0;
    case 0x21:
        if (ARRAY_SIZE(srv->relay.agents) <= a || !(srv->relay.agents[a] & RELAY_LIVE)) return 1; // so never the player
        srv->relay.agents[a] = 0;
        return 0;
    case 0x29: case 0x2C:
        if (!relay_live(srv, a)) return 1;
        return isfinite(relay_f32(m + 6)) && isfinite(relay_f32(m + 10)) ? 0 : 5;
    case 0x25: case 0x27: case 0x2A: case 0x2B: case 0x2E: // direction, base speed, destination, speed multiplier, rotation: a live agent, finite numbers (protocol notes's movement set)
        if (!relay_live(srv, a)) return 1;
        if (!(isfinite(relay_f32(m + 6)) && (h == 0x27 || h == 0x2B || isfinite(relay_f32(m + 10)))))
            return 5;
        if (h == 0x2B && a < ARRAY_SIZE(srv->relay.speed))
            srv->relay.speed[a] = relay_f32(m + 6); // F-2 round 4b: a key answer's 0x2B keeps the logic's slow
        return 0;
    case 0x28: case 0x2D:
    case 0x26: case 0x36: case 0x38: case 0x39: case 0x3B: case 0x44: case 0xF0: case 0xB6: // a live agent, then values: 0x26 the 0x20's kind (8 with a foe's death, protocol notes and 3); 0x36-0x3B the level-up's and an attribute spend's; 0x44/0xF0 an effect number removed / initial effects flags; 0xB6 the unlocked professions (bits)
        return relay_live(srv, a) ? 0 : 1;
    case 0xAC: // agent, u8: non-zero sets the client's target, which asserts [0x339] on an agent it lacks
        return relay_live(srv, a) ? 0 : 40;
    case 0x35:
        if (!relay_live(srv, a)) return 1;
        if (relay_f32(m + 6) == 0.f || relay_f32(m + 10) == 0.f) return 2;
        srv->relay.agents[a] |= RELAY_SPEED;
        return 0;
    case 0xA0: // id, agent, target, value
        if ((a == 50 || a == 60) && RELAY_SKILL_MAX < relay_u32(m + 14)) return 7;
        return a == 4 && !(b < ARRAY_SIZE(srv->relay.agents) && (srv->relay.agents[b] & RELAY_SPEED)) ? 2 : 0;
    case 0x9F: // id, agent, value
        if ((a == 46 || a == 49 || a == 58 || a == 59) && RELAY_SKILL_MAX < relay_u32(m + 10)) return 7;
        if (b < ARRAY_SIZE(srv->relay.nolink) && srv->relay.nolink[b]) return 19;
        return b == 0 && (a == 41 || a == 42 || a == 65) ? 3 : 0;
    case 0xA2: case 0xA3:
        if (h == 0xA2 && b < ARRAY_SIZE(srv->relay.nolink) && srv->relay.nolink[b]) return 19;
        switch (a) {
        case 16: case 17: case 18: case 33: case 34: case 43: case 44: case 52: case 53: case 55: case 56: case 63:
            return b == 0 ? 3 : 0;
        }
        return 0;
    case 0xF1:
        return a == 0 ? 3 : 0;
    case 0x5E:
        return (a & 0xF000) != 0 || 7 < m[4] ? 9 : 0; // u16 id, u8 channel
    case 0xA4: // agent, x, y, u16 plane, f32 flight, u32 table row, u32 key, u8 is_attack. An unknown agent asserts [0x9ca]
        if (!relay_live(srv, a)) return 1;
        if (!isfinite(relay_f32(m + 6)) || !isfinite(relay_f32(m + 10)) || !isfinite(relay_f32(m + 16)) || relay_f32(m + 16) <= 0.f) return 5;
        return 0x81C < relay_u32(m + 20) ? 15 : 0; // F15: the row indexes a client table [0x83c]
    case 0xDA: // agent, u32 8, u32 skills[8], u32 8, u32 pvp masks[8], u8 create: the client's skillbar table is made by this alone (0xD9 does nothing for an agent without one); milestone
        if (!relay_live(srv, a)) return 1;
        if (!relay_has_link(srv, a)) return srv->relay.nolink[a] = true, 19;
        if (relay_u32(m + 6) != 8 || relay_u32(m + 42) != 8 || m[78] != 1) return 6;
        for (int i = 0; i < 8; i++) if (RELAY_SKILL_MAX < relay_u32(m + 10 + 4 * i)) return 7;
        return 0;
    case 0xD9: // agent, u8 slot, u16 skill (0 empties the slot), u32 instance
        if (!relay_live(srv, a)) return 1;
        if (!relay_has_link(srv, a)) return srv->relay.nolink[a] = true, 19;
        if (7 < m[6]) return 6;
        return RELAY_SKILL_MAX < relay_u16(m + 7) ? 7 : 0;
    case 0xCF: case 0xD0: // agent (0xCF then u32 n): her adrenaline gained, all lost (live 08:00Z, milestone)
        return relay_live(srv, a) ? 0 : 1;
    case 0x1C: case 0xDE: // u16 skill (0x1C then u8: 0 shows the learned notice): protocol notes's learn tick. The client sets or clears a bit by the id (F7)
        return RELAY_SKILL_MAX < relay_u16(m + 2) ? 7 : 0;
    case 0xDC: // u16 skill, u32 count: a count of 0 asserts [0x466] (F63)
        if (RELAY_SKILL_MAX < relay_u16(m + 2)) return 7;
        return relay_u32(m + 4) == 0 ? 63 : 0;
    case 0xE2: case 0xE3: case 0xE4: case 0xE5: case 0xE6: case 0xD2: case 0x42: // agent, u16 skill, u32 instance; 0xE5 then u32 time; 0xE2 interrupted (protocol notes); 0xD2: an adrenal skill used (live 08:00Z); 0x42: an effect applied (u32 effect number, u32 seconds as f32 bits)
        if (!relay_live(srv, a)) return 1;
        return RELAY_SKILL_MAX < relay_u16(m + 6) ? 7 : 0;
    case 0x74: { // u16 hero, u8 level, two u8, u32 file, u32, two u8, 11 u32, string_16[32] name at m + 61 (the hero's own name, shown on its party row)
        uint16_t hero;
        memcpy(&hero, m + 2, sizeof(hero));
        if (ARRAY_SIZE(srv->relay.heroes) <= hero || 32 < relay_u32(m + 61)) return 16;
        if (relay_u32(m + 7) == 0) return 18; // F18: the party row's hero button loads this file, 0 asserts [0x16f]
        srv->relay.heroes[hero] = true;
        return 0;
    }
    case 0x37: { // agent, u8 unused, u8 used: makes the points record, a second one asserts [0x171]
        uint32_t a = relay_u32(m + 2);
        if (ARRAY_SIZE(srv->relay.agents) <= a || !(srv->relay.agents[a] & RELAY_LIVE)) return 1; // so never the player: OT sent his
        if (srv->relay.points[a]) return 17;
        srv->relay.points[a] = true;
        return 0;
    }
    case 0x72: { // u16 hero, agent, u32, u32 behaviour: a hero with no 0x74 asserts [0xC7]
        uint16_t hero;
        memcpy(&hero, m + 2, sizeof(hero));
        if (ARRAY_SIZE(srv->relay.heroes) <= hero || !srv->relay.heroes[hero] || 2 < relay_u32(m + 12)) return 16;
        if (!relay_live(srv, relay_u32(m + 4))) return 1;
        if (ARRAY_SIZE(srv->relay.points) <= relay_u32(m + 4) || !srv->relay.points[relay_u32(m + 4)]) return 17; // F17: no 0x37 asserts [0xA8]
        if (ARRAY_SIZE(srv->relay.streams) <= relay_u32(m + 8) || !srv->relay.streams[relay_u32(m + 8)]) return 31; // F31 (spec): her inventory id names no stream a 0x144 opened: her K-window tab asserts 'inventory' [ItCliApi 488] (00843c20)
        srv->relay.linked[relay_u32(m + 4)] = true, srv->relay.nolink[relay_u32(m + 4)] = false;
        return 0;
    }
    case 0x144: { // u16 stream, u8 is_hero (spec): a hero's item stream, which her 0x72 names. OT opens its own (1) itself; a second open of one id asserts [0x7da] (00844a20)
        uint16_t stream;
        memcpy(&stream, m + 2, sizeof(stream));
        if (stream <= 1 || m[4] != 1) return 29;
        if (srv->relay.streams[stream]) return 30;
        srv->relay.streams[stream] = true;
        return 0;
    }
    case 0x1C3: { // u16 party, u16 owner (the relay fills both), u16 agent, u8 hero, u8 level
        uint16_t agent;
        memcpy(&agent, m + 6, sizeof(agent));
        return relay_live(srv, agent) ? 0 : 1;
    }
    case 0x9B: // agent, string_16[32] name (AGENT_UPDATE_NPC_NAME: a mercenary hero is named by its agent in an explorable): a live agent, a coded name as 0x1C0's
        if (!relay_live(srv, a)) return 1;
        return relay_coded(m + 6, 32) ? 0 : 14;
    case 0x1C0: // u16 party (the relay fills it), u16 agent, string_16[20] name, u8 profession, u8 level (00857620: an unknown party or agent is ignored)
        if (!relay_live(srv, relay_u16(m + 4))) return 1;
        return relay_coded(m + 6, 20) ? 0 : 14; // the name as 0x49's and 0x4C's
    case 0x1C4: // u16 party, u16 owner (the relay fills both), u16 agent: a hero row leaves, on a live agent (a hero row's 0x1C3 is removed by this, not by 0x1C1)
        return relay_live(srv, relay_u16(m + 6)) ? 0 : 1;
    case 0x1C1: // u16 party (the relay fills it), u16 agent: a henchman's party row, on a live agent
        return relay_live(srv, relay_u16(m + 4)) ? 0 : 1;
    case 0x140: // u16 stream, u32 gold: OT 1, the stream its 0x144 opens (live's is 2: [2, n] here asserts 'inventory', runs hn1-hn4)
        return relay_u16(m + 2) == 1 ? 0 : 67;
    case 0x62: // agent, u32 behaviour, the client's own bound on 0x15
        if (!relay_live(srv, a)) return 1;
        return 2 < b ? 16 : 0;
    case 0x63: // hero, target, 0 for none (not run)
        return relay_live(srv, a) && (b == 0 || relay_live(srv, b)) ? 0 : 1;
    case 0x66: // agent, flag, u16
        if (!relay_live(srv, a)) return 1;
        return relay_flag(m + 6) ? 0 : 5;
    case 0x67: // flag, u16
        return relay_flag(m + 2) ? 0 : 5;
    case 0x107: // index, file id, flags, u8 scale, string_16[32]. File id 0 asserts [0x16f]; the name is held to F14 until a run shows empty is safe
        if (ARRAY_SIZE(srv->relay.gadgets) <= a || b == 0 || !relay_coded(m + 15, 32)) return 27;
        srv->relay.gadgets[a] = true;
        return 0;
    case 0x59: // player, agent, appearance, u8, two u32, u32 name length at 23, 32 u16. The client's player table asserts [0x24b] past it (F60)
        if (ARRAY_SIZE(srv->relay.players) <= a || GameSrv_GetPlayer(srv, a) != NULL || relay_u32(m + 23) == 0 || 32 < relay_u32(m + 23)) return 60;
        srv->relay.players[a] = true;
        return 0;
    case 0x6E: // agent, then nine worn item ids: each one's 0x161 first (F24)
        if (!relay_live(srv, a)) return 1;
        for (int k = 1; k < 10; ++k) {
            uint32_t it = relay_u32(m + 2 + 4 * k);
            if (it != 0 && (ARRAY_SIZE(srv->relay.items) <= it || !srv->relay.items[it])) return 24;
        }
        return 0;
    case 0x161: // item, file id, u32 n_name at 33, u32 n_modifiers at 165. File id 0 asserts [0x98d]; spec: up to the 64 modifiers it holds (a kit's tool is its modifier 0x25E: none asserts on its use, InvBag.cpp 576). 0x15F stays off the list: no detail, the first draw asserts [0x3ed] (F26)
        if (ARRAY_SIZE(srv->relay.items) <= a || b == 0 || 64 < relay_u32(m + 33) || 64 < relay_u32(m + 165)) return 22;
        srv->relay.items[a] = true;
        return 0;
    case 0x115: // gadget, state (protocol notes's chest: 0, then 35 and 97 on open)
        return relay_live(srv, a) ? 0 : 1;
    case 0x168: // u16 item agent, u16 the gadget it drops from
        return relay_live(srv, relay_u16(m + 4)) ? 0 : 1;
    case 0x135: // item, u16 owner agent, u32 (protocol notes: 608.0f): a drop's owner, after its 0x161 and before its 0x20 (milestone)
        if (ARRAY_SIZE(srv->relay.items) <= a || !srv->relay.items[a]) return 23;
        return relay_live(srv, relay_u16(m + 6)) ? 0 : 1;
    case 0x15A: // item, u8 (protocol notes: 1 or 2): an item's class mark, after its 0x161 (milestone)
        return ARRAY_SIZE(srv->relay.items) <= a || !srv->relay.items[a] ? 23 : 0;
    case 0x159: // item, u16 picker: before the item's 0x13E
        if (ARRAY_SIZE(srv->relay.items) <= a || !srv->relay.items[a]) return 23;
        return relay_live(srv, relay_u16(m + 6)) ? 0 : 1;
    case 0x49: // quest, marker, u16 plane, u16 map, log_state, then location, name, npc (GWCA's GW::Quest) as string_16[8], u16 map (quest-log step A)
        return relay_coded(m + 22, 8) && relay_coded(m + 42, 8) && relay_coded(m + 62, 8) ? 0 : 14;
    case 0x4C: // quest, then description and objectives as string_16[128]
        return relay_coded(m + 6, 128) && relay_coded(m + 266, 128) ? 0 : 14;
    case 0x4A: case 0x4D: case 0x52: // a quest's REWARD pick, protocol notes's tick (quest-log step B): ids and a point, no strings
    case 0x51: case 0x53: // quest, marker, u16 plane, u16 map: a step's and a load's marker (protocol notes, milestone)
        return 0;
    case 0xB0: case 0xB1: // u16 player, u8 party size / u16 party leader (protocol notes: the player's own pair at each load, then a size on each change); no assert rule in the ledger
        return 0;
    case 0x50: // quest, log_state, then location, name, npc as string_16[8], u16 map: a load's held quest (protocol notes, milestone)
        return relay_coded(m + 10, 8) && relay_coded(m + 30, 8) && relay_coded(m + 50, 8) ? 0 : 14;
    case 0x54: // quest, then the objective as string_16[128]: a step (protocol notes, milestone)
        return relay_coded(m + 6, 128) ? 0 : 14;
    case 0xB7: case 0xA6: // agent, u8 primary, u8 secondary (0xB7 then u8 pvp): protocol notes's secondary pick; the client indexes its profession tables by them
        if (!relay_live(srv, a)) return 1;
        return 10 < m[6] || 10 < m[7] ? 68 : 0;
    case 0xDB: // u32 count, 128 u32: the unlocked skills' bits, the count in words (OT's own at load fills the same buffer)
        return 128 < a ? 69 : 0;
    case 0xEE: // index into 0xE9's 15 fields, delta (F8)
        return a <= 14 ? 0 : 8;
    case 0x14D: // u16 stream, u32 item: a used-up item leaves a bag; relay_route holds the rule (the owner's backpack has it: F23, F66)
        return 0;
    case 0x169: // B9 (GUESS, reference 00845a10): u8, u32 item: an upgrade over an occupied slot asks to confirm. One player's (F66)
        return ARRAY_SIZE(srv->relay.items) <= relay_u32(m + 3) ? 22 : 0;
    case 0x16A: // B9 (GUESS, the shape of salvage's 0x163): u16 session, u32 item, then a list of ids (OT's packer refuses more than 3). One player's (F66)
        return ARRAY_SIZE(srv->relay.items) <= relay_u32(m + 4) ? 22 : 0;
    case 0x16B: // B9 (GUESS, by its place beside salvage's 0x164): the upgrade session ends. One player's (F66)
        return 0;
    case 0x163: // spec (msgdefs 0355): u16 session, u32 item, then the upgrade ids (OT's packer refuses more than 3). One player's (F66)
        return ARRAY_SIZE(srv->relay.items) <= relay_u32(m + 4) ? 22 : 0;
    case 0x164: case 0x165: case 0x166: case 0x167: // spec: the salvage session's cancel, done, success, [u8] kept. One player's (F66)
        return 0;
    case 0xC3: case 0xCA: case 0x85: case 0xCC: case 0xC6: case 0xF9: // B10 O2: the merchant window opens [type, u32], its list ends, done, refused; the prices. One player's (F66); spec: 0xCA [type, f32] opens a list window (008125b0)
        return 0;
    case 0xC4: // B10 O2: the window's owner, an agent the client has
        return relay_live(srv, a) ? 0 : 1;
    case 0xE0: // B10 L2: u8 list, u32 count, the skills of the skill-list window: each within the client's table (F7). One player's (F66)
        for (uint32_t k = 0; k < relay_u32(m + 3) && k < 16; ++k) {
            if (RELAY_SKILL_MAX < relay_u32(m + 7 + 4 * k)) return 7;
        }
        return 0;
    case 0xE1: // B10 L2: the skill-list window shows its lists [kind]. One player's (F66)
        return 0;
    case 0xD7: // spec: u32 count, the skills of the capture dialog (0080fdc0, DlgSkillCapture): each within the client's table (F7). One player's (F66)
        for (uint32_t k = 0; k < a && k < 8; ++k) {
            if (RELAY_SKILL_MAX < relay_u32(m + 6 + 4 * k)) return 7;
        }
        return 0;
    case 0xD8: // spec fix (client study): u32 count 1..4, the capture dialog's boss agents (0091dd40 -> 00812950, world+0x2c block +0x34, count +0x3c); 0xD4 asserts
        // createParam.bossCount on 0 (0050e6c0, capture dialog), F70; each a living agent (0080b530 asserts on another kind), F1. One player's (F66)
        if (a == 0 || 4 < a) return 70;
        for (uint32_t k = 0; k < a; ++k) {
            if (!relay_live(srv, relay_u32(m + 6 + 4 * k))) return 1;
        }
        return 0;
    case 0xD4: case 0xD5: // spec: the capture dialog opens from its list (00812900), closes (00812990). One player's (F66)
        return 0;
    case 0xCB: // spec: u8 type: the merchant-kind page opens from the world's list (00812630); only the trainer's page, 10 (VnLearnSkill). One player's (F66)
        return m[2] == 10 ? 0 : 28; // F28: no other type (the merchant's own opener is 0xCA, spec)
    case 0x84: // B10 O2: u32 count, the ids of the items on sale: each one's 0x161 first (F22)
        for (uint32_t k = 0; k < a && k < 16; ++k) {
            uint32_t it = relay_u32(m + 6 + 4 * k);
            if (ARRAY_SIZE(srv->relay.items) <= it || !srv->relay.items[it]) return 22;
        }
        return 0;
    case 0x13E: { // u16 stream, u32 item, then bag and slot, which the relay fills. A second landing asserts (F23)
        uint32_t item = relay_u32(m + 4);
        if (ARRAY_SIZE(srv->relay.items) <= item || !srv->relay.items[item]) return 23;
        srv->relay.items[item] = false;
        return 0;
    }
    }
    return 0; // pass-through any size-valid (F12) StoC opcode; explicit crash-rule cases above still enforce safety
}

static int relay_free_slot(GmBag *bag)
{
    for (int slot = 0; slot < bag->slot_count; ++slot) {
        if (bag->items[slot] == 0) return slot;
    }
    return -1;
}

static void relay_item_to(GameSrv *srv, uint32_t item, GmBag *bag, uint8_t slot)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_ITEM_CHANGE_LOCATION);
    GameSrv_ItemMoveToLocation *msg = &buffer->item_move_to_location;
    msg->stream_id = 1;
    msg->item_id = item;
    msg->bag_id = bag->bag_id;
    msg->slot = slot;
    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
    bag->items[slot] = item;
}

// The client's 0x30: the item goes in her hand, the one there to the first free backpack slot, then 0x6E. All of it comes
// from OT's bags, which hold the logic's ids too (OT skips an id it has no record of), so F23 and F24 hold by construction.
static void relay_equip(GameSrv *srv, uint16_t player_id, uint32_t item)
{
    GmPlayer *player = GameSrv_GetPlayer(srv, player_id);
    GmAgent *agent = player != NULL ? GameSrv_GetAgent(srv, player->agent_id) : NULL;
    GmBag *from;
    uint8_t at;
    if (agent == NULL || item == 0 || !GmBag_FindItem(&player->bags, item, &from, &at)) {
        log_warn("rev equip %u: not in a bag", item);
        return;
    }
    GmBag *hand = &player->bags.equipped_items;
    uint32_t old = hand->items[EquippedItemSlot_Weapon];
    int room = relay_free_slot(&player->bags.backpack);
    if (old != 0 && room < 0) {
        log_warn("rev equip %u: no free slot", item);
        return;
    }
    log_info("rev equip %u from slot %u, %u to slot %d", item, at, old, room);
    if (old != 0) relay_item_to(srv, old, &player->bags.backpack, (uint8_t) room);
    from->items[at] = 0;
    relay_item_to(srv, item, hand, EquippedItemSlot_Weapon);
    GameSrv_BroadcastUpdateAgentVisualEquipment(srv, agent, &player->bags);
}
