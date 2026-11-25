#pragma once

bool GameSrv_AgentBaseClassIsPlayer(GmAgent *agent)
{
    return (agent->model_id & CHAR_CLASS_BASE_MASK) == CHAR_CLASS_PLAYER_BASE;
}

GmAgent* GameSrv_CreateAgent(GameSrv *srv)
{
    uint32_t agent_id = GmIdAllocate(&srv->agents.base, sizeof(srv->agents.buffer[0]));
    GmAgent *agent = &srv->agents.buffer[agent_id];
    memset(agent, 0, sizeof(*agent));
    agent->agent_id = agent_id;
    return agent;
}

GmAgent* GameSrv_GetAgent(GameSrv *srv, uint32_t agent_id)
{
    if (srv->agents.size <= agent_id) {
        return NULL;
    }
    GmAgent *agent = &srv->agents.buffer[agent_id];
    if (agent->agent_id != agent_id) {
        return NULL;
    }
    return agent;
}

GmAgent* GameSrv_GetAgentOrAbort(GameSrv *srv, uint32_t agent_id)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgent(srv, agent_id)) == NULL) {
        abort();
    }
    return agent;
}

void GameSrv_RemoveAgentById(GameSrv *srv, uint32_t agent_id)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgent(srv, agent_id)) == NULL) {
        return;
    }

    agent->agent_id = 0;
    array_reset(&agent->waypoints);
    GmIdFree(&srv->agents.base, agent_id, sizeof(srv->agents.buffer[0]));

    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_WORLD_REMOVE_AGENT);
    GameSrv_AgentRemove *msg = &buffer->agent_remove;
    msg->agent_id = agent_id;

    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

GmAgent* GameSrv_GetAgentByPlayerId(GameSrv *srv, uint32_t player_id)
{
    GmPlayer *player;
    if ((player = GameSrv_GetPlayer(srv, player_id)) == NULL) {
        return NULL;
    }

    GmAgent *agent;
    if ((agent = GameSrv_GetAgent(srv, player->agent_id)) == NULL) {
        return NULL;
    }

    return agent;
}

void GameSrv_CancelAgentMovement(GmAgent *agent)
{
    agent->destination = agent->position;
    agent->speed = 0.f;
}

// rev demo: OT's copy goes where the client or the logic says, and its own walk ends: a path left running would send
// the next waypoint's 0x29 and pull the client's body after it.
void GameSrv_PlaceAgent(GmAgent *agent, Vec2f pos, uint16_t plane)
{
    log_info("rev place agent %u: %.1f %.1f plane %u, OT had %.1f %.1f plane %u", agent->agent_id, pos.x, pos.y, plane,
        agent->position.x, agent->position.y, agent->position.plane);
    agent->position.v2 = pos;
    agent->position.plane = plane;
    GameSrv_CancelAgentMovement(agent);
    array_clear(&agent->waypoints);
}

