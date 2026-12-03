#pragma once

bool slice_u16_equals_ascii_lit(slice_uint16_t s1, const char *s2, size_t len)
{
    if (s1.len != len) {
        return false;
    }

    for (size_t idx = 0; idx < s1.len; ++idx) {
        if (s1.ptr[idx] != (uint16_t) s2[idx]) {
            return false;
        }
    }

    return true;
}

GameSrvMsg* GameSrv_BuildChatMessageCoreMsg(GameSrv *srv, slice_uint16_t data, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_CHAT_MESSAGE_CORE);
    GameSrv_ChatMessageCore *msg = &buffer->chat_message_core;

    assert(data.len <= ARRAY_SIZE(msg->msg_buf));
    if (ARRAY_SIZE(msg->msg_buf) < data.len) {
        log_error(
            "This function should be called with at most %u codepoints, but %u were given",
            ARRAY_SIZE(msg->msg_buf),
            data.len
        );
        return NULL;
    }

    msg->msg_len = (uint16_t) data.len;
    memcpy_u16(msg->msg_buf, data.ptr, msg->msg_len);
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendChatMessageCore(GameSrv *srv, GameConnection *conn, slice_uint16_t data)
{
    size_t count = (data.len + (CHAT_MESSAGE_FRAGMENT_MAX_LENGTH - 1)) / CHAT_MESSAGE_FRAGMENT_MAX_LENGTH;
    for (size_t idx = 0; idx < count; ++idx) {
        size_t offset = idx * CHAT_MESSAGE_FRAGMENT_MAX_LENGTH;
        slice_uint16_t frag;
        frag.ptr = data.ptr + offset;
        frag.len = min_size_t(data.len - offset, CHAT_MESSAGE_FRAGMENT_MAX_LENGTH);

        size_t size = 0;
        GameSrvMsg *buffer = GameSrv_BuildChatMessageCoreMsg(srv, frag, &size);
        if (buffer == NULL)
            return;
        GameConnection_SendMessage(conn, buffer, size);
    }
}

void GameSrv_BroadcastChatMessageCore(GameSrv *srv, slice_uint16_t data)
{
    size_t count = (data.len + (CHAT_MESSAGE_FRAGMENT_MAX_LENGTH - 1)) / CHAT_MESSAGE_FRAGMENT_MAX_LENGTH;
    for (size_t idx = 0; idx < count; ++idx) {
        size_t offset = idx * CHAT_MESSAGE_FRAGMENT_MAX_LENGTH;
        slice_uint16_t frag;
        frag.ptr = data.ptr + offset;
        frag.len = min_size_t(data.len - offset, CHAT_MESSAGE_FRAGMENT_MAX_LENGTH);

        size_t size = 0;
        GameSrvMsg *buffer = GameSrv_BuildChatMessageCoreMsg(srv, frag, &size);
        if (buffer == NULL)
            return;
        GameSrv_BroadcastMessage(srv, buffer, size);
    }
}

