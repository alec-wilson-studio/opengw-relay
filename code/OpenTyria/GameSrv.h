#pragma once

typedef struct GameConnection {
    uintptr_t     token;
    IoSource      source;
    array_uint8_t incoming;
    array_uint8_t outgoing;
    bool          writable;
    arc4_context  cipher_enc;
    arc4_context  cipher_dec;
    uint16_t      player_id;
} GameConnection;

typedef struct GameConnMap {
    uintptr_t      key;
    GameConnection value;
} GameConnMap;

typedef struct GamePlayerMsg {
    uint16_t   player_id;
    GameCliMsg msg;
} GamePlayerMsg;
typedef array(GamePlayerMsg) GamePlayerMsgArray;

bool GmDistrict_Equal(GmDistrict left, GmDistrict right)
{
    assert(left.district_number != 0 && right.district_number != 0);
    return left.map_id == right.map_id &&
           left.region == right.region &&
           left.language == right.language &&
           left.map_type == right.map_type &&
           left.district_number == right.district_number;
}

bool GmDistrict_IsCompatible(GmDistrict left, GmDistrict right)
{
    return left.map_id == right.map_id &&
           left.region == right.region &&
           left.language == right.language &&
           left.map_type == right.map_type &&
           (right.district_number == 0 || left.district_number == right.district_number);
}

typedef struct GameSrvSetupParams {
    uint32_t   server_id;
    GmDistrict district;
    SocketAddr ctrl_srv_addr;
} GameSrvSetupParams;

// milestone: the relay's state, ONE PER INSTANCE (a GameSrv, one thread): every id below (player, agent, npc, item) is the instance's own, so a process-wide table let a
// second instance read the first one's slot (the 162 hang). Only the owning thread touches it.
typedef struct RelayArrival { GmUuid char_id; Vec2f pos; } RelayArrival;
typedef struct RelayNote { uint32_t xp[15], level, attr[2]; uint32_t drive, drive_next; uint64_t hold_since, tail_since; uint32_t own[3], regen; bool fresh; bool xp_ok, level_ok, attr_ok, drive_ok, loaded, playing; uint8_t body[3][64]; size_t body_n[3]; } RelayNote; // drive: milestone, the agent the logic says this player's client controls (its 0x22 note, taken at the batch's 0x9C; spec: or the mid-map 0x22 it sent), 0 = its own; playing: the load's tail went out (its 0x22), so a 0x22 from the logic is a mid-map switch; body: the 0xAE, 0x56, 0x57 notes (RelayCheck.c relay_note_body)
// milestone: the datagrams the logic port's one reader routed to this instance by the tag, without it; popped and routed by the instance's own thread. A growable byte FIFO of
// [u16 length][datagram]: a load frame sends 130-175 datagrams and the reader drains the socket before the owner pops, so no fixed count. Capped (RELAY_INBOX_MAX) and loud past it.
#define RELAY_INBOX_MAX (4u << 20)
typedef struct RelayInbox { pthread_mutex_t mtx; uint8_t *buf; size_t cap, head, len; } RelayInbox;
typedef struct RelayState {
    uint8_t      agents[0x10000];  // by agent id: the logic's, from 100 up. The player's is OT's own, 1..63.
    bool         heroes[0x100];    // by hero id: 0x74 went out (F16)
    bool         npcs[0x10000];    // by npc id: 0x56 went out (F10)
    float        speed[0x10000];   // by agent id: the logic's last 0x2B multiplier for it (a slow), 0 = none; the key answers' 0x2B carries it (F-2 round 4b)
    bool         keyed[0x10000];   // by agent id: a key answer's 0x2B left the client walking it under its speed (a backpedal or strafe); a click's 0x29 resets it (F-2 round 4c)
    bool         nolink[0x10000];  // by agent id: a skillbar (0xDA) was refused for it (F19); its 0x9C/0x9F/0xA2 and 0xD9 are refused too until a 0x72 links it
    bool         streams[0x10000]; // by item stream id: a 0x144 opened it in THIS instance (spec, F29-F31); the client empties its streams at each load
    bool         linked[0x10000];  // by agent id: a 0x72 went out for it in THIS instance (F19): the client maps a skill-list user by the hero link and asserts [GmCtlSkListContext.cpp(574)] on a skillbar for an agent with none
    bool         points[0x10000];  // by agent id: 0x37 went out (F17). Kept past 0x21: a second record asserts
    bool         items[0x10000];   // by item id: 0x161 went out, not in a bag yet (F22). The logic's ids sit above OT's
    bool         gadgets[0x10000]; // by index: 0x107 went out (F27)
    bool         players[0x100];   // by player id: the logic's 0x59 went out (F60), the ally's
    RelayNote    note[0x100];      // milestone's store, by player id, slot 0 the default. own: relay_own's health, energy, morale; regen: the float bits of the energy regen (0xA2 43, 0 = none noted); fresh: a morale note (0x9C) arrived since its last load (the load hold waits for one, then clears it); tail_since: a load whose tail waits for the driven agent's 0x20, since when (ms)
    RelayArrival arrival[16];      // milestone: one per character
    RelayInbox   inbox;
} RelayState;

typedef struct GameSrv {
    Thread                   thread;
    uint32_t                 server_id;
    GmDistrict               district;
    GmMapConfig             *map_static_config;
    Iocp                     iocp;
    Database                 database;
    FileArchive              archive;
    CtrlConnection           ctrl_conn;
    bool                     quit_signaled;
    GameConnMap             *connections;
    array_uintptr_t          connections_with_event;
    array_uintptr_t          connections_to_remove;
    ArrayEvent               events;
    Mutex                    mtx;
    GmPlayerArray            players;
    GamePlayerMsgArray       messages;
    int32_t                  current_instance_time;
    int64_t                  creation_instance_time;
    int64_t                  current_frame_time;
    int64_t                  last_ping_request;
    int16_t                  next_bag_id;
    GmItemArray              items;
    GmAgentArray             agents;
    GmPartyArray             parties;
    mbedtls_chacha20_context random;
    GameSrvMsg               srv_msg;
    int64_t                  last_world_tick;
    bool                     world_frozen; // milestone: the logic holds the clock (its 0x1E [0]): no 0x1E and no tick until its 0x1E [n]
    array_uint16_t           text_builder;
    GmMapContext             map_context;
    RelayState               relay;
} GameSrv;
typedef array(GameSrv *) GameSrvArray;

int  GameSrv_Setup(GameSrv *srv, GameSrvSetupParams params);
void GameSrv_Free(GameSrv *srv);
int  GameSrv_Start(GameSrv *srv);
bool GameSrv_RelayLogicStart(void);