GameSrvMsg* GameSrv_BuildAgentLevelMsg(GameSrv *srv, GmAgent *agent, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_PROPERTY_UPDATE_INT);
    GameSrv_UpdateAgentIntProperty *msg = &buffer->update_agent_int_property;
    msg->agent_id = agent->agent_id;
    msg->prop_id = AgentProperty_PublicLevel;
    msg->value = agent->level;
    log_info("rev agent %u level property: %u", agent->agent_id, agent->level); // milestone r8: OT's own load sends are not in the relay log
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendAgentLevel(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentLevelMsg(srv, agent, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastAgentLevel(GameSrv *srv, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentLevelMsg(srv, agent, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

void GameSrv_SendAgentLoadTime(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_WORLD_UPDATE_LOAD_TIME);
    GameSrv_AgentLoadTime *msg = &buffer->agent_load_time;
    msg->load_time = agent->load_time;
    GameConnection_SendMessage(conn, buffer, sizeof(*msg));
}

GameSrvMsg* GameSrv_BuildCreateAgentMsg(GameSrv *srv, GmAgent *agent, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_WORLD_CREATE_AGENT);
    GameSrv_CreateAgentMsg *msg = &buffer->create_agent;
    msg->agent_id = agent->agent_id;
    msg->model_id = agent->model_id;
    msg->agent_type = agent->agent_type;
    msg->h000B = 5;
    msg->position = agent->position.v2;
    msg->plane = agent->position.plane;
    msg->direction = agent->direction;
    msg->h001E = 1;
    msg->speed_base = agent->speed_base;
    msg->h0023 = 1.f;
    msg->h0027 = 0x41400000;
    msg->player_team_token = agent->player_team_token;
    msg->h003B = 0;
    msg->h004B.x = HUGE_VALF;
    msg->h004B.y = HUGE_VALF;
    msg->h0059.x = HUGE_VALF;
    msg->h0059.y = HUGE_VALF;
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendCreateAgent(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildCreateAgentMsg(srv, agent, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastCreateAgent(GameSrv *srv, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildCreateAgentMsg(srv, agent, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

GameSrvMsg* GameSrv_BuildAgentInitialEffectsMsg(GameSrv *srv, GmAgent *agent, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_INITIAL_EFFECTS);
    GameSrv_InitialAgentEffects *msg = &buffer->initial_agent_effects;
    msg->agent_id = agent->agent_id;
    msg->effects = agent->effects;
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendAgentInitialEffects(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentInitialEffectsMsg(srv, agent, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastAgentInitialEffects(GameSrv *srv, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentInitialEffectsMsg(srv, agent, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

GameSrvMsg* GameSrv_BuildUpdateAgentVisualEquipment(GameSrv *srv, GmAgent *agent, GmBagArray *bags, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_UPDATE_AGENT_VISUAL_EQUIPMENT);
    GameSrv_UpdateAgentVisualEquipment *msg = &buffer->update_agent_visual_equipment;

    msg->agent_id = agent->agent_id;
    if (bags->equipped_items.slot_count <= EquippedItemSlot_Count) {
        uint32_t *items = bags->equipped_items.items;

        // @Cleanup: We really only want to show the weapon in an explorable zone.
        msg->weapon_item_id = items[EquippedItemSlot_Weapon];
        msg->offhand_item_id = items[EquippedItemSlot_OffHand];
        msg->body_item_id = items[EquippedItemSlot_Body];
        msg->boots_item_id = items[EquippedItemSlot_Boots]; // protocol notes (F61): each field names its own piece, not the next slot
        msg->legs_item_id = items[EquippedItemSlot_Legs];
        msg->gloves_item_id = items[EquippedItemSlot_Gloves];
        msg->head_item_id = items[EquippedItemSlot_Head];
        msg->costume_head_item_id = items[EquippedItemSlot_CostumeBody];
        msg->costume_body_item_id = items[EquippedItemSlot_CostumeHead];
    } else {
        log_error("Expected %u item in equipped item bag, but found %u", EquippedItemSlot_Count, bags->equipped_items.slot_count);
    }

    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendUpdateAgentVisualEquipment(GameSrv *srv, GameConnection *conn, GmAgent *agent, GmBagArray *bags)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildUpdateAgentVisualEquipment(srv, agent, bags, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastUpdateAgentVisualEquipment(GameSrv *srv, GmAgent *agent, GmBagArray *bags)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildUpdateAgentVisualEquipment(srv, agent, bags, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

void GameSrv_SendUpdateControlledAgent(GameSrv *srv, GameConnection *conn, uint32_t agent_id)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_WORLD_UPDATE_CONTROLLED_AGENT);
    GameSrv_UpdatePlayerAgent *msg = &buffer->update_player_agent;
    msg->agent_id = agent_id;
    msg->unk0 = 3;
    GameConnection_SendMessage(conn, buffer, sizeof(*msg));
}

void GameSrv_BroadcastAgentPosition(GameSrv *srv, GmAgent *agent)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_UPDATE_POSITION);
    GameSrv_UpdateAgentPostion *msg = &buffer->update_agent_position;
    msg->agent_id = agent->agent_id;
    msg->position = agent->position.v2;
    msg->plane = agent->position.plane;

    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

void GameSrv_BroadcastWorldSimulationTick(GameSrv *srv, uint32_t delta_ms)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_WORLD_SIMULATION_TICK);
    GameSrv_UpdateWorldSimulationTick *msg = &buffer->world_simulation_tick;
    assert(0 < delta_ms);
    msg->delta_ms = delta_ms;
    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

void GameSrv_BroadcastAgentStopMoving(GameSrv *srv, uint32_t agent_id)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_STOP_MOVING);
    GameSrv_AgentStopMoving *msg = &buffer->agent_stop_moving;
    msg->agent_id = agent_id;
    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

GameSrvMsg* GameSrv_BuildAgentDisplayCapeMsg(GameSrv *srv, GmAgent *agent, size_t *size)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_DISPLAY_CAPE);
    GameSrv_AgentDisplayCape *msg = &buffer->agent_display_cape;
    msg->agent_id = agent->agent_id;
    msg->status = 1; // @TODO: find this enum
    *size = sizeof(*msg);
    return buffer;
}

void GameSrv_SendAgentDisplayCape(GameSrv *srv, GameConnection *conn, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentDisplayCapeMsg(srv, agent, &size);
    GameConnection_SendMessage(conn, buffer, size);
}

void GameSrv_BroadcastAgentDisplayCape(GameSrv *srv, GmAgent *agent)
{
    size_t size;
    GameSrvMsg *buffer = GameSrv_BuildAgentDisplayCapeMsg(srv, agent, &size);
    GameSrv_BroadcastMessage(srv, buffer, size);
}

void GameSrv_SendWorldAgents(GameSrv *srv, GameConnection *conn, GmAgent *player_agent)
{
    for (size_t idx = 1; idx < srv->agents.size; ++idx) {
        GmAgent *agent = &srv->agents.buffer[idx];
        if (agent->agent_id == 0 || agent->agent_id == player_agent->agent_id) {
            continue;
        }

        GmPlayer *player = NULL;
        if (GameSrv_AgentBaseClassIsPlayer(agent)) {
            if ((player = GameSrv_GetPlayer(srv, agent->model_id & ~CHAR_CLASS_BASE_MASK)) != NULL) {
                GameSrv_SendPlayerCreate(srv, conn, player);
                GameSrv_SendUpdatePlayerPartySize(srv, conn, player);
                GameSrv_BroadcastAddPlayerToPlayerParty(srv, player);
            } else {
                log_error("Couldn't find player %u for agent %u");
            }
        }


        GameSrv_SendCreateAgent(srv, conn, agent);
        GameSrv_SendAgentLevel(srv, conn, agent);
        GameSrv_SendAgentInitialEffects(srv, conn, agent);
        if (player != NULL) {
            GameSrv_SendItemsInBag(srv, conn, &player->bags.equipped_items);
            GameSrv_SendUpdateAgentVisualEquipment(srv, conn, agent, &player->bags);
        }
        GameSrv_SendAgentDisplayCape(srv, conn, agent);
    }
}

void GameSrv_BroadcastAgentMoveToPoint(GameSrv *srv, GmAgent *agent)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    GameSrv_MoveAgentToPoint *msg = &buffer->move_agent_to_point;
    msg->agent_id = agent->agent_id;
    msg->dest.x = agent->destination.x;
    msg->dest.y = agent->destination.y;
    msg->plane = agent->destination.plane;
    msg->current_plane = agent->position.plane;

    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

// F-2 round 4b: the speed the client walks its server layer at, sent with each key answer as live does (log 7: 254 of 257 own-agent 0x2Bs
// just before a 0x29 in the same frame; type 4-6 at 0.66, 7-8 at 0.75, 1-3 and 9 at 1). The type is the 0x3D's key (bridge_node.gd _steer:
// 2-8 strafe or back, 9 no key; a GUESS that the 0x3D's key is that type, logged). Without it his server layer ran a 190 u/s backpedal's
// 767 u dest at 288 u/s, ~255 u ahead, and a stop's 0x28 (the 0x29's resync check, 300 u) put him on it (rev out-fstairs4 12:05:54, 373 u).
// Times the logic's own 0x2B for the agent, if any (a slow).
static void GameSrv_BroadcastKeySpeed(GameSrv *srv, uint32_t agent_id, uint32_t key)
{
    float mult = key >= 4 && key <= 6 ? 0.66f : key == 7 || key == 8 ? 0.75f : 1.f;
    float slow = agent_id < ARRAY_SIZE(srv->relay.speed) ? srv->relay.speed[agent_id] : 0.f;
    if (agent_id < ARRAY_SIZE(srv->relay.keyed))
        srv->relay.keyed[agent_id] = mult != 1.f;
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_UPDATE_SPEED);
    GameSrv_AgentUpdateSpeed *msg = &buffer->agent_update_speed;
    msg->agent_id = agent_id;
    msg->speed_modifier = slow > 0.f ? slow * mult : mult;
    msg->type = (uint8_t) key;
    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

void GameSrv_UpdateAgentDestination(GameSrv *srv, GmAgent *agent, GmPos destination)
{
    GameSrv_WorldTick(srv);

    agent->speed = agent->speed_base;
    agent->destination = destination;
    float dx = destination.x - agent->position.x;
    float dy = destination.y - agent->position.y;
    float norm = sqrtf(dx * dx + dy * dy);
    agent->direction.x = dx / norm;
    agent->direction.y = dy / norm;
    agent->rotation = atan2f(agent->direction.y, agent->direction.x);

    // F-2 round 4c: after a backpedal or strafe answer, his run again, 0x2B [agent, 1, 9] just before this 0x29 (a click, or the logic's walk),
    // as live pairs them. Only here: a 0x2B sets the client's STALE flag and only a 0x29 clears it (notes 12:23Z), so never one without.
    if (agent->agent_id < ARRAY_SIZE(srv->relay.keyed) && srv->relay.keyed[agent->agent_id])
        GameSrv_BroadcastKeySpeed(srv, agent->agent_id, 9);
    GameSrv_BroadcastAgentMoveToPoint(srv, agent);
    // GameSrv_BroadcastAgentRotation(srv, agent);
}

// rev demo: the client's 0x3E and the logic's 0x29 for the player both walk here.
void GameSrv_WalkAgent(GameSrv *srv, GmAgent *agent, GmPos dest)
{
    array_clear(&agent->waypoints);
    agent->waypoint_idx = 0;
    GmPathContext *path = &srv->map_context.path;
    if (PathFinding(path, PathNearest(path, agent->position), PathNearest(path, dest), &agent->waypoints)) {
        if (0 < agent->waypoints.len) {
            dest = agent->waypoints.ptr[agent->waypoint_idx++].pos;
            GameSrv_UpdateAgentDestination(srv, agent, dest);
        }
    } else {
        log_warn("PathFinding failed");
        GameSrv_WorldTick(srv);
        GameSrv_CancelAgentMovement(agent);
        GameSrv_BroadcastAgentPosition(srv, agent);
    }
}

int GameSrv_HandleMoveToCoord(GameSrv *srv, uint16_t player_id, GameSrv_MoveToCoord *msg)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgentByPlayerId(srv, player_id)) == NULL) {
        log_error("Unknow player with player id %u", player_id);
        return ERR_SERVER_ERROR;
    }
    if (relay_drives_other(srv, player_id, agent->agent_id)) {
        return ERR_OK; // spec: the click walks the body the client controls (the logic's, forwarded); not the player's own
    }

    GmPos dest = {0};
    dest.v2 = msg->pos;
    dest.plane = (uint16_t) msg->plane;
    GameSrv_WalkAgent(srv, agent, dest);
    return ERR_OK;
}

void GameSrv_UpdateAgentMovement(GameSrv *srv, GmAgent *agent, float delta)
{
    if (agent->speed == 0.f) {
        return;
    }

    float dist = delta * agent->speed;
    float dist_to_dest = Vec2f_Dist2(agent->position.v2, agent->destination.v2);

    if (dist_to_dest <= dist) {
        dist -= dist_to_dest;

        agent->position = agent->destination;
        if (agent->waypoint_idx < agent->waypoints.len) {
            GmPos next_pos = agent->waypoints.ptr[agent->waypoint_idx++].pos;
            GameSrv_UpdateAgentDestination(srv, agent, next_pos);
        } else {
            dist = 0.f;
        }
    }

    if (0.f < dist) {
        float dx = agent->direction.x * dist;
        float dy = agent->direction.y * dist;
        agent->position.x += dx;
        agent->position.y += dy;
    }

    if ((agent->position.plane == agent->destination.plane) &&
        Vec2fEqual(agent->position.v2, agent->destination.v2))
    {
        agent->destination = (GmPos) {0};
        agent->speed = 0.f;
        agent->waypoint_idx = 0;
        array_clear(&agent->waypoints);
    }
}

void GameSrv_WorldTick(GameSrv *srv)
{
    assert(srv->last_world_tick <= srv->current_frame_time);
    if (srv->current_frame_time <= srv->last_world_tick) {
        return;
    }

    if (srv->world_frozen) {
        srv->last_world_tick = srv->current_frame_time; // held: no 0x1E, and the resume starts from now (small deltas, not the whole pause at once)
        return;
    }

    int64_t delta_time = srv->current_frame_time - srv->last_world_tick;
    float delta = (float)delta_time / 1000.f;

    GameSrv_BroadcastWorldSimulationTick(srv, (uint32_t) delta_time);
    srv->last_world_tick = srv->current_frame_time;

    GmAgentArray agents = srv->agents;
    for (size_t idx = 0; idx < agents.size; ++idx) {
        GmAgent *agent = &agents.buffer[idx];
        if (agent->agent_id != idx) {
            continue;
        }

        GameSrv_UpdateAgentMovement(srv, agent, delta);

        float health_diff = delta * agent->health_per_sec;
        agent->health = clampf(agent->health + health_diff, 0.f, 1.f);
        // @TODO: Check if the agent is dead!!!

        float energy_diff = delta * agent->energy_per_sec;
        agent->energy = clampf(agent->energy + energy_diff, 0.f, 1.f);
    }
}

int GameSrv_HandleCancelMovement(GameSrv *srv, uint16_t player_id)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgentByPlayerId(srv, player_id)) == NULL) {
        log_error("Unknow player with player id %u", player_id);
        return ERR_SERVER_ERROR;
    }
    if (relay_drives_other(srv, player_id, agent->agent_id)) {
        return ERR_OK; // spec: as above
    }

    GameSrv_WorldTick(srv);
    GameSrv_CancelAgentMovement(agent);
    GameSrv_BroadcastAgentStopMoving(srv, agent->agent_id);
    return ERR_OK;
}