GameSrvMsg* GameSrv_BuildChatMessageLocalMsg(GameSrv *srv, uint16_t player_id_of_sender, Channel channel, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_CHAT_MESSAGE_LOCAL);
    GameSrv_ChatMessageLocal *msg = &buffer->chat_message_local;
    msg->player_id_of_sender = player_id_of_sender;
    msg->channel = channel;
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendChatMessageLocal(GameSrv *srv, GameConnection *conn, uint16_t player_id_of_sender, Channel channel)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildChatMessageLocalMsg(srv, player_id_of_sender, channel, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastChatMessageLocal(GameSrv *srv, uint16_t player_id_of_sender, Channel channel)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildChatMessageLocalMsg(srv, player_id_of_sender, channel, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

GameSrvMsg* GameSrv_BuildChatMessageServerMsg(GameSrv *srv, Channel channel, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_CHAT_MESSAGE_SERVER);
    GameSrv_ChatMessageServer *msg = &buffer->chat_message_server;
    msg->channel = channel;
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendChatMessageServer(GameSrv *srv, GameConnection *conn, Channel channel)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildChatMessageServerMsg(srv, channel, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastChatMessageServer(GameSrv *srv, Channel channel)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildChatMessageServerMsg(srv, channel, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

// milestone: the commands a player types that the logic answers, ONE list (rule 3): the word, the code the logic reads (GameSrv.c relay_build_command), and whether the word takes an argument
// (/drive <name>; a bare /drive is the clear; /knob <id> <value>). /dev stays out of GW chat (a dev menu verb, not a player's). A word not here falls through to /stuck and the ignored line.
typedef struct PlayerCommand {
    const char *word;
    uint8_t     code;
    bool        takes_arg;
} PlayerCommand;

static const PlayerCommand PLAYER_COMMANDS[] = {
    {"pause", 1, false},
    {"drive", 2, true},
    {"knob", 3, true}, // milestone: /knob <id> <value>, the host turns a setting in game (the logic checks and answers)
    {"warp", 4, true}, // /warp [n]: warp list / jump handled by the logic (code 4)
    {"ogw", 5, true},  // P1.2: generic extensible command /ogw <subcmd> [args] forwarded intact to the logic (code 5)
};

#define PLAYER_CMD_GENERIC_CODE 5
#define EXTRA_PLAYER_COMMANDS_MAX 64
#define EXTRA_PLAYER_CMD_WORD_MAX 32

typedef struct ExtraPlayerCommand {
    char    word[EXTRA_PLAYER_CMD_WORD_MAX];
    uint8_t code;
    bool    takes_arg;
    bool    prepend_word;
} ExtraPlayerCommand;

static ExtraPlayerCommand EXTRA_PLAYER_COMMANDS[EXTRA_PLAYER_COMMANDS_MAX];
static size_t EXTRA_PLAYER_COMMANDS_COUNT = 0;

static bool player_command_exists(const char *word)
{
    for (size_t i = 0; i < sizeof(PLAYER_COMMANDS) / sizeof(PLAYER_COMMANDS[0]); ++i) {
        if (strcmp(PLAYER_COMMANDS[i].word, word) == 0) {
            return true;
        }
    }
    for (size_t i = 0; i < EXTRA_PLAYER_COMMANDS_COUNT; ++i) {
        if (strcmp(EXTRA_PLAYER_COMMANDS[i].word, word) == 0) {
            return true;
        }
    }
    return false;
}

// P1.2: optional commands.txt beside the binary so new slash commands can be forwarded without recompiling C.
// Line syntax (# comments and blank lines ignored):
//   <word>                     -> forwarded as code 5 with "<word>[ <args>]" intact
//   <word> <code> [takes_arg]  -> forwarded as <code> (1..255), takes_arg defaults to 1 (0 or 1)
// Returns -1 if the file could not be opened, else the number of commands loaded (>= 0).
int GameSrv_LoadPlayerCommandsFile(const char *path)
{
    EXTRA_PLAYER_COMMANDS_COUNT = 0;
    if (path == NULL || path[0] == '\0') {
        return -1;
    }

    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    char line[256];
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strchr(line, '\n') == NULL && !feof(fp)) {
            int ch;
            while ((ch = fgetc(fp)) != EOF && ch != '\n') {}
            log_warn("P1.2: skipping overlong line (>255 B) in %s", path);
            continue;
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') {
            ++p;
        }
        if (*p == '\0' || *p == '\n' || *p == '\r' || *p == '#') {
            continue;
        }
        if (EXTRA_PLAYER_COMMANDS_COUNT >= EXTRA_PLAYER_COMMANDS_MAX) {
            log_warn("P1.2: extra player command cap (%d) reached in %s", EXTRA_PLAYER_COMMANDS_MAX, path);
            break;
        }

        char word[EXTRA_PLAYER_CMD_WORD_MAX + 2];
        char tok2[32] = {0};
        char tok3[32] = {0};
        char extra[8] = {0};
        int n = sscanf(p, "%32s %31s %31s %7s", word, tok2, tok3, extra);
        if (n < 1 || word[0] == '\0' || word[0] == '#') {
            continue;
        }
        size_t wlen = strlen(word);
        if (wlen >= EXTRA_PLAYER_CMD_WORD_MAX) {
            log_warn("P1.2: skipping overlong command word in %s", path);
            continue;
        }
        if (n >= 2 && tok2[0] == '#') {
            n = 1;
        } else if (n >= 3 && tok3[0] == '#') {
            n = 2;
        } else if (n >= 4 && extra[0] != '#') {
            log_warn("P1.2: ignoring malformed command line for '%s' in %s", word, path);
            continue;
        }
        if (player_command_exists(word)) {
            continue;
        }

        ExtraPlayerCommand *dst = &EXTRA_PLAYER_COMMANDS[EXTRA_PLAYER_COMMANDS_COUNT];
        memcpy(dst->word, word, wlen + 1);
        if (n == 1) {
            dst->code = PLAYER_CMD_GENERIC_CODE;
            dst->takes_arg = true;
            dst->prepend_word = true;
        } else {
            char *end2 = NULL;
            unsigned long code = strtoul(tok2, &end2, 10);
            if (end2 == tok2 || *end2 != '\0' || code == 0 || code > 255) {
                log_warn("P1.2: ignoring invalid code '%s' for '%s' in %s", tok2, word, path);
                continue;
            }
            bool takes_arg = true;
            if (n >= 3) {
                char *end3 = NULL;
                unsigned long takes = strtoul(tok3, &end3, 10);
                if (end3 == tok3 || *end3 != '\0') {
                    log_warn("P1.2: ignoring invalid takes_arg '%s' for '%s' in %s", tok3, word, path);
                    continue;
                }
                takes_arg = (takes != 0);
            }
            dst->code = (uint8_t) code;
            dst->takes_arg = takes_arg;
            dst->prepend_word = false;
        }
        ++EXTRA_PLAYER_COMMANDS_COUNT;
    }

    fclose(fp);
    if (EXTRA_PLAYER_COMMANDS_COUNT > 0) {
        log_info("P1.2: loaded %zu extra player commands from %s", EXTRA_PLAYER_COMMANDS_COUNT, path);
    }
    return (int) EXTRA_PLAYER_COMMANDS_COUNT;
}

void GameSrv_LoadPlayerCommandsBesideBinary(const char *argv0)
{
    char exe_path[4096] = {0};
#if PLATFORM_LINUX
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len > 0 && (size_t) len < sizeof(exe_path) - 1) {
        exe_path[len] = '\0';
    } else {
        exe_path[0] = '\0';
    }
#endif
    if (exe_path[0] == '\0' && argv0 != NULL && strlen(argv0) < sizeof(exe_path)) {
        strcpy(exe_path, argv0);
    }

    if (exe_path[0] != '\0') {
        char *slash = strrchr(exe_path, '/');
#if PLATFORM_WINDOWS
        char *bslash = strrchr(exe_path, '\\');
        if (bslash != NULL && (slash == NULL || bslash > slash)) {
            slash = bslash;
        }
#endif
        if (slash != NULL) {
            char cfg_path[4128];
            size_t dir_len = (size_t) (slash - exe_path);
            if (dir_len + sizeof("/commands.txt") <= sizeof(cfg_path)) {
                memcpy(cfg_path, exe_path, dir_len);
                memcpy(cfg_path + dir_len, "/commands.txt", sizeof("/commands.txt"));
                if (GameSrv_LoadPlayerCommandsFile(cfg_path) >= 0) {
                    return;
                }
            }
        }
    }

    GameSrv_LoadPlayerCommandsFile("commands.txt");
}

// The command a chat line (after its slash) names: its code and its argument (ascii, the text after one space, at most PLAYER_CMD_ARG_MAX bytes), or -1.
int GameSrv_ParsePlayerCommand(slice_uint16_t msg, char *arg, size_t *arg_len)
{
    for (size_t i = 0; i < sizeof(PLAYER_COMMANDS) / sizeof(PLAYER_COMMANDS[0]); ++i) {
        const PlayerCommand *c = &PLAYER_COMMANDS[i];
        size_t w = strlen(c->word);
        if (msg.len < w || !slice_u16_equals_ascii_lit((slice_uint16_t){.ptr = msg.ptr, .len = w}, c->word, w)) {
            continue;
        }
        *arg_len = 0;
        if (msg.len == w) {
            return c->code;
        }
        if (!c->takes_arg || msg.ptr[w] != ' ') {
            continue;
        }
        for (size_t k = w + 1; k < msg.len && *arg_len < PLAYER_CMD_ARG_MAX; ++k) {
            arg[(*arg_len)++] = msg.ptr[k] < 0x80 ? (char) msg.ptr[k] : '?';
        }
        return c->code;
    }

    for (size_t i = 0; i < EXTRA_PLAYER_COMMANDS_COUNT; ++i) {
        const ExtraPlayerCommand *c = &EXTRA_PLAYER_COMMANDS[i];
        size_t w = strlen(c->word);
        if (msg.len < w || !slice_u16_equals_ascii_lit((slice_uint16_t){.ptr = msg.ptr, .len = w}, c->word, w)) {
            continue;
        }
        *arg_len = 0;
        if (msg.len == w) {
            if (c->prepend_word) {
                for (size_t k = 0; k < w && *arg_len < PLAYER_CMD_ARG_MAX; ++k) {
                    arg[(*arg_len)++] = c->word[k];
                }
            }
            return c->code;
        }
        if (!c->takes_arg || msg.ptr[w] != ' ') {
            continue;
        }
        size_t start = c->prepend_word ? 0 : (w + 1);
        for (size_t k = start; k < msg.len && *arg_len < PLAYER_CMD_ARG_MAX; ++k) {
            arg[(*arg_len)++] = msg.ptr[k] < 0x80 ? (char) msg.ptr[k] : '?';
        }
        return c->code;
    }

    return -1;
}

int GameSrv_HandleChatCommand(GameSrv *srv, uint16_t player_id, slice_uint16_t msg)
{
    char arg[PLAYER_CMD_ARG_MAX];
    size_t arg_len = 0;
    int code = GameSrv_ParsePlayerCommand(msg, arg, &arg_len);
    if (code >= 0) { // the logic decides (who may pause, whom to drive) and answers with its own messages
        GameSrv_ForwardPlayerCommand(srv, player_id, (uint8_t) code, arg, arg_len);
    } else if (slice_u16_equals_ascii_lit(msg, "stuck", sizeof("stuck") - 1)) {
        GmAgent *agent;
        if ((agent = GameSrv_GetAgentByPlayerId(srv, player_id)) != NULL) {
            GameSrv_WorldTick(srv);
            GameSrv_CancelAgentMovement(agent);
            GameSrv_BroadcastAgentPosition(srv, agent);
        } else {
            log_error("Player id %u doesn't have an agent", player_id);
        }
    } else { // milestone: no reply (a line on camera). The client sent a slash line every 30 s (rh1: 40 in 20 minutes) and each got a 0x5D to the world and a 0x5E, a green "Unknown command" on screen
        char text[25] = {0};
        for (size_t i = 0; i < msg.len && i < sizeof(text) - 1; ++i) {
            text[i] = msg.ptr[i] < 0x80 ? (char) msg.ptr[i] : '?';
        }
        log_info("rev chat command /%s (%zu chars) ignored, player %u", text, msg.len, player_id);
    }

    return ERR_OK;
}

int GameSrv_HandleLocalMessage(GameSrv *srv, uint16_t player_id, Channel channel, slice_uint16_t msg)
{
    int err;
    if ((err = GmText_ValidateUserMessage(msg)) != 0) {
        log_warn("User %u sent an invalid message", player_id);
        return err;
    }

    array_uint16_t *builder = GameSrv_GetTextBuilder(srv);
    GmText_BuildLiteral(builder, msg);

    msg.ptr = builder->ptr;
    msg.len = builder->len;
    GameSrv_BroadcastChatMessageCore(srv, msg);
    GameSrv_BroadcastChatMessageLocal(srv, player_id, channel);

    array_clear(builder);
    return ERR_OK;
}

int GameSrv_HandleChatMessage(GameSrv *srv, uint16_t player_id, GameSrv_ChatMessage *msg)
{
    if (msg->message_len == 0) {
        return 0;
    }

    slice_uint16_t data = {0};
    data.ptr = msg->message_buf + 1;
    data.len = msg->message_len - 1;

    switch (msg->message_buf[0]) {
    case '!': return GameSrv_HandleLocalMessage(srv, player_id, Channel_All, data);
    case '@':
        break;
    case '#': return GameSrv_HandleLocalMessage(srv, player_id, Channel_Group, data);
    case '$': return GameSrv_HandleLocalMessage(srv, player_id, Channel_Trade, data);
    case '%':
        break;
    case '"':
        break;
    case '/': return GameSrv_HandleChatCommand(srv, player_id, data);
    default:
        log_error("Player id %u tried to send a message on channel '%c' (%u)", player_id, data.ptr[0], data.ptr[0]);
        return ERR_BAD_USER_DATA;
    }

    return 0;
}