// F-2 round 2 + F-4: an answer for the hero his client drives. She is the logic's agent, not OT's: only her 0x29 goes out (the engine
// holds hers during the drive, ally.gd), so the client's copy of her follows her walk instead of her drive-start spot (the 637 u pull).
static void GameSrv_BroadcastDrivenMoveToPoint(GameSrv *srv, uint32_t agent_id, GmPos at, GmPos dest)
{
    GameSrvMsg *buffer = GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    GameSrv_MoveAgentToPoint *msg = &buffer->move_agent_to_point;
    msg->agent_id = agent_id;
    msg->dest.x = dest.x;
    msg->dest.y = dest.y;
    msg->plane = dest.plane;
    msg->current_plane = at.plane;
    GameSrv_BroadcastMessage(srv, buffer, sizeof(*msg));
}

int GameSrv_HandleLastPosOnMoveCanceled(GameSrv *srv, uint16_t player_id, GameSrv_LastPosBeforeMoveCanceled *msg)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgentByPlayerId(srv, player_id)) == NULL) {
        log_error("Unknow player with player id %u", player_id);
        return ERR_SERVER_ERROR;
    }
    // F-2 round 4: a stop is answered with a stop, 0x28, as live does (log 7: 36 for his agent, never a 0x29 at the stop spot). A 0x29 runs the
    // client's resync check, and a server layer gone on past a wall pulled the body onto it (rev out-g2sw-d1 40.24: her, 334 u).
    if (relay_drives_other(srv, player_id, agent->agent_id)) {
        GameSrv_BroadcastAgentStopMoving(srv, relay_drive_of(srv, player_id)); // her release; his agent stays (test CW: OT placed agent 1 where her body stood)
        return ERR_OK;
    }

    GameSrv_PlaceAgent(agent, msg->pos, (uint16_t) msg->plane); // rev demo: the client's word, no 100 unit bound
    // F-7: the 0x2C pin at the reported spot, then the 0x28 (Rurik CANCELWALK R10, build 38797, notes 16:44Z). A 0x29 for his own agent
    // moves only the client's server-driven copy and a 0x28 puts the drawn body on it (F31): body-blocked in melee he stood while the copy
    // walked the key answer's 767 u dest on, and the bare 0x28 snapped him there (rev gate146-b13 out-b13ft1 736 u, out-b13ft2 205 u).
    // No 0x2B: round 4b's 0x2B [agent, 1, 9] after the 0x28 asserted the client, !(m_flags & INTERNAL_FLAG_MOVEMENT_STALE) AgAgent.cpp:1198
    // (rev out-fstairs4b 12:19:05; rev out-g2sw-e2, hers). The reset rides the next click's 0x29 (GameSrv_HandleMoveToCoord).
    GameSrv_BroadcastAgentPosition(srv, agent);
    GameSrv_BroadcastAgentStopMoving(srv, agent->agent_id);
    return ERR_OK;
}

// F-2: the key walk's 0x29 carries the walk's dest, the spot plus the client's offset, as live's does (logs 7 + 4: ~767 u ahead on a
// key change). The reported spot alone left the client's copy behind on a long leg, and the next key snapped him back to it (rev
// out-fstairs1: 434 u, then frozen). Round 2: the dest is cut where the straight walk leaves the pathing (PathStraightEnd): the client
// stores it uncut and resyncs onto it (notes 08:07Z), so +767 through the stair wall ran his copy past the stalled body, and
// the next key snapped him there (rev out-fstairs1b). Answered for the agent his client controls: his own, or the hero he drives.
// OT's copy of his own stays at the spot (speed 0): it only answers, it does not walk.
int GameSrv_HandleKeyWalk(GameSrv *srv, uint16_t player_id, GameSrv_KeyWalk *msg)
{
    GmAgent *agent;
    if ((agent = GameSrv_GetAgentByPlayerId(srv, player_id)) == NULL) {
        log_error("Unknow player with player id %u", player_id);
        return ERR_SERVER_ERROR;
    }

    GmPos at = {0};
    at.v2 = msg->pos, at.plane = (uint16_t) msg->plane;
    bool driven = relay_drives_other(srv, player_id, agent->agent_id);
    // F-7b: his own leg is at most 250 u. The client hard-sets his body onto its server-driven copy when the two are > 300 u apart at the
    // copy's arrival or at a 0x29 (00603770, notes 17:56Z). Body-blocked in melee he sends no 0x3D, and the copy walked the whole
    // 767 u leg on: 384 u and 526 u snaps at the stand's end (rev out-f7rs3, seed 11656). Walking free he re-reports every 0.5 s (~144 u),
    // so the copy is re-aimed before it arrives. Retail re-aims a 760 u leg every 0.15-0.5 s from its own view of him (protocol notes); we
    // hear of him only at his reports. The driven hero keeps the whole leg (no snap seen on her).
    float len = sqrtf(msg->offset.x * msg->offset.x + msg->offset.y * msg->offset.y);
    float part = !driven && len > 250.f ? 250.f / len : 1.f;
    Vec2f ahead = {msg->pos.x + msg->offset.x * part, msg->pos.y + msg->offset.y * part};
    int how;
    GmPos dest = PathStraightEnd(&srv->map_context.path, at, ahead, &how);
    static const char *hows[] = {"no map", "held", "snapped", "off"};
    log_info("F-2 key walk: agent %u at %a %a plane %u (%s), key %u %a %a -> dest %a %a plane %u, %.1f u", driven ? relay_drive_of(srv, player_id) : agent->agent_id,
        at.x, at.y, at.plane, hows[how], msg->key, msg->offset.x, msg->offset.y, dest.x, dest.y, dest.plane, sqrtf((dest.x - at.x) * (dest.x - at.x) + (dest.y - at.y) * (dest.y - at.y)));
    // Round 4: no 0 u answer (fully blocked, head-on, or a start off the pathing): a 0x29 at the body resyncs the client's walk onto it and
    // holds him there (the 23 s freeze, rev out-fstairs1c), and live never sends one (logs 7 + 4). Unanswered, the client walks its own way.
    bool none = fabsf(dest.x - at.x) < 1.f && fabsf(dest.y - at.y) < 1.f;
    if (driven) {
        if (!none) {
            GameSrv_BroadcastKeySpeed(srv, relay_drive_of(srv, player_id), msg->key);
            GameSrv_BroadcastDrivenMoveToPoint(srv, relay_drive_of(srv, player_id), at, dest);
        }
        return ERR_OK;
    }

    GameSrv_PlaceAgent(agent, msg->pos, (uint16_t) msg->plane);
    if (none)
        return ERR_OK;
    agent->destination = dest;
    // F-7c: no 0x2C here (F-7b's pin). Mid-walk it hard-sets the drawn body and unlatches it (005fbbe0 -> 00604100, notes 18:12Z),
    // then the client snaps the body onto the copy's path: rev out-f7b1's 166/171 u lurches, and stalls with W held at the 250 u leg's end.
    // A 0x29 alone keeps the latch: only the 100/300 u track test runs, and a copy <= 250 u from his last report passes it.
    GameSrv_BroadcastKeySpeed(srv, agent->agent_id, msg->key);
    GameSrv_BroadcastAgentMoveToPoint(srv, agent);
    return ERR_OK;
}
