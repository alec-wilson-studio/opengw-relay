#pragma once

void expect_parse_u16_equals(const char *input, uint16_t expected)
{
    uint16_t result;
    assert(parse_u16(&result, input, strlen(input), 0));
    assert(result == expected);
}

void test_parse_u16()
{
    uint16_t result;
    expect_parse_u16_equals("0", 0);
    expect_parse_u16_equals("-0", 0);
    expect_parse_u16_equals("+0", 0);
    expect_parse_u16_equals("001", 1);
    expect_parse_u16_equals("0b011", 3);
    expect_parse_u16_equals("0o11", 9);
    expect_parse_u16_equals("0x11", 17);
    expect_parse_u16_equals("00000", 0);
    assert(parse_u16(&result, "0x10000", strlen("0x10000"), 0) == false);
    assert(parse_u16(&result, "0x1", strlen("0x1"), 10) == false);
    assert(parse_u16(&result, "0b0", strlen("0b0"), 10) == false);
}

bool parse_ipv4_cstr(SocketAddr *result, const char *input)
{
    return parse_ipv4(&result->v4, input, strlen(input));
}

bool parse_ipv6_cstr(SocketAddr *result, const char *input)
{
    return parse_ipv6(&result->v6, input, strlen(input));
}

void test_parse_ipv4()
{
    SocketAddr result;
    assert(parse_ipv4_cstr(&result, "1.2.3.4:80") == true);
    assert(parse_ipv4_cstr(&result, "1.2.3.4:65535") == true);
    assert(parse_ipv4_cstr(&result, "1.2.3.4:65536") == false);
    assert(parse_ipv4_cstr(&result, ":65536") == false);
    assert(parse_ipv4_cstr(&result, "1.2.3.4") == false);
}

void test_parse_ipv6()
{
    SocketAddr result;
    assert(parse_ipv6_cstr(&result, "[e9c2:e2e3:ea8b:9f36:e151:9b65:b631:c87d]:80") == true);
    assert(parse_ipv6_cstr(&result, "[e9c2:e2e3:ea8b:9f36:e151:9b65:b631:c87d]:65535") == true);
    assert(parse_ipv6_cstr(&result, "[e9c2:e2e3:ea8b:9f36:e151:9b65:b631:c87d]:65536") == false);
    assert(parse_ipv6_cstr(&result, ":65536") == false);
    assert(parse_ipv6_cstr(&result, "e9c2:e2e3:ea8b:9f36:e151:9b65:b631:c87d:80") == false);
    assert(parse_ipv6_cstr(&result, "e9c2:e2e3:ea8b:9f36:e151:9b65:b631:c87d") == false);
}

// F61 (protocol notes): 0x6E's fields are weapon, offhand, chest, feet, legs, hands, head; each takes its own slot's item.
void test_visual_equipment_order()
{
    static GameSrv srv;
    GmAgent agent = {.agent_id = 31};
    static GmBagArray bags;
    uint32_t items[EquippedItemSlot_Count] = {502, 0, 503, 504, 505, 506, 507, 0, 0}; // by slot: weapon, offhand, body, legs, head, boots, gloves
    memcpy(bags.equipped_items.items, items, sizeof(items));
    bags.equipped_items.slot_count = EquippedItemSlot_Count;
    size_t size;
    GameSrv_UpdateAgentVisualEquipment *msg = &GameSrv_BuildUpdateAgentVisualEquipment(&srv, &agent, &bags, &size)->update_agent_visual_equipment;
    assert(msg->weapon_item_id == 502 && msg->body_item_id == 503);
    assert(msg->boots_item_id == 506 && msg->legs_item_id == 504 && msg->gloves_item_id == 507 && msg->head_item_id == 505);
}

// The messages a test connection holds, unpacked (a zeroed arc4 context leaves bytes as they are). Returns how many.
size_t test_sent(GameConnection *conn, GameSrvMsg *out, size_t max)
{
    size_t n = 0, at = 0, used;
    while (at < array_size(&conn->outgoing) && n < max) {
        uint16_t h;
        memcpy(&h, conn->outgoing.ptr + at, sizeof(h));
        assert(unpack_msg(GAME_SMSG_FORMATS[h], &used, conn->outgoing.ptr + at, array_size(&conn->outgoing) - at, out[n].buffer, sizeof(out[n].buffer)) == 0);
        at += used, ++n;
    }
    array_clear(&conn->outgoing);
    return n;
}

// protocol notes: at load the client gets the player's max health, max energy and morale, live 100, 20, 100 at level 1. Ours are the
// engine's, from its agent-0 notes before any client (relay_own); none yet, none sent; no constant (OT's 400 and 25, morale 0).
void test_own_values()
{
    static GameSrv srv;
    static GameConnection conn;
    static GmPlayer player;
    static GameSrvMsg got[8];
    GmAgent agent = {.agent_id = 31};
    relay_send_own(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 0);
    uint8_t notes[3][14] = {{0x9F, 0, 42, 0, 0, 0, 0, 0, 0, 0, 120}, {0x9F, 0, 41, 0, 0, 0, 0, 0, 0, 0, 20}, {0x9C, 0, 0, 0, 0, 0, 100}};
    for (size_t i = 0; i < 3; ++i) assert(relay_own(&srv, notes[i], 0));
    relay_send_own(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 3); // no regen noted: none sent
    assert(got[0].header == GAME_SMSG_AGENT_PROPERTY_UPDATE_INT && got[0].update_agent_int_property.prop_id == 41 && got[0].update_agent_int_property.agent_id == 31 && got[0].update_agent_int_property.value == 20);
    assert(got[1].update_agent_int_property.prop_id == 42 && got[1].update_agent_int_property.value == 120);
    assert(got[2].header == GAME_SMSG_AGENT_UPDATE_MORALE && got[2].update_agent_morale.agent_id == 31 && got[2].update_agent_morale.morale == 100);
    // milestone: the engine's energy regen (0xA2 43, a float: protocol notes's 0.0396 for 25 energy and 3 pips) is kept as a note and sent at the load right after the max energy, live's
    // order (0x9F 41, 0xA2 43, 0x9F 42). Old: never sent, and the client regenerated nothing.
    float regen = 0.0396f;
    uint8_t rnote[14] = {0xA2, 0, 43};
    memcpy(rnote + 10, &regen, sizeof(regen));
    assert(relay_own(&srv, rnote, 0) && relay_regen_of(&srv, 0) != 0);
    relay_send_own(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 4);
    assert(got[0].update_agent_int_property.prop_id == 41 && got[1].header == GAME_SMSG_AGENT_PROPERTY_UPDATE_FLOAT && got[2].update_agent_int_property.prop_id == 42 && got[3].header == GAME_SMSG_AGENT_UPDATE_MORALE);
    assert(got[1].update_agent_float_property.agent_id == 31 && got[1].update_agent_float_property.prop_id == AgentProperty_EnergyRegen && got[1].update_agent_float_property.value == regen);
    assert(!relay_own(&srv, (uint8_t[14]){0xA2, 0, 44}, 0)); // not the regen: not a note
    srv.relay.note[0].regen = 0;
    relay_send_own(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 3);
    GameSrv_SendPlayerFactions(&srv, &conn, &player);
    assert(test_sent(&conn, got, 8) == 1 && got[0].header == GAME_SMSG_CHARACTER_UPDATE_FACTIONS && got[0].update_player_factions.morale == 100);
    uint8_t xp_note[62] = {0xE9, 0, 0xF6, 4, 0, 0, [2 + 4 * 9] = 2, [2 + 4 * 10] = 100, [2 + 4 * 13] = 3, [2 + 4 * 14] = 5}; // milestone round 5: the engine's record (xp 1270, level 2, points 3/5) before any client
    srv.relay.note[2].loaded = true; // milestone: a 0xE9 to a player that loaded is the client's record
    assert(!relay_own(&srv, xp_note, 2) && relay_own(&srv, xp_note, 0));
    srv.relay.note[2].loaded = false;
    GameSrv_SendPlayerFactions(&srv, &conn, &player);
    assert(test_sent(&conn, got, 8) == 1 && got[0].update_player_factions.experience == 1270 && got[0].update_player_factions.level == 2 && got[0].update_player_factions.current_skill_points == 3 && got[0].update_player_factions.total_earned_skill_points == 5 && got[0].update_player_factions.morale == 100);
    uint8_t lv_note[14] = {0x9F, 0, 36, 0, 0, 0, 0, 0, 0, 0, 2}, at_note[8] = {0x37, 0, 0, 0, 0, 0, 5, 3}; // milestone round 6: the engine's level 2 and 5 unused, 3 used points before any client
    assert(relay_own(&srv, lv_note, 0) && relay_own(&srv, at_note, 0));
    GameSrv_SendAgentAttributePoints(&srv, &conn, &player);
    assert(test_sent(&conn, got, 8) == 1 && got[0].update_agent_attribute_points.unused_points == 5 && got[0].update_agent_attribute_points.used_points == 3);
    assert(relay_level_of(&srv, 1, 1) == 2);
    GmAgent ag = {.level = 1}; GmPlayer pl = {.character = {.level = 1}};
    relay_refresh_level(&srv, &ag, &pl);
    assert(ag.level == 2); // milestone round 7: the agent made at the transfer takes the level noted since, before the load's 0x9F 36
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
}

// milestone: the pre-0x90 notes are per player (slot 0 the default): two players with two different notes each load their own; a player with none takes the
// default, and with no default the DB's values. A 0xE9 to a player that loaded is the client's, not a note; a leaving player clears its slot.
void test_player_notes()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    GameConnection c1 = {.token = 1, .player_id = 1}, c2 = {.token = 2, .player_id = 2}, c3 = {.token = 3, .player_id = 3};
    GmPlayer p1 = {.player_id = 1, .character = {.level = 1, .experience = 7}}, p2 = {.player_id = 2, .character = {.level = 1}}, p3 = {.player_id = 3, .character = {.level = 1, .experience = 9}};
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
    uint8_t xp1[62] = {0xE9, 0, [2] = 100, [2 + 4 * 9] = 2, [2 + 4 * 13] = 3, [2 + 4 * 14] = 5}, xp2[62] = {0xE9, 0, [2] = 200, [2 + 4 * 9] = 5, [2 + 4 * 13] = 8, [2 + 4 * 14] = 9};
    uint8_t lv1[14] = {0x9F, 0, 36, 0, 0, 0, 0, 0, 0, 0, 2}, lv2[14] = {0x9F, 0, 36, 0, 0, 0, 0, 0, 0, 0, 5};
    uint8_t at1[8] = {0x37, 0, 0, 0, 0, 0, 4, 1}, at2[8] = {0x37, 0, 0, 0, 0, 0, 7, 6};
    assert(relay_own(&srv, xp1, 1) && relay_own(&srv, lv1, 1) && relay_own(&srv, at1, 1));
    assert(relay_own(&srv, xp2, 2) && relay_own(&srv, lv2, 2) && relay_own(&srv, at2, 2));
    GameSrv_SendPlayerFactions(&srv, &c1, &p1);
    assert(test_sent(&c1, got, 8) == 1 && got[0].update_player_factions.experience == 100 && got[0].update_player_factions.level == 2 && got[0].update_player_factions.current_skill_points == 3);
    GameSrv_SendPlayerFactions(&srv, &c2, &p2);
    assert(test_sent(&c2, got, 8) == 1 && got[0].update_player_factions.experience == 200 && got[0].update_player_factions.level == 5 && got[0].update_player_factions.total_earned_skill_points == 9);
    GameSrv_SendAgentAttributePoints(&srv, &c1, &p1);
    assert(test_sent(&c1, got, 8) == 1 && got[0].update_agent_attribute_points.unused_points == 4 && got[0].update_agent_attribute_points.used_points == 1);
    GameSrv_SendAgentAttributePoints(&srv, &c2, &p2);
    assert(test_sent(&c2, got, 8) == 1 && got[0].update_agent_attribute_points.unused_points == 7 && got[0].update_agent_attribute_points.used_points == 6);
    assert(relay_level_of(&srv, 1, 1) == 2 && relay_level_of(&srv, 2, 1) == 5);
    // player 3 has no note and there is no default: the DB's values
    GameSrv_SendPlayerFactions(&srv, &c3, &p3);
    assert(test_sent(&c3, got, 8) == 1 && got[0].update_player_factions.experience == 9 && got[0].update_player_factions.level == 1);
    GameSrv_SendAgentAttributePoints(&srv, &c3, &p3);
    assert(test_sent(&c3, got, 8) == 1 && got[0].update_agent_attribute_points.unused_points == 0);
    assert(relay_level_of(&srv, 3, 1) == 1);
    // the default (to 0) is what a player without its own note takes; the player's own wins
    assert(relay_own(&srv, xp2, 0) && relay_own(&srv, lv2, 0) && relay_own(&srv, at2, 0));
    GameSrv_SendPlayerFactions(&srv, &c3, &p3);
    assert(test_sent(&c3, got, 8) == 1 && got[0].update_player_factions.experience == 200 && got[0].update_player_factions.level == 5);
    GameSrv_SendPlayerFactions(&srv, &c1, &p1);
    assert(test_sent(&c1, got, 8) == 1 && got[0].update_player_factions.experience == 100);
    assert(relay_level_of(&srv, 3, 1) == 5 && relay_level_of(&srv, 1, 1) == 2);
    // a loaded player's 0xE9 is the client's (not kept); a player not yet loaded keeps it
    srv.relay.note[2].loaded = true;
    assert(!relay_own(&srv, xp1, 2) && srv.relay.note[2].xp[0] == 200);
    assert(relay_own(&srv, xp1, 3) && srv.relay.note[3].xp[0] == 100);
    // a leaving player clears its slot
    memset(&srv.relay.note[2], 0, sizeof(srv.relay.note[2]));
    assert(relay_level_of(&srv, 2, 1) == 5 && relay_xp_of(&srv, 2)[0] == 200); // now the default's
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
    {   // milestone: 0xDA SKILLBAR_UPDATE for a hero's body: the agent live, both counts 8, each skill within the bound, create 1
        uint8_t sb[79] = {0xDA, 0, 90, 0, 0, 0, 8, 0, 0, 0}; // agent 90, count 8
        sb[42] = 8, sb[78] = 1, sb[10] = 26;
        assert(relay_check(&srv, sb) == 1); // not live
        srv.relay.agents[90] = RELAY_LIVE;
        assert(relay_check(&srv, sb) == 19); // milestone F19: live, but no 0x72 linked it in this instance: the client's skill-list user is missing and it asserts
        srv.relay.linked[90] = true;
        assert(relay_check(&srv, sb) == 0);
        uint8_t d9[24] = {0xD9, 0, 90, 0, 0, 0, 2, 26, 0};
        assert(relay_check(&srv, d9) == 0);
        srv.relay.linked[90] = false;
        assert(relay_check(&srv, d9) == 19);
        {   // milestone round 2: an agent whose skillbar was refused for want of a link has no skill-list user: its health, energy and value notes are refused too; a foe's are not
            uint8_t hp[10] = {0x9C, 0, 90, 0, 0, 0, 100, 0, 0, 0}, v9f[14] = {0x9F, 0, 41, 0, 0, 0, 90, 0, 0, 0, 20, 0, 0, 0}, va2[14] = {0xA2, 0, 43, 0, 0, 0, 90, 0, 0, 0, 20, 0, 0, 0};
            assert(relay_check(&srv, hp) == 19 && relay_check(&srv, v9f) == 19 && relay_check(&srv, va2) == 19);
            hp[2] = v9f[6] = va2[6] = 91; // a foe: live, never linked, no skillbar refused for it
            assert(relay_check(&srv, hp) == 0 && relay_check(&srv, v9f) == 0 && relay_check(&srv, va2) == 0);
            srv.relay.nolink[90] = false;
        }
        srv.relay.linked[90] = true;
        sb[78] = 0; assert(relay_check(&srv, sb) == 6); sb[78] = 1;
        sb[6] = 7; assert(relay_check(&srv, sb) == 6); sb[6] = 8;
        sb[11] = 0x0F; assert(relay_check(&srv, sb) == 7); // 0xF1A: past RELAY_SKILL_MAX
        srv.relay.agents[90] = 0;
        srv.relay.linked[90] = false;
    }
    assert(relay_check(&srv, (uint8_t[16]){0xC4, 0x01, 0, 0, 0, 0, 0x7F, 0}) == 1); // milestone: a hero row's removal for an agent that is not live is dropped (F1)
    uint8_t dr_note[10] = {0x22, 0, 90, 0, 0, 0, 3}, mo_note[10] = {0x9C, 0, 0, 0, 0, 0, 100}; // milestone: the logic's 0x22 names the controlled agent, per player, taken at the batch's 0x9C; a batch without one clears it
    assert(relay_own(&srv, dr_note, 2) && relay_drive_of(&srv, 2) == 0 && srv.relay.note[2].drive_next == 90);
    assert(relay_own(&srv, mo_note, 2) && relay_drive_of(&srv, 2) == 90 && relay_drive_of(&srv, 3) == 0);
    assert(relay_own(&srv, mo_note, 2) && relay_drive_of(&srv, 2) == 0);
    uint8_t he_note[10] = {0x9C, 0, 90, 0, 0, 0, 100}; // milestone: a hero's morale 0x9C [90, 100] after the batch's own is not the batch's end: the drive stays
    assert(relay_own(&srv, dr_note, 2) && relay_own(&srv, mo_note, 2) && relay_drive_of(&srv, 2) == 90);
    relay_own(&srv, he_note, 2);
    assert(relay_drive_of(&srv, 2) == 90 && srv.relay.note[2].drive_next == 0);
    assert(relay_own(&srv, mo_note, 2) && relay_drive_of(&srv, 2) == 0);
    srv.relay.note[0].drive = 77; // the default's hero: player 3 (no batch) takes it, player 2 (its batch said none) does not
    assert(relay_drive_of(&srv, 3) == 77 && relay_drive_of(&srv, 2) == 0);
    srv.relay.note[0].drive = 0;
}

// spec (spec-gate-146.md): control per connection. Before the load's tail a 0x22 from the logic is the load's note (milestone); after it (playing), it is the switch:
// sent to that client (relay_check passes field 1 only), the drive note follows it, and the client's moves (0x3E, 0x47, 0x3D) stop moving the player's own agent while the drive
// names another; a morale note in the map does not reset the drive; a bad 0x22 (field 3, a dead agent) is kept back. Handing it back to his own agent moves him again.
void test_pc_drive()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 52, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 52, ((GameConnection){.token = 52, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 52);
    srv.relay.agents[90] = RELAY_LIVE;
    uint8_t sw[10] = {0x22, 0, 90, 0, 0, 0, 1}, sw3[10] = {0x22, 0, 90, 0, 0, 0, 3}, dead[10] = {0x22, 0, 0x5D, 1, 0, 0, 1}, mo[10] = {0x9C, 0, 0, 0, 0, 0, 100}, back[10] = {0x22, 0, 0, 0, 0, 0, 1};
    memcpy(back + 2, &own->agent_id, 4);
    assert(relay_own(&srv, sw, to) && srv.relay.note[to].drive_next == 90 && !relay_drives_other(&srv, to, own->agent_id)); // in the load: the note, held
    srv.relay.note[to].drive_next = 0;
    relay_load_tail(&srv, conn, player, own->agent_id);
    assert(srv.relay.note[to].playing && test_sent(conn, got, 8) >= 1 && got[0].header == GAME_SMSG_WORLD_UPDATE_CONTROLLED_AGENT); // the tail: its 0x22 first
    assert(!relay_own(&srv, sw, to) && relay_check(&srv, sw) == 0 && relay_drive_of(&srv, to) == 90 && relay_drives_other(&srv, to, own->agent_id)); // in the map: the switch, to the client
    assert(relay_check(&srv, sw3) == 6);
    assert(relay_own(&srv, sw3, to) && relay_own(&srv, dead, to) && relay_drive_of(&srv, to) == 90); // kept back, the drive stands
    assert(relay_own(&srv, mo, to) && relay_drive_of(&srv, to) == 90); // a morale note in the map is not a batch's end
    Vec2f at = own->position.v2;
    GameSrv_MoveToCoord mc = {.pos = {at.x + 500.f, at.y}, .plane = 0};
    GameSrv_LastPosBeforeMoveCanceled lp = {.pos = {at.x + 300.f, at.y}, .plane = 0};
    test_sent(conn, got, 8);
    assert(GameSrv_HandleMoveToCoord(&srv, to, &mc) == ERR_OK && own->speed == 0.f && own->waypoints.len == 0 && test_sent(conn, got, 8) == 0); // her click: no walk of his agent, nothing to the client (OT's walk sends a 0x29, or its position when no path)
    assert(GameSrv_HandleLastPosOnMoveCanceled(&srv, to, &lp) == ERR_OK && GameSrv_HandleCancelMovement(&srv, to) == ERR_OK);
    assert(own->position.v2.x == at.x && own->position.v2.y == at.y); // her moves: his agent stays where the logic has it
    assert(!relay_own(&srv, back, to) && relay_drive_of(&srv, to) == own->agent_id && !relay_drives_other(&srv, to, own->agent_id)); // back to his own
    assert(GameSrv_HandleLastPosOnMoveCanceled(&srv, to, &lp) == ERR_OK && own->position.v2.x == at.x + 300.f); // his moves again
    srv.relay.agents[90] = 0;
}

// playable-roster: the player's body goes out with its 0x20 at load, from the logic's notes (0xAE [0, npc], that npc's
// 0x56 and 0x57); the bridge sent it 5 s after the 0x90, so a fast client drew the default body first. None noted, none sent.
void test_body_at_load()
{
    static GameSrv srv;
    static GameConnection conn;
    static GameSrvMsg got[8];
    GmAgent agent = {.agent_id = 31};
    relay_send_body(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 0);
    uint8_t notes[4][64] = {{0xAE, 0, 0, 0, 0, 0, 0x86, 3}, {0x56, 0, 0x86, 3, 0, 0, 0x0C, 0xF7, 1}, {0x56, 0, 0x87, 3}, {0x57, 0, 0x86, 3, 0, 0, 1, 0, 0, 0, 0xC4, 0xFB, 1}};
    uint16_t hs[4] = {0xAE, 0x56, 0x56, 0x57};
    for (size_t i = 0; i < 4; ++i) assert(relay_note_body(&srv, notes[i], GAME_SMSG_FORMATS[hs[i]].unpack_size, 0) == (i != 2)); // npc 903's is not the body's
    relay_send_body(&srv, &conn, &agent);
    assert(test_sent(&conn, got, 8) == 3);
    assert(got[0].header == GAME_SMSG_NPC_UPDATE_PROPERTIES && relay_u32(got[0].buffer + 2) == 902 && relay_u32(got[0].buffer + 6) == 128780);
    assert(got[1].header == GAME_SMSG_NPC_UPDATE_MODEL && relay_u32(got[1].buffer + 6) == 1 && relay_u32(got[1].buffer + 10) == 129988);
    assert(got[2].header == GAME_SMSG_AGENT_UPDATE_MODEL && relay_u32(got[2].buffer + 2) == 31 && relay_u32(got[2].buffer + 6) == 902);
    assert(relay_check(&srv, (uint8_t[16]){0x57, 0, 0x86, 3, 0, 0, 1}) == 0); // F10 knows npc 902 now
}

// milestone: the body and the arrival are per player. Two players with two bodies each draw their own (a third without one takes the default body, and with no
// default none); a notes pair needs its own 0xAE first (npc 902's 0x56 to player 2 is no note while player 2 has no 0xAE). The arrival is per character and taken once.
void test_player_body_arrival()
{
    static GameSrv srv;
    static GameConnection c1, c2, c3;
    static GameSrvMsg got[8];
    c1.player_id = 1, c2.player_id = 2, c3.player_id = 3;
    GmAgent a1 = {.agent_id = 31}, a2 = {.agent_id = 32}, a3 = {.agent_id = 33};
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
    uint8_t ae1[64] = {0xAE, 0, 0, 0, 0, 0, 0x86, 3}, ae2[64] = {0xAE, 0, 0, 0, 0, 0, 0x90, 3};
    uint8_t m1[64] = {0x56, 0, 0x86, 3, 0, 0, 0x0C, 0xF7, 1}, m2[64] = {0x56, 0, 0x90, 3, 0, 0, 0x0D, 0xF7, 1};
    assert(!relay_note_body(&srv, m2, GAME_SMSG_FORMATS[0x56].unpack_size, 2)); // no 0xAE for player 2 yet
    assert(relay_note_body(&srv, ae1, GAME_SMSG_FORMATS[0xAE].unpack_size, 1) && relay_note_body(&srv, m1, GAME_SMSG_FORMATS[0x56].unpack_size, 1));
    assert(relay_note_body(&srv, ae2, GAME_SMSG_FORMATS[0xAE].unpack_size, 2) && relay_note_body(&srv, m2, GAME_SMSG_FORMATS[0x56].unpack_size, 2));
    assert(!relay_note_body(&srv, m1, GAME_SMSG_FORMATS[0x56].unpack_size, 2)); // player 1's npc is not player 2's body
    relay_send_body(&srv, &c1, &a1);
    assert(test_sent(&c1, got, 8) == 2 && relay_u32(got[0].buffer + 2) == 0x386 && relay_u32(got[1].buffer + 2) == 31 && relay_u32(got[1].buffer + 6) == 0x386);
    relay_send_body(&srv, &c2, &a2);
    assert(test_sent(&c2, got, 8) == 2 && relay_u32(got[0].buffer + 2) == 0x390 && relay_u32(got[1].buffer + 2) == 32 && relay_u32(got[1].buffer + 6) == 0x390);
    relay_send_body(&srv, &c3, &a3);
    assert(test_sent(&c3, got, 8) == 0); // no body of its own, no default
    assert(relay_note_body(&srv, ae1, GAME_SMSG_FORMATS[0xAE].unpack_size, 0) && relay_note_body(&srv, m1, GAME_SMSG_FORMATS[0x56].unpack_size, 0));
    relay_send_body(&srv, &c3, &a3);
    assert(test_sent(&c3, got, 8) == 2 && relay_u32(got[0].buffer + 2) == 0x386); // the default
    relay_send_body(&srv, &c2, &a2);
    assert(test_sent(&c2, got, 8) == 2 && relay_u32(got[0].buffer + 2) == 0x390); // its own wins
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
    // the arrival: per character, taken once; a character with none gets the spawn
    GmUuid u1 = {.time_low = 1}, u2 = {.time_low = 2}, u3 = {.time_low = 3};
    Vec2f p, here = {10.f, 20.f}, there = {30.f, 40.f};
    memset(srv.relay.arrival, 0, sizeof(srv.relay.arrival));
    relay_arrival_set(&srv, &u1, here), relay_arrival_set(&srv, &u2, there);
    assert(!relay_arrival_take(&srv, &u3, &p));
    assert(relay_arrival_take(&srv, &u2, &p) && p.x == 30.f && p.y == 40.f);
    assert(!relay_arrival_take(&srv, &u2, &p)); // once
    assert(relay_arrival_take(&srv, &u1, &p) && p.x == 10.f && p.y == 20.f);
    relay_arrival_set(&srv, &u1, here), relay_arrival_set(&srv, &u1, (Vec2f) {0}); // a 0, 0 arrival clears (the map row's spawn)
    assert(!relay_arrival_take(&srv, &u1, &p));
    memset(srv.relay.arrival, 0, sizeof(srv.relay.arrival));
}

// The load waits for the logic's notes (run ro1c: they came 0.32 s before it, a race): held until a morale is noted (the bridge's last note,
// after the body's), at most RELAY_LOAD_HOLD_MS, then today's path. Old: no hold, the load went first.
void test_load_hold()
{
    static GameSrv srv;
    uint32_t morale = srv.relay.note[0].own[2];
    srv.relay.note[0].own[2] = 0, srv.relay.note[1].hold_since = 0;
    assert(relay_hold_load(&srv, 1000, 1) && relay_hold_load(&srv, 1000 + RELAY_LOAD_HOLD_MS - 1, 1));
    assert(!relay_hold_load(&srv, 1000 + RELAY_LOAD_HOLD_MS, 1)); // a logic that sends no notes: the load goes on without them
    srv.relay.note[1].hold_since = 0;
    assert(relay_hold_load(&srv, 5000, 1));
    srv.relay.note[0].own[2] = 100, srv.relay.note[0].fresh = true;
    assert(!relay_hold_load(&srv, 5001, 1)); // the notes are in (the default): the load goes
    srv.relay.note[0].own[2] = morale;
    // milestone: the holds are per player. Player 1 gave up waiting at 4000 and loaded; player 2's load at 9000 still waits its own 3 s (one global clock let it through);
    // a player that leaves (its slot cleared) and joins again waits afresh; the notes releasing a load restart its clock.
    uint32_t morale2 = srv.relay.note[2].own[2];
    srv.relay.note[0].own[2] = srv.relay.note[1].own[2] = srv.relay.note[2].own[2] = 0, srv.relay.note[1].hold_since = srv.relay.note[2].hold_since = 0;
    assert(relay_hold_load(&srv, 1000, 1) && !relay_hold_load(&srv, 1000 + RELAY_LOAD_HOLD_MS, 1));
    assert(relay_hold_load(&srv, 9000, 2) && relay_hold_load(&srv, 9000 + RELAY_LOAD_HOLD_MS - 1, 2) && !relay_hold_load(&srv, 9000 + RELAY_LOAD_HOLD_MS, 2));
    memset(&srv.relay.note[2], 0, sizeof(srv.relay.note[2]));
    assert(relay_hold_load(&srv, 20000, 2));
    srv.relay.note[2].own[2] = 100, srv.relay.note[2].fresh = true;
    assert(!relay_hold_load(&srv, 20001, 2) && srv.relay.note[2].hold_since == 0);
    srv.relay.note[2].own[2] = 0;
    assert(relay_hold_load(&srv, 30000, 2)); // released by notes once: the next load starts fresh
    srv.relay.note[0].own[2] = morale, srv.relay.note[2].own[2] = morale2;
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
}

// milestone fix 1: a leaving player clears its health, energy, morale and regen notes: its next load holds for its own notes again (a stale morale passed the gate), and an id
// handed to another player does not load the first one's health.
void test_leave_clears_own()
{
    static GameSrv srv;
    static RelayNote keep[0x100];
    memcpy(keep, srv.relay.note, sizeof(keep));
    srv.relay.note[0].own[2] = 0, srv.relay.note[2].own[0] = 140, srv.relay.note[2].own[2] = 100, srv.relay.note[2].fresh = true, srv.relay.note[2].regen = 77, srv.relay.note[2].hold_since = 0;
    assert(!relay_hold_load(&srv, 1000, 2)); // its morale is in: no hold
    relay_clear_player(&srv, 2);
    assert(srv.relay.note[2].own[0] == 0 && srv.relay.note[2].own[2] == 0 && srv.relay.note[2].regen == 0);
    assert(relay_hold_load(&srv, 5000, 2)); // the next load waits for its own notes
    memcpy(srv.relay.note, keep, sizeof(keep));
    memset(srv.relay.note, 0, sizeof(srv.relay.note));
    (void) srv;
}

// milestone: two instances, the same player id in both. Each takes its own notes, drive, hold and tail; the router sends a tagged datagram to its instance only.
static void cd_note(GameSrv *srv, uint16_t h, uint32_t a, uint32_t v, uint16_t to) // the engine's 0x22 [agent] / 0x9C [agent, value] note, then routed
{
    uint8_t m[12]; memcpy(m, &h, 2), memcpy(m + 2, &a, 4), memcpy(m + 6, &v, 4);
    assert(relay_own(srv, m, to));
}
void test_two_instances()
{
    static GameSrv a, b;
    a.server_id = 111, b.server_id = 222;
    // notes: the same id 1, each its own slot
    cd_note(&a, 0x22, 150, 0, 1), cd_note(&a, 0x9C, 0, 100, 1);
    cd_note(&b, 0x9C, 0, 55, 1);
    assert(relay_drive_of(&a, 1) == 150 && relay_drive_of(&b, 1) == 0);
    assert(a.relay.note[1].own[2] == 100 && b.relay.note[1].own[2] == 55);
    // the hold: A started at 1000 and goes on at 4000; B started at 2500 and still waits at 4000 (own clock, own notes)
    a.relay.note[1].own[2] = b.relay.note[1].own[2] = 0, a.relay.note[1].fresh = b.relay.note[1].fresh = false;
    assert(relay_hold_load(&a, 1000, 1) && relay_hold_load(&b, 2500, 1));
    assert(!relay_hold_load(&a, 1000 + RELAY_LOAD_HOLD_MS, 1) && relay_hold_load(&b, 1000 + RELAY_LOAD_HOLD_MS, 1));
    // the tail: A's slot 1 is 3 s old and fires (the player is gone: cleared); B's, written later, stays; a since AHEAD of now never fires
    a.relay.note[1].tail_since = 5000, b.relay.note[1].tail_since = 6000;
    a.current_frame_time = 8000, b.current_frame_time = 4000;
    relay_tail_release(&a, 0, true);
    relay_tail_release(&b, 0, true);
    assert(a.relay.note[1].tail_since == 0 && b.relay.note[1].tail_since == 6000);
    assert(relay_elapsed(4000, 6000) == 0 && relay_elapsed(9000, 6000) == 3000);
    // the router: a datagram tagged 111 reaches A only; 222 B only; a dead, zero or short tag nobody
    relay_inbox_init(&a), relay_inbox_init(&b);
    relay_attach(&a), relay_attach(&b);
    uint8_t d[16] = {0x9C, 0, 0, 0, 0, 0, 77, 0, 0, 0, 0, 0, 111, 0, 0, 0}; // 0x9C [0, 77], to 0, tag 111
    assert(relay_deliver(d, 16) && a.relay.inbox.len != 0 && b.relay.inbox.len == 0);
    uint8_t got[16]; size_t n = 0;
    assert(relay_inbox_pop(&a, got, &n) && n == 12 && !relay_inbox_pop(&a, got, &n));
    a.relay.note[0].own[2] = 0, a.srv_msg.buffer[0] = 0;
    memcpy(a.srv_msg.buffer, got, n), assert(relay_own(&a, a.srv_msg.buffer, 0));
    assert(a.relay.note[0].own[2] == 77 && b.relay.note[0].own[2] == 0);
    d[12] = 222;
    assert(relay_deliver(d, 16) && b.relay.inbox.len != 0 && a.relay.inbox.len == 0);
    d[12] = 99;
    assert(!relay_deliver(d, 16));
    d[12] = 0;
    assert(!relay_deliver(d, 16) && !relay_deliver(d, 5));
    // a load frame is 130-175 datagrams, drained by the reader before the owner pops: none may be lost
    d[12] = 222;
    for (int i = 0; i < 200; ++i) d[6] = (uint8_t) i, assert(relay_deliver(d, 16));
    size_t popped = 0;
    while (relay_inbox_pop(&b, got, &n)) if (n == 12 && popped++ >= 1) assert(got[6] == (uint8_t) (popped - 2));
    assert(popped == 201); // the 200 and the one from above
    relay_detach(&a);
    d[12] = 111;
    assert(!relay_deliver(d, 16)); // a dead instance's tag is dropped
    relay_detach(&b);
    // the instance table is full at RELAY_INST_MAX: the next attach is refused (and logged), not dropped quietly
    for (int i = 0; i < RELAY_INST_MAX; ++i) assert(relay_attach(&a));
    assert(!relay_attach(&b));
    relay_detach(&a);
    assert(relay_attach(&b));
    relay_detach(&b);
    // the freshness gate: a morale note since THIS load. The first load takes it; the second, with only the old value stored, waits for a new one
    static GameSrv c;
    cd_note(&c, 0x9C, 0, 100, 0);
    assert(!relay_hold_load(&c, 1000, 1));
    assert(relay_hold_load(&c, 2000, 1) && relay_hold_load(&c, 2000 + RELAY_LOAD_HOLD_MS - 1, 1)); // old morale, no fresh one: held
    cd_note(&c, 0x9C, 0, 100, 0);
    assert(!relay_hold_load(&c, 2500, 1));
}

// milestone: a transfer resets the relay's per-instance tables, the gadgets too: a gadget model the old map's 0x107 made is no F27 pass on the next map.
void test_reset_gadgets()
{
    static GameSrv srv;
    srv.relay.gadgets[7] = true;
    relay_reset(&srv);
    assert(!srv.relay.gadgets[7]);
}

// milestone: /pause is forwarded to the logic as 0x64, 1, the player id (5 bytes), and the client gets no reply (no "Invalid command").
void test_pause_command()
{
    static GameSrv srv;
    static GameSrvMsg got[4];
    assert(PLAYER_CMD_ARG_MAX == 48); // the engine's in_extra "100" (demodrive2 pins its side); milestone: 48 holds the longest knob id (36) and its value
    uint8_t d[5 + PLAYER_CMD_ARG_MAX];
    assert(relay_build_command(d, 1, 0x0102, "", 0) == 5 && d[0] == 0x64 && d[1] == 0 && d[2] == 1 && d[3] == 0x02 && d[4] == 0x01); // milestone's /pause, as it was
    assert(relay_build_command(d, 2, 0x0102, "Althea", 6) == 11 && d[2] == 2 && memcmp(d + 3, "Althea", 6) == 0 && d[9] == 0x02 && d[10] == 0x01);
    // milestone: the one list. /pause and /drive are commands, /drive takes a name (none: the clear), anything else (/dev, /pausex, /pause x) is not one.
    {
        char arg[PLAYER_CMD_ARG_MAX];
        size_t n = 9;
        uint16_t pa[] = {'p', 'a', 'u', 's', 'e'}, dr[] = {'d', 'r', 'i', 'v', 'e'}, dn[] = {'d', 'r', 'i', 'v', 'e', ' ', 'A', 'l', 't', 'h', 'e', 'a'};
        uint16_t px[] = {'p', 'a', 'u', 's', 'e', 'x'}, pp[] = {'p', 'a', 'u', 's', 'e', ' ', 'x'}, dv[] = {'d', 'e', 'v'}, dx[] = {'d', 'r', 'i', 'v', 'e', 'x'};
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = pa, .len = 5}, arg, &n) == 1 && n == 0);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = dr, .len = 5}, arg, &n) == 2 && n == 0);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = dn, .len = 12}, arg, &n) == 2 && n == 6 && memcmp(arg, "Althea", 6) == 0);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = px, .len = 6}, arg, &n) == -1);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = pp, .len = 7}, arg, &n) == -1);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = dv, .len = 3}, arg, &n) == -1);
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = dx, .len = 6}, arg, &n) == -1);
    }
    // milestone: /knob <id> <value> is code 3 and carries the whole line (the longest knob id is 36 bytes); a longer one is cut at the cap; /knobs is not it.
    {
        char arg[PLAYER_CMD_ARG_MAX];
        size_t n = 0;
        const char *line = "knob creature_attack_interval_mult_dummy 12.5", *bare = "knob", *plural = "knobs x";
        const char *wide = "knob 0123456789012345678901234567890123456789012345678999";
        uint16_t u[64];
        for (size_t i = 0; line[i]; ++i) u[i] = (uint16_t) line[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(line)}, arg, &n) == 3 && n == strlen(line) - 5 && memcmp(arg, line + 5, n) == 0);
        for (size_t i = 0; bare[i]; ++i) u[i] = (uint16_t) bare[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = 4}, arg, &n) == 3 && n == 0);
        for (size_t i = 0; plural[i]; ++i) u[i] = (uint16_t) plural[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = 7}, arg, &n) == -1);
        for (size_t i = 0; wide[i]; ++i) u[i] = (uint16_t) wide[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(wide)}, arg, &n) == 3 && n == PLAYER_CMD_ARG_MAX && memcmp(arg, wide + 5, n) == 0);
        uint8_t d[5 + PLAYER_CMD_ARG_MAX];
        assert(relay_build_command(d, 3, 0x0102, arg, n) == 5 + PLAYER_CMD_ARG_MAX && d[2] == 3 && d[3 + PLAYER_CMD_ARG_MAX] == 0x02);
    }
    // P1.2: /warp (code 4), /ogw <subcmd> [args] (code 5), and optional commands.txt data-driven commands.
    {
        char arg[PLAYER_CMD_ARG_MAX];
        size_t n = 0;
        uint16_t u[64];
        const char *w1 = "warp 2", *og1 = "ogw stats full", *og0 = "ogw", *ogx = "ogwx";
        for (size_t i = 0; w1[i]; ++i) u[i] = (uint16_t) w1[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(w1)}, arg, &n) == 4 && n == 1 && arg[0] == '2');
        for (size_t i = 0; og1[i]; ++i) u[i] = (uint16_t) og1[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(og1)}, arg, &n) == 5 && n == 10 && memcmp(arg, "stats full", 10) == 0);
        for (size_t i = 0; og0[i]; ++i) u[i] = (uint16_t) og0[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(og0)}, arg, &n) == 5 && n == 0);
        for (size_t i = 0; ogx[i]; ++i) u[i] = (uint16_t) ogx[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(ogx)}, arg, &n) == -1);

        const char *tmp = "/tmp/opentyria_p12_commands_test.txt";
        FILE *fp = fopen(tmp, "w");
        assert(fp != NULL);
        fputs("# comment line\n\nstats\nping 6 0\nhero 7 1\npause 9 0\n", fp);
        fclose(fp);
        assert(GameSrv_LoadPlayerCommandsFile(tmp) == 3); // pause duplicate skipped
        const char *c1 = "stats full", *c2 = "stats", *c3 = "ping", *c4 = "ping extra", *c5 = "hero 2";
        for (size_t i = 0; c1[i]; ++i) u[i] = (uint16_t) c1[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(c1)}, arg, &n) == 5 && n == 10 && memcmp(arg, "stats full", 10) == 0);
        for (size_t i = 0; c2[i]; ++i) u[i] = (uint16_t) c2[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(c2)}, arg, &n) == 5 && n == 5 && memcmp(arg, "stats", 5) == 0);
        for (size_t i = 0; c3[i]; ++i) u[i] = (uint16_t) c3[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(c3)}, arg, &n) == 6 && n == 0);
        for (size_t i = 0; c4[i]; ++i) u[i] = (uint16_t) c4[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(c4)}, arg, &n) == -1);
        for (size_t i = 0; c5[i]; ++i) u[i] = (uint16_t) c5[i];
        assert(GameSrv_ParsePlayerCommand((slice_uint16_t){.ptr = u, .len = strlen(c5)}, arg, &n) == 7 && n == 1 && arg[0] == '2');
        GameSrv_LoadPlayerCommandsFile(NULL);
        remove(tmp);
    }
    stbds_hmput(srv.connections, 22, ((GameConnection){.token = 22, .player_id = 2}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 22);
    uint16_t line[] = {'p', 'a', 'u', 's', 'e'};
    slice_uint16_t cmd = {.ptr = line, .len = 5};
    assert(GameSrv_HandleChatCommand(&srv, 2, cmd) == ERR_OK && test_sent(conn, got, 4) == 0);
    srv.world_frozen = true; // the logic died mid-pause: a lone player's load clears the hold; with two in, it stays
    stbds_hmput(srv.connections, 23, ((GameConnection){.token = 23, .player_id = 3}));
    GameSrv_HandleInstanceLoadRequestPlayers(&srv, 3, NULL);
    assert(srv.world_frozen);
    stbds_hmdel(srv.connections, 23);
    GameSrv_HandleInstanceLoadRequestPlayers(&srv, 2, NULL);
    assert(!srv.world_frozen);
}

// milestone: the hero panel's skill click (0x1C) and the other hero and call messages go to the logic; a message it does not use does not. Old: 0x1C was off the list.
void test_forward_list()
{
    uint16_t want[] = {0x15, 0x16, 0x1A, 0x1B, 0x1C, 0x23, 0x46, 0x27, 0x3E, 0x90};
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); ++i) assert(relay_forwards(want[i]));
    assert(!relay_forwards(0x1D) && !relay_forwards(0x24) && !relay_forwards(0x00));
    assert(relay_forwards(0x7E) && !relay_forwards(0x7D)); // bundle 6: ITEM_USE goes to the logic
    assert(relay_forwards(0x80) && relay_forwards(0x7F) && !relay_forwards(0x81)); // b9: an upgrade dropped on an item (0x80), then applied (0x7F)
    assert(relay_forwards(0x5C) && relay_forwards(0x5D) && relay_forwards(0x5E) && !relay_forwards(0x5F)); // b10 O4: the bar edit (set, load, swap)
    assert(relay_forwards(0x4D) && relay_forwards(0x6C) && !relay_forwards(0x4C)); // b10 O2: a merchant buy or sell (TRANSACT), identify with a kit
    assert(relay_forwards(0x4A) && GAME_CMSG_FORMATS[0x4A].unpack_size + 2 <= RELAY_FORWARD_MAX); // spec: TRANSACT's short form (the Sell page, every item whole: 0091f300), 147 B
    assert(relay_forwards(0x0E) && relay_forwards(0x0F) && !relay_forwards(0x10)); // spec: an attribute's - beside its + (the driven hero's window); a template load stays here
    assert(relay_forwards(0x77) && relay_forwards(0x78) && relay_forwards(0x79) && relay_forwards(0x7A) && relay_forwards(0x7B) && !relay_forwards(0x76)); // spec: the salvage session (open, cancel, done, materials, upgrade)
    assert(GAME_CMSG_FORMATS[0x0E].unpack_size == GAME_CMSG_FORMATS[0x0F].unpack_size); // the logic reads both by one layout
}

// B9: the 0x80 forward ends with the target's worn slot (OT's equipped bag order), 0xFF when she does not wear it, so the logic knows the armor
// piece by the client's item id. Old: no such byte (no relay_worn_slot).
void test_worn_slot()
{
    static GmPlayer p;
    p.bags.equipped_items.slot_count = EquippedItemSlot_Count;
    p.bags.equipped_items.items[EquippedItemSlot_Body] = 77, p.bags.equipped_items.items[EquippedItemSlot_Gloves] = 78;
    assert(relay_worn_slot(&p, 77) == EquippedItemSlot_Body && relay_worn_slot(&p, 78) == EquippedItemSlot_Gloves);
    assert(relay_worn_slot(&p, 79) == 0xFF && relay_worn_slot(&p, 0) == 0xFF && relay_worn_slot(NULL, 77) == 0xFF); // not worn, no item, no player
}

// B9: the upgrade session's server side (0x169 confirm, 0x16A open, 0x16B end) goes to one player only (F66), with an item id in range (F22)
// (OT's packer holds 0x16A's list to 3 ids). Old: all three were off the list.
static size_t test_session_one(GameSrv *srv, uint16_t h, uint32_t item, uint32_t count, uint16_t to)
{
    size_t n = GAME_SMSG_FORMATS[h].unpack_size;
    memset(srv->srv_msg.buffer, 0, n);
    memcpy(srv->srv_msg.buffer, &h, sizeof(h));
    srv->srv_msg.header = h;
    if (h == 0x169) memcpy(srv->srv_msg.buffer + 3, &item, sizeof(item));
    if (h == 0x16A || h == 0x163) memcpy(srv->srv_msg.buffer + 4, &item, sizeof(item)), memcpy(srv->srv_msg.buffer + 8, &count, sizeof(count));
    memcpy(srv->srv_msg.buffer + n, &to, sizeof(to));
    relay_route(srv, n + sizeof(to));
    return n;
}

void test_upgrade_session()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 31};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 31, ((GameConnection){.token = 31, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 31);
    test_session_one(&srv, 0x16A, 20101, 0, 0);
    assert(test_sent(one, got, 4) == 0); // the world: whose session? (F66)
    test_session_one(&srv, 0x16A, 0x10000, 0, 1);
    assert(test_sent(one, got, 4) == 0); // an id out of range (F22)
    test_session_one(&srv, 0x16A, 20101, 4, 1);
    assert(test_sent(one, got, 4) == 0); // more than 3 ids: the packer's own limit
    test_session_one(&srv, 0x16A, 20101, 0, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0x16A);
    test_session_one(&srv, 0x169, 20101, 0, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0x169);
    test_session_one(&srv, 0x16B, 0, 0, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0x16B);
    test_session_one(&srv, 0x16B, 0, 0, 0);
    assert(test_sent(one, got, 4) == 0); // the end too: one player's
}

// B10 O4: every forwarded message fits the forward's buffer, with the most a forward appends (0x90: 5 bytes) and the player id. Old: the buffer
// was 28 bytes, and 0x5D (a whole bar, 42) would overrun it.
void test_forward_fits()
{
    for (uint16_t h = 0; h < ARRAY_SIZE(GAME_CMSG_FORMATS); ++h) {
        if (relay_forwards(h)) assert(GAME_CMSG_FORMATS[h].unpack_size + 5 + sizeof(uint16_t) <= RELAY_FORWARD_MAX);
    }
}

// fix-spec (rev t10c): every map the logic can send a player to has a server row, with the map file the engine's maps.json names, or a
// transfer there is dropped (relay_transfer, F51) and the client stays. Old: rows for 146, 148, 161 and 162 only.
void test_reachable_maps()
{
    static const uint32_t want[][2] = {{145, 116016}, {146, 113021}, {147, 116025}, {148, 113021}, {160, 113190}, {161, 113355}, {162, 113437},
                                       {163, 113190}, {164, 116016}, {165, 113355}};
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); ++i) {
        GmMapConfig *c = GetMapConfigForMapId((MapId) want[i][0]);
        assert(c != NULL && c->map_file_id == want[i][1] && (uint32_t) c->map_id == want[i][0]);
    }
    // fix-spec (rev t10h3): an outpost is loaded straight too (a run's start, map travel: no transfer, no arrival), so its row spawns the
    // player at the engine's own start (placements.json's player row), or OT puts him near (0, 0) and the npcs the engine placed are out of sight.
    static const float starts[][3] = {{163, -6600.f, 1580.f}, {165, -500.f, 10000.f}};
    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); ++i) {
        GmMapConfig *c = GetMapConfigForMapId((MapId) (uint32_t) starts[i][0]);
        assert(c != NULL && c->n_spawnpoints == 1 && c->spawnpoints[0].x == starts[i][1] && c->spawnpoints[0].y == starts[i][2]);
    }
}

// B10 O2: the merchant window and its answers (0xC3 open, 0xC4 its owner, 0x84 the item ids, 0xF9 their prices, 0x85 the list's end, 0xCC done,
// 0xC6 refused) go to one player only (F66); 0xC4 names a live agent (F1), 0x84 only ids a 0x161 went out for (F22). Old: all were off the list.
static void test_merchant_one(GameSrv *srv, uint16_t h, uint32_t a, uint32_t b, uint16_t to)
{
    size_t n = GAME_SMSG_FORMATS[h].unpack_size;
    memset(srv->srv_msg.buffer, 0, n);
    srv->srv_msg.header = h;
    if (h == 0x84 || h == 0xF9) memcpy(srv->srv_msg.buffer + 2, &a, sizeof(a)), memcpy(srv->srv_msg.buffer + 6, &b, sizeof(b)); // count, the first id
    else if (h == 0xC4) memcpy(srv->srv_msg.buffer + 2, &a, sizeof(a));
    else if (h == 0xC3 || h == 0xCA || h == 0xC6) srv->srv_msg.buffer[2] = (uint8_t) a, memcpy(srv->srv_msg.buffer + 3, &b, sizeof(b));
    else srv->srv_msg.buffer[2] = (uint8_t) a;
    memcpy(srv->srv_msg.buffer + n, &to, sizeof(to));
    relay_route(srv, n + sizeof(to));
}

// spec: the salvage session's server side (0x163 open [u16 session, u32 item, up to 3 upgrade ids], 0x164 cancel, 0x165 done, 0x166 success,
// 0x167 [u8] kept) goes to one player only (F66), 0x163's item in range (F22). Old: all five were off the list.
void test_salvage_session()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 51};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 51, ((GameConnection){.token = 51, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 51);
    uint16_t hs[] = {0x163, 0x164, 0x165, 0x166, 0x167};
    for (size_t i = 0; i < sizeof(hs) / sizeof(hs[0]); ++i) {
        test_session_one(&srv, hs[i], 20101, 0, 0);
        assert(test_sent(one, got, 4) == 0); // the world: whose session? (F66)
        test_session_one(&srv, hs[i], 20101, 0, 1);
        assert(test_sent(one, got, 4) == 1 && got[0].header == hs[i]);
    }
    test_session_one(&srv, 0x163, 0x10000, 0, 1);
    assert(test_sent(one, got, 4) == 0); // an id out of range (F22)
    test_session_one(&srv, 0x163, 20101, 4, 1);
    assert(test_sent(one, got, 4) == 0); // more than 3 ids: the packer's own limit
}

// spec: a 0x161 [item, file, ..., u32 n_name at 33, 64 name units, u32 n_modifiers at 165, 64 modifiers] may carry modifiers: a kit's tool is its
// modifier 0x25E (the client's 00846f30 via 00844230; none = ITEM_TOOLS 10, the InvBag.cpp 576 assert on the kit's use). Up to the 64 the message holds.
void test_item_modifiers()
{
    static GameSrv srv;
    uint8_t m[425] = {0x61, 0x01, 0x87, 0x4E, 0, 0, 0xA0, 0x21, 0x05, 0x80, 29};
    uint32_t n = 1, tool = 0x25E80100;
    memcpy(m + 165, &n, sizeof(n)), memcpy(m + 169, &tool, sizeof(tool));
    assert(relay_check(&srv, m) == 0 && srv.relay.items[0x4E87]); // an identification kit with its tool
    n = 65, memcpy(m + 165, &n, sizeof(n));
    assert(relay_check(&srv, m) == 22); // more than the message holds
}

void test_merchant()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 41};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 41, ((GameConnection){.token = 41, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 41);
    srv.relay.items[20500] = true; // its 0x161 went out
    uint16_t hs[] = {0xC3, 0xCA, 0x85, 0xCC, 0xC6}; // spec: 0xCA opens the list window (008125b0)
    for (size_t i = 0; i < sizeof(hs) / sizeof(hs[0]); ++i) {
        test_merchant_one(&srv, hs[i], 1, 0, 0);
        assert(test_sent(one, got, 4) == 0); // the world: whose window? (F66)
        test_merchant_one(&srv, hs[i], 1, 0, 1);
        assert(test_sent(one, got, 4) == 1 && got[0].header == hs[i]);
    }
    test_merchant_one(&srv, 0x84, 1, 20500, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0x84);
    test_merchant_one(&srv, 0x84, 1, 20501, 1);
    assert(test_sent(one, got, 4) == 0); // an id the client has not heard of (F22)
    test_merchant_one(&srv, 0xF9, 1, 100, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0xF9);
    test_merchant_one(&srv, 0xC4, 90, 0, 1);
    assert(test_sent(one, got, 4) == 0); // an agent the client does not have (F1)
}

// B10 L2: the skill-list window's ids (0xE0 [u8 list, u32 n, the skills]) and its show (0xE1 [kind]) go to one player only (F66), every id within
// the client's skill table (F7). Old: both were off the list.
void test_skill_window()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 51};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 51, ((GameConnection){.token = 51, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 51);
    uint32_t ok[3] = {382, 346, 1}, bad[3] = {382, RELAY_SKILL_MAX + 1, 1};
    for (int pass = 0; pass < 4; ++pass) {
        uint16_t h = pass < 3 ? 0xE0 : 0xE1, to = pass == 0 ? 0 : 1;
        size_t n = GAME_SMSG_FORMATS[h].unpack_size;
        uint32_t count = 3;
        memset(srv.srv_msg.buffer, 0, n);
        srv.srv_msg.header = h;
        if (h == 0xE0) memcpy(srv.srv_msg.buffer + 3, &count, sizeof(count)), memcpy(srv.srv_msg.buffer + 7, pass == 2 ? bad : ok, sizeof(ok));
        else srv.srv_msg.buffer[2] = 0x10;
        memcpy(srv.srv_msg.buffer + n, &to, sizeof(to));
        relay_route(&srv, n + sizeof(to));
        size_t sent = test_sent(one, got, 4);
        if (pass == 0) assert(sent == 0); // the world: whose window? (F66)
        if (pass == 1) assert(sent == 1 && got[0].header == 0xE0);
        if (pass == 2) assert(sent == 0); // a skill past the client's table (F7)
        if (pass == 3) assert(sent == 1 && got[0].header == 0xE1);
    }
}

// spec: the trainer's page opens with 0xCB [10] to one player only (F66); any other type is dropped (F28). Old: 0xCB was off the list.
void test_trainer_page()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 52};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 52, ((GameConnection){.token = 52, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 52);
    size_t n = GAME_SMSG_FORMATS[0xCB].unpack_size;
    for (int pass = 0; pass < 3; ++pass) {
        uint16_t to = pass == 0 ? 0 : 1;
        memset(srv.srv_msg.buffer, 0, n);
        srv.srv_msg.header = 0xCB;
        srv.srv_msg.buffer[2] = pass == 2 ? 1 : 10;
        memcpy(srv.srv_msg.buffer + n, &to, sizeof(to));
        relay_route(&srv, n + sizeof(to));
        size_t sent = test_sent(one, got, 4);
        if (pass == 0) assert(sent == 0); // the world: whose page? (F66)
        if (pass == 1) assert(sent == 1 && got[0].header == 0xCB && got[0].buffer[2] == 10);
        if (pass == 2) assert(sent == 0); // not the trainer's type (F28)
    }
}

// spec: a tome's cards in the client's capture dialog (DlgSkillCapture): 0xD7 [n, skill ids] (0080fdc0), 0xD4 [] opens it (00812900), 0xD5 [] closes it, each to one
// player (F66), every id within the client's table (F7); its OK 0x5B [skill] (0091f950) and Cancel 0x5A [] (0091f920) go to the logic. Old: all off the lists.
// spec fix: 0xD8 [n, boss agents] (00812950; 0xD4 asserts bossCount 0): n 1..4 (F70), each a living agent (F1). Old: 0xD8 off the list.
void test_capture_dialog()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 53};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 53, ((GameConnection){.token = 53, .player_id = 1}));
    GameConnection *one = GameSrv_GetConnection(&srv, 53);
    uint32_t ok[3] = {382, 346, 1}, bad[3] = {382, RELAY_SKILL_MAX + 1, 1};
    srv.relay.agents[5] = RELAY_LIVE;
    players[1].agent_id = GameSrv_CreateAgent(&srv)->agent_id; // his own agent: OT's, not one the relay saw spawn
    assert(players[1].agent_id != 5 && !(srv.relay.agents[players[1].agent_id] & RELAY_LIVE));
    for (int pass = 0; pass < 10; ++pass) {
        uint16_t h = pass < 3 ? 0xD7 : pass == 3 ? 0xD4 : pass == 4 ? 0xD5 : 0xD8, to = pass == 0 ? 0 : 1;
        size_t n = GAME_SMSG_FORMATS[h].unpack_size;
        uint32_t count = pass == 5 || pass == 8 || pass == 9 ? 1 : pass == 6 ? 0 : pass == 7 ? 5 : 3, boss = pass == 8 ? 6 : pass == 9 ? players[1].agent_id : 5;
        memset(srv.srv_msg.buffer, 0, n);
        srv.srv_msg.header = h;
        if (h == 0xD8) memcpy(srv.srv_msg.buffer + 2, &count, sizeof(count)), memcpy(srv.srv_msg.buffer + 6, &boss, sizeof(boss));
        if (h == 0xD7) memcpy(srv.srv_msg.buffer + 2, &count, sizeof(count)), memcpy(srv.srv_msg.buffer + 6, pass == 2 ? bad : ok, sizeof(ok));
        memcpy(srv.srv_msg.buffer + n, &to, sizeof(to));
        relay_route(&srv, n + sizeof(to));
        size_t sent = test_sent(one, got, 4);
        if (pass == 0) assert(sent == 0); // the world: whose dialog? (F66)
        if (pass == 1) assert(sent == 1 && got[0].header == 0xD7);
        if (pass == 2) assert(sent == 0); // a skill past the client's table (F7)
        if (pass == 3) assert(sent == 1 && got[0].header == 0xD4);
        if (pass == 4) assert(sent == 1 && got[0].header == 0xD5);
        if (pass == 5) assert(sent == 1 && got[0].header == 0xD8); // one boss row: a living agent
        if (pass == 6 || pass == 7) assert(sent == 0); // no boss (the client asserts) or past the array (F70)
        if (pass == 8) assert(sent == 0); // not a living agent (F1)
        if (pass == 9) assert(sent == 1 && got[0].header == 0xD8); // the engine's row for a tome: the player's own agent (coordinator 16:50Z)
    }
    assert(relay_forwards(0x5B) && relay_forwards(0x5A) && !relay_forwards(0x59)); // the OK and the Cancel
}

// Bundle 6: a used-up item (the logic's 0x14D) goes to its owner alone and clears her backpack slot; for the world (F66), for an item
// she does not hold or item 0 (F23) nothing is sent and no bag changes. Old: 0x14D was off the list.
static size_t test_remove_one(GameSrv *srv, uint32_t item, uint16_t to)
{
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_ITEM_REMOVE & ~GAME_SMSG_MASK].unpack_size;
    GameSrv_BuildMsg(srv, GAME_SMSG_ITEM_REMOVE);
    srv->srv_msg.item_remove.stream_id = 1, srv->srv_msg.item_remove.item_id = item;
    memcpy(srv->srv_msg.buffer + n, &to, sizeof(to));
    relay_route(srv, n + sizeof(to));
    return n;
}

void test_item_remove()
{
    static GameSrv srv;
    static GmPlayer players[3];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 11};
    players[2] = (GmPlayer){.player_id = 2, .conn_token = 12};
    players[1].bags.backpack.slot_count = players[2].bags.backpack.slot_count = 20;
    players[1].bags.backpack.items[3] = 20101, players[2].bags.backpack.items[0] = 20102;
    srv.players.buffer = players, srv.players.size = 3;
    stbds_hmput(srv.connections, 11, ((GameConnection){.token = 11, .player_id = 1}));
    stbds_hmput(srv.connections, 12, ((GameConnection){.token = 12, .player_id = 2}));
    GameConnection *one = GameSrv_GetConnection(&srv, 11), *two = GameSrv_GetConnection(&srv, 12);
    test_remove_one(&srv, 20101, 0);
    assert(test_sent(one, got, 4) == 0 && test_sent(two, got, 4) == 0 && players[1].bags.backpack.items[3] == 20101); // the world: whose bag? (F66)
    test_remove_one(&srv, 20101, 2);
    assert(test_sent(two, got, 4) == 0 && players[1].bags.backpack.items[3] == 20101 && players[2].bags.backpack.items[0] == 20102); // not hers (F23)
    test_remove_one(&srv, 0, 1);
    assert(test_sent(one, got, 4) == 0 && players[1].bags.backpack.items[0] == 0); // item 0 is no item: an empty slot does not match it
    test_remove_one(&srv, 20101, 1);
    assert(test_sent(one, got, 4) == 1 && got[0].item_remove.item_id == 20101 && got[0].item_remove.stream_id == 1 && test_sent(two, got, 4) == 0);
    assert(players[1].bags.backpack.items[3] == 0 && players[2].bags.backpack.items[0] == 20102); // her slot is free, the other bag as it was
    test_remove_one(&srv, 20101, 1);
    assert(test_sent(one, got, 4) == 0); // once: it is gone
}

// milestone (the active-pause test): the logic's own 0x1E holds the world clock (delta 0) or releases it (any other). Held: the tick sends no 0x1E
// and starts from now when released (a small delta, not the whole pause). Old: the logic's 0x1E was off the list, nothing could hold the clock.
void test_world_hold()
{
    static GameSrv srv;
    static GameSrvMsg got[4];
    stbds_hmput(srv.connections, 21, ((GameConnection){.token = 21, .player_id = 1}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 21);
    srv.last_world_tick = 1000, srv.current_frame_time = 1100;
    GameSrv_WorldTick(&srv);
    assert(test_sent(conn, got, 4) == 1 && got[0].header == GAME_SMSG_WORLD_SIMULATION_TICK && got[0].world_simulation_tick.delta_ms == 100); // running: 100 ms
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_WORLD_SIMULATION_TICK].unpack_size;
    uint16_t world = 0;
    GameSrv_BuildMsg(&srv, GAME_SMSG_WORLD_SIMULATION_TICK);
    srv.srv_msg.world_simulation_tick.delta_ms = 0;
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    assert(srv.world_frozen && test_sent(conn, got, 4) == 0); // held, and the 0x1E itself is not relayed
    srv.current_frame_time = 11100;
    GameSrv_WorldTick(&srv);
    assert(test_sent(conn, got, 4) == 0 && srv.last_world_tick == 11100); // 10 s held: no 0x1E, the clock follows
    GameSrv_BuildMsg(&srv, GAME_SMSG_WORLD_SIMULATION_TICK);
    srv.srv_msg.world_simulation_tick.delta_ms = 1;
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    srv.current_frame_time = 11160;
    GameSrv_WorldTick(&srv);
    assert(!srv.world_frozen && test_sent(conn, got, 4) == 1 && got[0].world_simulation_tick.delta_ms == 60); // released: 60 ms, not 10 s
}

// F-1 stutter: a logic 0x29 (a foe's walk) goes out right after a 0x1E, as OT's own moves do (GmAgent.c UpdateAgentDestination ticks first). The
// client stamps a 0x29's arrival from its server-layer clock, which only a 0x1E moves (005fb100, 005fcae0); up to 500 ms stale, its drawn
// layer is past that arrival, gets no order and snaps onto the dest (00603060, 00602a10). Old: relayed as is, the clock up to 500 ms behind.
void test_relay_walk_tick()
{
    static GameSrv srv;
    static GameSrvMsg got[4];
    stbds_hmput(srv.connections, 21, ((GameConnection){.token = 21, .player_id = 1}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 21);
    srv.relay.agents[102] = RELAY_LIVE;
    srv.last_world_tick = 1000, srv.current_frame_time = 1300;
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_AGENT_MOVE_TO_POINT].unpack_size;
    uint16_t world = 0;
    GameSrv_BuildMsg(&srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    srv.srv_msg.move_agent_to_point.agent_id = 102;
    srv.srv_msg.move_agent_to_point.dest = (Vec2f){7354.31f, 1986.78f};
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    assert(test_sent(conn, got, 4) == 2 && got[0].header == GAME_SMSG_WORLD_SIMULATION_TICK && got[0].world_simulation_tick.delta_ms == 300); // the clock first: 300 ms
    assert(got[1].header == GAME_SMSG_AGENT_MOVE_TO_POINT && got[1].move_agent_to_point.agent_id == 102 && srv.last_world_tick == 1300);
    GameSrv_BuildMsg(&srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    srv.srv_msg.move_agent_to_point.agent_id = 102;
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    assert(test_sent(conn, got, 4) == 1 && got[0].header == GAME_SMSG_AGENT_MOVE_TO_POINT); // same frame: no 0x1E of 0 ms
}

// coop: the logic's datagrams end with a u16 target. 0: every connection (GW's world); a player id: that player's connection only (OT's
// own one-player send); an unknown id: none (F64). An owner's message (0x1C3, 0x13E) for the world: none (F66). A note for one player
// sets that player's value, the rest keep the default. Old: every datagram went to every connection, and the notes were one.
static size_t test_route_one(GameSrv *srv, uint16_t h, uint16_t to)
{
    size_t n = GAME_SMSG_FORMATS[h].unpack_size;
    GameSrv_BuildMsg(srv, h);
    memcpy(srv->srv_msg.buffer + n, &to, sizeof(to));
    relay_route(srv, n + sizeof(to));
    return n;
}

void test_route()
{
    static GameSrv srv;
    static GmPlayer players[3];
    static GameSrvMsg got[4];
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 11};
    players[2] = (GmPlayer){.player_id = 2, .conn_token = 12};
    srv.players.buffer = players, srv.players.size = 3;
    stbds_hmput(srv.connections, 11, ((GameConnection){.token = 11, .player_id = 1}));
    stbds_hmput(srv.connections, 12, ((GameConnection){.token = 12, .player_id = 2}));
    GameConnection *one = GameSrv_GetConnection(&srv, 11), *two = GameSrv_GetConnection(&srv, 12);
    test_route_one(&srv, 0xEF, 0);
    assert(test_sent(one, got, 4) == 1 && got[0].header == 0xEF && test_sent(two, got, 4) == 1); // the world: both
    test_route_one(&srv, 0xEF, 2);
    assert(test_sent(one, got, 4) == 0 && test_sent(two, got, 4) == 1); // player 2 only
    test_route_one(&srv, 0xEF, 9);
    assert(test_sent(one, got, 4) == 0 && test_sent(two, got, 4) == 0); // no such player
    srv.relay.agents[150] |= RELAY_LIVE; // the hero's agent, so only the owner rule can drop it
    GameSrv_BuildMsg(&srv, GAME_SMSG_PARTY_HERO_ADD);
    uint16_t hero[2] = {150, 0}; // agent 150; the target after it, 0: the world
    size_t hn = GAME_SMSG_FORMATS[GAME_SMSG_PARTY_HERO_ADD].unpack_size;
    memcpy(srv.srv_msg.buffer + 6, &hero[0], 2), memcpy(srv.srv_msg.buffer + hn, &hero[1], 2);
    relay_route(&srv, hn + 2);
    assert(test_sent(one, got, 4) == 0 && test_sent(two, got, 4) == 0); // whose party: not the world's (F66)
    memcpy(srv.srv_msg.buffer + 6, &hero[0], 2), hero[1] = 1, memcpy(srv.srv_msg.buffer + hn, &hero[1], 2);
    srv.srv_msg.header = GAME_SMSG_PARTY_HERO_ADD;
    players[1].party_id = 7;
    relay_route(&srv, hn + 2);
    assert(test_sent(one, got, 4) == 1 && got[0].add_party_hero.party_id == 7 && got[0].add_party_hero.owner_player_id == 1 && test_sent(two, got, 4) == 0); // player 1's party
    size_t cn = GAME_SMSG_FORMATS[GAME_SMSG_PARTY_HENCHMAN_ADD].unpack_size;
    srv.srv_msg.header = GAME_SMSG_PARTY_HENCHMAN_ADD;
    memset(srv.srv_msg.buffer + 2, 0, cn - 2), memcpy(srv.srv_msg.buffer + 4, &hero[0], 2), memcpy(srv.srv_msg.buffer + cn, &hero[1], 2); // an empty name
    assert(relay_check(&srv, srv.srv_msg.buffer) == 14); // F14: an empty name drops
    uint16_t nm[3] = {2, 0, 0x108};
    memcpy(srv.srv_msg.buffer + 6, nm, sizeof(nm)); // a coded name: length 2, first char 0x108
    relay_route(&srv, cn + 2);
    assert(test_sent(one, got, 4) == 1 && relay_u16(got[0].buffer + 2) == 7 && relay_u16(got[0].buffer + 4) == 150 && test_sent(two, got, 4) == 0); // a henchman's row: player 1's party
    srv.relay.agents[150] = 0;
    relay_route(&srv, cn + 2);
    assert(test_sent(one, got, 4) == 0); // no live agent, no row (F1)
    srv.relay.agents[150] |= RELAY_LIVE; // protocol notes's effect and cast packets: a live agent passes, a gone one is F1
    assert(relay_check(&srv, (uint8_t[24]){0x42, 0, 150, 0, 0, 0, 0xBE, 1}) == 0 && relay_check(&srv, (uint8_t[24]){0x44, 0, 150, 0, 0, 0, 3}) == 0);
    assert(relay_check(&srv, (uint8_t[24]){0xF0, 0, 150, 0, 0, 0, 0}) == 0 && relay_check(&srv, (uint8_t[24]){0xE2, 0, 150, 0, 0, 0, 0xBE, 1}) == 0);
    uint8_t h74[96] = {0x74, 0, 38, 0, 5, 1, 0, 0x6C, 0x87, 1, 0, 0}; // milestone: 0x74 is the hero row (replaces 0x73): hero 38, level 5, file 99180, a name of 3 chars at m + 61
    h74[61] = 3;
    assert(relay_check(&srv, h74) == 0 && srv.relay.heroes[38]); // the record 0x72 and 0x1C3 need
    srv.relay.agents[150] |= RELAY_LIVE, srv.relay.points[150] = true;
    assert(relay_check(&srv, (uint8_t[24]){0x72, 0, 38, 0, 150, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}) == 31 && !srv.relay.linked[150]); // spec F31: inventory id 0 is no stream: her K-window tab asserts 'inventory'
    assert(relay_check(&srv, (uint8_t[8]){0x44, 1, 1, 0, 1}) == 29 && relay_check(&srv, (uint8_t[8]){0x44, 1, 0x1C, 1, 0}) == 29); // F29: OT's own stream 1; not a hero's (is_hero 0)
    assert(relay_check(&srv, (uint8_t[8]){0x44, 1, 0x1C, 1, 1}) == 0 && srv.relay.streams[284] && relay_check(&srv, (uint8_t[8]){0x44, 1, 0x1C, 1, 1}) == 30); // her stream 284 opens once; a second open asserts 0x7da (F30)
    assert(!srv.relay.linked[150] && relay_check(&srv, (uint8_t[24]){0x72, 0, 38, 0, 150, 0, 0, 0, 0x1C, 1, 0, 0, 0, 0, 0, 0}) == 0 && srv.relay.linked[150]); // milestone: a 0x72 that passes is the link F19 asks for (spec: naming her stream)
    srv.relay.linked[150] = false, srv.relay.points[150] = false;
    h74[7] = h74[8] = h74[9] = 0;
    assert(relay_check(&srv, h74) == 18); // F18: file id 0
    h74[7] = 1;
    h74[61] = 33;
    assert(relay_check(&srv, h74) == 16); // F16: a name longer than the 32 slots
    h74[61] = 3;
    h74[2] = 0x00; h74[3] = 0x01;
    assert(relay_check(&srv, h74) == 16); // F16: hero id past the table
    srv.relay.heroes[38] = false;
    uint8_t n9b[96] = {0x9B, 0, 150, 0, 0, 0, 5, 0, 0, 0, 0x08, 0x01, 0x07, 0x01, 'A', 0, 1, 0}; // milestone: 0x9B names a live agent: length 5, the literal 0x108 0x107 'A' 0x1
    assert(relay_check(&srv, n9b) == 0);
    n9b[10] = 'A'; n9b[11] = 0;
    assert(relay_check(&srv, n9b) == 14); // F14: not a coded name
    n9b[10] = 0x08; n9b[11] = 0x01; n9b[2] = 151;
    assert(relay_check(&srv, n9b) == 1); // F1: an agent that is not live
    assert(relay_check(&srv, (uint8_t[24]){0xCF, 0, 150, 0, 0, 0, 25}) == 0 && relay_check(&srv, (uint8_t[24]){0xD0, 0, 150}) == 0); // milestone: adrenaline
    assert(relay_check(&srv, (uint8_t[24]){0xEF, 0, 255, 0, 0, 0, 255}) == 0); // milestone round 3: live's 0xEF [255, 255] after the 0xE9
    assert(relay_check(&srv, (uint8_t[24]){0xD2, 0, 150, 0, 0, 0, 0x4B, 1}) == 0 && relay_check(&srv, (uint8_t[24]){0xD2, 0, 150, 0, 0, 0, 0xFF, 0xFF}) == 7);
    srv.relay.agents[150] = 0;
    assert(relay_check(&srv, (uint8_t[24]){0xCF, 0, 150, 0, 0, 0, 25}) == 1 && relay_check(&srv, (uint8_t[24]){0xD0, 0, 150}) == 1 && relay_check(&srv, (uint8_t[24]){0xD2, 0, 150, 0, 0, 0, 0x4B, 1}) == 1);
    assert(relay_check(&srv, (uint8_t[24]){0x42, 0, 150, 0, 0, 0, 0xBE, 1}) == 1 && relay_check(&srv, (uint8_t[24]){0x44, 0, 150, 0, 0, 0, 3}) == 1);
    assert(relay_check(&srv, (uint8_t[24]){0xF0, 0, 150, 0, 0, 0, 0}) == 1 && relay_check(&srv, (uint8_t[24]){0xE2, 0, 150, 0, 0, 0, 0xBE, 1}) == 1);
    assert(relay_check(&srv, (uint8_t[16]){0x40, 0x01, 0x01}) == 0 && relay_check(&srv, (uint8_t[16]){0x40, 0x01, 0x02}) == 67); // 0x140 gold: OT's stream 1; live's 2 drops (F67)
    static RelayNote keep[0x100];
    memcpy(keep, srv.relay.note, sizeof(keep));
    srv.relay.note[0].own[0] = 100;
    uint8_t note[14] = {0x9F, 0, 42, 0, 0, 0, 0, 0, 0, 0, 140};
    assert(relay_own(&srv, note, 2));
    assert(relay_own_of(&srv, 2, 0) == 140 && relay_own_of(&srv, 1, 0) == 100); // player 2's max health; player 1 keeps the default
    memcpy(srv.relay.note, keep, sizeof(keep));
    stbds_hmfree(srv.connections);
}

// quest-log step A: 0x49 (a quest into the log) and 0x4C (its text) pass with coded strings, F14 with an empty one; they were off the list (F99).
void test_quest_add()
{
    static GameSrv srv;
    static uint8_t m[600];
    memset(m, 0, sizeof(m));
    m[0] = 0x49;
    for (size_t at = 22; at <= 62; at += 20) m[at] = 3, m[at + 4] = 0x08, m[at + 5] = 0x01; // a u32 length, then 0x108: a literal
    assert(relay_check(&srv, m) == 0);
    m[62] = 0; // the npc's string empty
    assert(relay_check(&srv, m) == 14);
    memset(m, 0, sizeof(m));
    m[0] = 0x4C;
    m[6] = 3, m[10] = 0x08, m[11] = 0x01;
    assert(relay_check(&srv, m) == 14); // objectives empty
    m[266] = 3, m[270] = 0x08, m[271] = 0x01;
    assert(relay_check(&srv, m) == 0);
    for (size_t i = 0; i < 3; ++i) assert(relay_check(&srv, (uint8_t[16]){(uint8_t[]){0x4A, 0x4D, 0x52}[i]}) == 0); // step B's REWARD tick
    memset(m, 0, sizeof(m));
    m[0] = 0x80, m[1] = 0x01;
    assert(relay_check(&srv, m) == 14); // 0x180: an empty label drops (F14)
    m[2] = 3, m[6] = 0x08, m[7] = 0x01;
    assert(relay_check(&srv, m) == 0 && relay_check(&srv, (uint8_t[16]){0x7E, 0x01}) == 0); // the countdown and its stop pass
    srv.relay.agents[160] |= RELAY_LIVE;
    for (size_t i = 0; i < 5; ++i) { // milestone: the movement set on a live agent passes; on none, F1; a NaN, F5
        uint8_t h = (uint8_t[]){0x25, 0x27, 0x2A, 0x2B, 0x2E}[i], k[24] = {h, 0, 160};
        assert(relay_check(&srv, k) == 0);
        k[2] = 161;
        assert(relay_check(&srv, k) == 1);
        k[2] = 160, memcpy(k + 6, &(float){NAN}, 4);
        assert(relay_check(&srv, k) == 5);
    }
    srv.relay.items[900] = true; // milestone: a drop's owner, 0x135 [item, u16 agent, u32]: item known, owner live
    srv.relay.agents[160] |= RELAY_LIVE;
    uint8_t own[16] = {0x35, 0x01, 0x84, 0x03, 0, 0, 160, 0};
    assert(relay_check(&srv, own) == 0);
    own[6] = 161;
    assert(relay_check(&srv, own) == 1);
    own[6] = 160, own[2] = 0x85;
    assert(relay_check(&srv, own) == 23);
    uint8_t cls[16] = {0x5A, 0x01, 0x84, 0x03, 0, 0, 2};
    assert(relay_check(&srv, cls) == 0);
    cls[2] = 0x85;
    assert(relay_check(&srv, cls) == 23);
    srv.relay.items[900] = false;
    srv.relay.agents[160] = 0;
}

// milestone: protocol notes's load and step, 0x50 [quest, log_state, three string_16[8], map], 0x54 [quest, string_16[128]], 0x51 and 0x53 [quest, marker, plane, map]; they were off the list.
void test_quest_load()
{
    static GameSrv srv;
    static uint8_t m[600];
    memset(m, 0, sizeof(m));
    m[0] = 0x50;
    for (size_t at = 10; at <= 50; at += 20) m[at] = 3, m[at + 4] = 0x08, m[at + 5] = 0x01;
    assert(relay_check(&srv, m) == 0);
    m[30] = 0; // the name empty
    assert(relay_check(&srv, m) == 14);
    memset(m, 0, sizeof(m));
    m[0] = 0x54;
    assert(relay_check(&srv, m) == 14); // the objective empty
    m[6] = 3, m[10] = 0x08, m[11] = 0x01;
    assert(relay_check(&srv, m) == 0);
    for (size_t i = 0; i < 2; ++i) assert(relay_check(&srv, (uint8_t[16]){(uint8_t[]){0x51, 0x53}[i]}) == 0);
}

// tomes: protocol notes's learn tick, 0xDC [skill, count], 0x1C [skill, u8], 0xDE [skill]; they were off the list (F99).
void test_skill_learn()
{
    static GameSrv srv;
    uint8_t m[16] = {0x1C, 0, 0x28, 0x01}; // skill 296
    assert(relay_check(&srv, m) == 0);
    m[0] = 0xDE;
    assert(relay_check(&srv, m) == 0);
    m[0] = 0xDC;
    assert(relay_check(&srv, m) == 63); // count 0
    m[4] = 1;
    assert(relay_check(&srv, m) == 0);
    for (size_t i = 0; i < 3; ++i) {
        uint8_t big[16] = {(uint8_t[]){0x1C, 0xDC, 0xDE}[i], 0, 0xAB, 0x0D, 1}; // skill 0xDAB, past RELAY_SKILL_MAX
        assert(relay_check(&srv, big) == 7);
    }
}

// protocol notes's party size and leader (the bridge's pair), off the list (F99) until now.
void test_party_size()
{
    static GameSrv srv;
    assert(relay_check(&srv, (uint8_t[16]){0xB0, 0, 31, 0, 1}) == 0);
    assert(relay_check(&srv, (uint8_t[16]){0xB1, 0, 31, 0, 31, 0}) == 0);
}

// protocol notes's secondary pick: 0xB6, 0xB7, 0xA6 on a live agent with professions 0..10, 0xDB with at most 128 words.
void test_profession_pick()
{
    static GameSrv srv;
    srv.relay.agents[31] = RELAY_LIVE;
    assert(relay_check(&srv, (uint8_t[16]){0xB6, 0, 31, 0, 0, 0, 32}) == 0);
    assert(relay_check(&srv, (uint8_t[16]){0xB7, 0, 31, 0, 0, 0, 2, 5, 0}) == 0);
    assert(relay_check(&srv, (uint8_t[16]){0xA6, 0, 31, 0, 0, 0, 2, 5}) == 0);
    assert(relay_check(&srv, (uint8_t[16]){0xB7, 0, 32, 0, 0, 0, 2, 5, 0}) == 1 && relay_check(&srv, (uint8_t[16]){0xA6, 0, 32, 0, 0, 0, 2, 5}) == 1); // no such agent
    assert(relay_check(&srv, (uint8_t[16]){0xB7, 0, 31, 0, 0, 0, 2, 11, 0}) == 68 && relay_check(&srv, (uint8_t[16]){0xA6, 0, 31, 0, 0, 0, 11, 5}) == 68);
    assert(relay_check(&srv, (uint8_t[16]){0xDB, 0, 14}) == 0 && relay_check(&srv, (uint8_t[16]){0xDB, 0, 129}) == 69);
    srv.relay.agents[31] = 0;
}

// milestone: a slash line the server does not know gets no reply. OT answered each with a 0x5D to every connection and a 0x5E to the sender, a green
// "Unknown command" on screen; rh1's client sent one every 30 s.
void test_unknown_command()
{
    static GameSrv srv;
    static GmPlayer players[2];
    static GameSrvMsg got[4];
    uint16_t cmd[3] = {'f', 'o', 'o'};
    slice_uint16_t line = {.ptr = cmd, .len = 3};
    players[1] = (GmPlayer){.player_id = 1, .conn_token = 11};
    srv.players.buffer = players, srv.players.size = 2;
    stbds_hmput(srv.connections, 11, ((GameConnection){.token = 11, .player_id = 1}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 11);
    assert(GameSrv_HandleChatCommand(&srv, 1, line) == ERR_OK);
    assert(test_sent(conn, got, 4) == 0);
    stbds_hmfree(srv.connections);
}

// milestone (rh3 launch 1, the server aborted at its 17th connection: GmIdTable.h GmIdAllocate assert header->freed): a table past its first
// 64 ids hands out the new half's ids, each once; and a player that leaves frees its bags' items, so 20 zone changes of a character with
// 4 items keep the item table at its first 64. Old: the 64th id asserted, and every leave kept its items.
void test_id_table_grow()
{
    static GmIdTable(GmItem) t;
    static uint8_t seen[300];
    for (uint32_t i = 0; i < 200; ++i) {
        uint32_t id = GmIdAllocate(&t.base, sizeof(t.buffer[0]));
        assert(id != 0 && id < 300 && !seen[id]);
        seen[id] = 1;
    }
    assert(t.size == 256);
    for (uint32_t id = 1; id < 201; ++id) GmIdFree(&t.base, id, sizeof(t.buffer[0]));
    for (uint32_t i = 0; i < 200; ++i) assert(GmIdAllocate(&t.base, sizeof(t.buffer[0])) != 0);
    GmIdTableFree(&t.base);

    static GameSrv srv;
    for (int load = 0; load < 100; ++load) { // milestone: 100 loads, and each one's party: past 63 leaked ids either table would grow
        GmPlayer *player = GameSrv_CreatePlayer(&srv, 0, (GmUuid){0}, (GmUuid){0});
        GameSrv_CreatePlayerParty(&srv, player);
        player->bags.bags[0].bag_id = 1;
        player->bags.bags[0].slot_count = 4;
        for (int k = 0; k < 4; ++k) player->bags.bags[0].items[k] = GameSrv_AllocateItem(&srv)->item_id;
        GameSrv_RemovePlayer(&srv, player->player_id);
    }
    assert(srv.items.size == 64);
    assert(srv.parties.size == 64);
}

// milestone: the world map (M) needs the cartography dims at every load (the client clears them at each): one 0x8B [64, 128, 0] before the
// load's finish. Old: none sent, and M failed the map view's width check (256 = width x 4) and stopped the client.
void test_cartography_at_load()
{
    static GameSrv srv;
    static GameSrvMsg got[4096];
    static GameConnection one;
    GameSrv_SendCartographyBegin(&srv, &one);
    assert(test_sent(&one, got, 4) == 1 && got[0].header == GAME_SMSG_CARTOGRAPHY_BEGIN);
    assert(got[0].cartography_begin.width * 4 == 256); // the map view's width for our maps
    assert(got[0].cartography_begin.width % 32 == 0 && got[0].cartography_begin.width >= 46); // the continent's 46 cells, whole words
    assert(got[0].cartography_begin.height == 128 && got[0].cartography_begin.length == 0);

    GmPlayer *player = GameSrv_CreatePlayer(&srv, 41, (GmUuid){0}, (GmUuid){0});
    player->agent_id = GameSrv_CreateAgent(&srv)->agent_id; // no map in a test: the spawn pick is skipped
    GameSrv_CreatePlayerParty(&srv, player);
    stbds_hmput(srv.connections, 41, ((GameConnection){.token = 41, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 41);
    for (int load = 0; load < 2; ++load) { // a second load (a zone change) sends it again
        assert(GameSrv_HandleInstanceLoadRequestPlayers(&srv, player->player_id, NULL) == ERR_OK);
        size_t n = test_sent(conn, got, 4096), seen = 0, at = 0;
        assert(n < 4096); // the whole load was read
        for (size_t i = 0; i < n; ++i) {
            if (got[i].header == GAME_SMSG_CARTOGRAPHY_BEGIN) ++seen, at = i;
        }
        assert(seen == 1 && got[at].cartography_begin.width == 64);
        for (size_t i = 0; i < at; ++i) assert(got[i].header != GAME_SMSG_INSTANCE_LOAD_FINISH);
    }
}

// milestone: an id table's grow is a realloc, so a pointer into it held across an allocate dangles. The one caller that did: a drop held the
// player's agent across the item agent's CreateAgent. Here that CreateAgent is the one that grows the agents table (63 live before it);
// the item agent must still land beside the player. Old: it read the freed buffer (an ASan build reports the use after free).
void test_drop_item_agents_grow()
{
    static GameSrv srv;
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 0, (GmUuid){0}, (GmUuid){0});
    GmAgent *agent = GameSrv_CreateAgent(&srv);
    player->agent_id = agent->agent_id;
    agent->position.v2 = (Vec2f){ 1000.f, -2000.f };
    agent->position.plane = 3;
    while (srv.agents.free_head != 0) GameSrv_CreateAgent(&srv);
    GmItem *item = GameSrv_AllocateItem(&srv);
    item->quantity = 1;
    player->bags.bags[BagModelId_Backpack].bag_id = 1;
    player->bags.bags[BagModelId_Backpack].slot_count = 1;
    player->bags.bags[BagModelId_Backpack].items[0] = item->item_id;

    GameSrv_DropItem msg = { .item_id = item->item_id, .count = 1 };
    assert(GameSrv_HandleDropItem(&srv, player->player_id, &msg) == ERR_OK);
    assert(srv.agents.size == 128);
    GmAgent *dropped = &srv.agents.buffer[64];
    assert(dropped->agent_type == AgentType_Item && dropped->model_id == item->item_id);
    assert(dropped->position.v2.x == 1030.f && dropped->position.v2.y == -1970.f && dropped->position.plane == 3);
}

// milestone: PathNearest never snaps onto a trapezoid of no height. 146 (map file 113021): (6101, -2033) is a rock between two
// trapezoids, and the nearest was the y -2016 sliver (x 1536..6816, yt == yb), which no way reaches: milestone's walk from there
// found no way to anywhere. OT_TEST_DAT names the dat (else the forge's snapshot); without one the case is skipped.
void test_nearest_no_sliver()
{
    static FileArchive fa;
    static GmMapContext mc;
    array_uint8_t c = {0};
    const char *dat = getenv("OT_TEST_DAT") ? getenv("OT_TEST_DAT") : "./local";
    if (FaOpen(&fa, dat) != 0) {
        printf("test_nearest_no_sliver: no dat at %s, skipped\n", dat);
        return;
    }
    assert(FaGetFile(&fa, 113021, &c) == 0 && GmImportMap(&mc, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) == 0);
    GmPos rock = {0}, chest = {0}, start = {0};
    rock.x = 6101.f, rock.y = -2033.f;
    chest.x = 6000.f, chest.y = -5568.f;
    start.x = 7319.f, start.y = 3343.f;
    GmPos at = PathNearest(&mc.path, rock);
    PathTrapezoid *t = PathFindTrapezoid(&mc.path, at);
    assert(t != NULL && t->yt > t->yb); // on a trapezoid with height
    assert(fabsf(at.x - rock.x) < 60.f && fabsf(at.y - rock.y) < 60.f); // still beside the rock
    WaypointArray w = {0};
    assert(PathFinding(&mc.path, at, PathNearest(&mc.path, chest), &w)); // the walk from there (milestone's) has a way
    w = (WaypointArray) {0};
    assert(PathFinding(&mc.path, PathNearest(&mc.path, start), at, &w)); // and a walk to there
    GmPos kept = PathNearest(&mc.path, start);
    assert(kept.x == start.x && kept.y == start.y && kept.plane == 0); // a held point is kept as it is
}

// milestone: the city's (148) spawn lies on its map file's pathing, and a walk leaves it. Old (6900, 5500): in no trapezoid, so the player stood
// in a wall and every click said "PathFinding failed". Same dat rule as above: without one the pathing half is skipped, the value is pinned.
void test_spawn_on_pathing()
{
    GmMapConfig *cfg = GetMapConfigForMapId((MapId) 148);
    assert(cfg != NULL && cfg->n_spawnpoints == 1 && cfg->map_file_id == 113021);
    GmPos spawn = {0};
    spawn.x = cfg->spawnpoints[0].x, spawn.y = cfg->spawnpoints[0].y;
    assert(fabsf(spawn.x - 9781.19f) < 0.01f && fabsf(spawn.y - 7863.19f) < 0.01f); // the live fast-travel arrival
    static FileArchive fa;
    static GmMapContext mc;
    array_uint8_t c = {0};
    const char *dat = getenv("OT_TEST_DAT") ? getenv("OT_TEST_DAT") : "./local";
    if (FaOpen(&fa, dat) != 0) {
        printf("test_spawn_on_pathing: no dat at %s, pathing half skipped\n", dat);
        return;
    }
    assert(FaGetFile(&fa, cfg->map_file_id, &c) == 0 && GmImportMap(&mc, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) == 0);
    PathTrapezoid *t = PathFindTrapezoid(&mc.path, spawn);
    assert(t != NULL && t->yt > t->yb); // inside a trapezoid with height, not snapped to one
    GmPos old = {0};
    old.x = 6900.f, old.y = 5500.f;
    assert(PathFindTrapezoid(&mc.path, old) == NULL); // the old spawn: in no trapezoid (the check can tell)
    GmPos away = {0};
    away.x = 7378.f, away.y = 5429.f; // the portal back to 146
    WaypointArray w = {0};
    assert(PathFinding(&mc.path, spawn, PathNearest(&mc.path, away), &w)); // a walk leaves the spawn

    // One spawn path: a map's own spawnpoint is snapped like a transfer's arrival. A row off the pathing (the old city point) spawns on it,
    // a row on it is kept, and a map with no row ((0, 0)) still lands on the pathing.
    static GameSrv srv;
    static GmPlayer player;
    srv.map_context = mc;
    GmMapConfig bad = {.map_id = (MapId) 148, .map_file_id = 113021, .n_spawnpoints = 1, .spawnpoints = {old}};
    srv.map_static_config = &bad;
    GmPos got = GameSrv_PickSpawn(&srv, &player);
    PathTrapezoid *gt = PathFindTrapezoid(&mc.path, got);
    assert(gt != NULL && gt->yt > gt->yb); // the off-pathing row spawns on the pathing
    assert(fabsf(got.x - old.x) < 500.f && fabsf(got.y - old.y) < 500.f); // near the row, not elsewhere
    srv.map_static_config = cfg;
    got = GameSrv_PickSpawn(&srv, &player);
    assert(got.x == spawn.x && got.y == spawn.y); // a row on the pathing is kept as it is
    GmMapConfig none = {.map_id = (MapId) 161, .map_file_id = 113021};
    srv.map_static_config = &none;
    got = GameSrv_PickSpawn(&srv, &player);
    assert(PathFindTrapezoid(&mc.path, got) != NULL); // no row: (0, 0) snapped, with a loud line
}

// spec 9 (GWPS, public domain, eb1381d docs/test-log.md:635-660 and GmMapsConfig.c): the eleven maps' (145-148, 160-166) pathing as the live client holds
// it (planes / trapezoids, read by GWPS's probe in each map) and a point a tester stood on in each, on plane 0. Our import of each map's file must
// give the same counts and put the point on plane 0's pathing. 166 has no row of ours: its file is GWPS's twin. Same dat rule as above.
// Two known gaps (gap = 1), each its own job: the row is pinned to OUR import (ours planes / traps / point on), so any change, better or worse,
// fails until the row is reworked (rev 15:58Z). When 147's file is found: their import of the client's file reads 6890, the client 6889.
// 164: ours is 116016 (51 / 5246, the point off it; maps.json's note puts the abbey on map145's strip); the client's counts are 113021's and the
// point is on 113021 (checked below). 147: our 116025 is 30 / 3233, not the client's 48 / 6889; our dat has no key with bit 31 (GWPS's
// 0x8001C539), so the Northlands file in our dat is still unknown: find it before 147 is unparked.
void test_import_counts()
{
    static const struct { uint32_t map, planes, traps; float x, y; int gap; uint32_t our_planes, our_traps; bool our_on; } want[] = {
        {148, 58, 6120, 9541.873f, 4796.456f}, {146, 58, 6120, 6602.f, 4485.f}, {164, 58, 6120, -12078.813f, -8452.183f, 1, 51, 5246, false},
        {145, 51, 5246, 14442.f, 2135.f}, {160, 45, 4772, -7492.531f, 1454.671f}, {163, 45, 4772, -6479.301f, 1795.212f},
        {161, 18, 5241, 633.f, 7270.f}, {165, 18, 5241, 12.172f, 9910.412f}, {162, 24, 5267, 22614.f, 6849.f},
        {166, 24, 5267, 22697.885f, 10275.67f}, {147, 48, 6889, -11679.181f, -16305.796f, 1, 30, 3233, true}};
    static FileArchive fa;
    const char *dat = getenv("OT_TEST_DAT") ? getenv("OT_TEST_DAT") : "./local";
    if (FaOpen(&fa, dat) != 0) {
        printf("test_import_counts: no dat at %s, skipped\n", dat);
        return;
    }
    int bad = 0;
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); ++i) {
        GmMapConfig *cfg = GetMapConfigForMapId((MapId) want[i].map);
        uint32_t file = cfg != NULL ? cfg->map_file_id : 113437; // 166: 0x1BB1D
        static GmMapContext mc;
        memset(&mc, 0, sizeof(mc));
        array_uint8_t c = {0};
        if (FaGetFile(&fa, file, &c) != 0 || GmImportMap(&mc, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) != 0) {
            printf("test_import_counts: map %u file %u does not load\n", want[i].map, file);
            ++bad;
            continue;
        }
        uint32_t planes = (uint32_t) mc.path.static_data.planes.len, traps = mc.path.static_data.traps_count;
        GmPos at = {0};
        at.x = want[i].x, at.y = want[i].y;
        bool on = PathFindTrapezoid(&mc.path, at) != NULL;
        bool ok = want[i].gap ? planes == want[i].our_planes && traps == want[i].our_traps && on == want[i].our_on
                              : planes == want[i].planes && traps == want[i].traps && on;
        if (want[i].gap || !ok)
            printf("test_import_counts: %s%smap %u file %u: %u planes / %u traps (client %u / %u), point %s plane 0\n", want[i].gap ? "GAP " : "",
                   ok ? "" : "CHANGED ", want[i].map, file, planes, traps, want[i].planes, want[i].traps, on ? "on" : "off");
        bad += !ok;
    }
    static GmMapContext abbey;
    array_uint8_t c = {0};
    GmPos at = {0};
    at.x = -12078.813f, at.y = -8452.183f;
    assert(FaGetFile(&fa, 113021, &c) == 0 && GmImportMap(&abbey, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) == 0);
    assert(PathFindTrapezoid(&abbey.path, at) != NULL); // 164's point stands on 113021
    fflush(stdout);
    assert(bad == 0);
}

// spec 9 (GWPS GmChat.c:51, 73): a chat line longer than one message's 122 code points goes out in fragments of at most 122, in order. Old: each
// pass built from the whole line, so any line over 122 failed the builder's length check (an assert; a NULL buffer and an unset size without one).
void test_chat_fragments()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    stbds_hmput(srv.connections, 53, ((GameConnection){.token = 53}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 53);
    static uint16_t line[300];
    for (size_t i = 0; i < 300; ++i)
        line[i] = (uint16_t) (0x100 + i);
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 0)
            GameSrv_SendChatMessageCore(&srv, conn, (slice_uint16_t) {.ptr = line, .len = 300});
        else
            GameSrv_BroadcastChatMessageCore(&srv, (slice_uint16_t) {.ptr = line, .len = 300});
        assert(test_sent(conn, got, 8) == 3);
        size_t at = 0;
        for (size_t f = 0; f < 3; ++f) {
            GameSrv_ChatMessageCore *m = &got[f].chat_message_core;
            assert(m->header == GAME_SMSG_CHAT_MESSAGE_CORE && m->msg_len == (f < 2 ? 122u : 56u));
            assert(memcmp(m->msg_buf, line + at, m->msg_len * sizeof(uint16_t)) == 0);
            at += m->msg_len;
        }
    }
}

// milestone: a transfer's arrival travels with it into the instance that loads the player. A new map is a new GameSrv (AuthSrvCtrl_CreateServer), so
// the arrival rides the transfer's messages: A's StartPlayerTransfer, the auth's account record, the TransferConnection B's join reads. Old: A kept it
// in its own table, B found none, and Onward into 162 spawned at the snap of (0, 0). No map file here: PickSpawn's snap keeps a point as it is.
void test_arrival_travels()
{
    static GameSrv a, b;
    static AuthSrv auth;
    GmUuid account = {.time_low = 7}, ch = {.time_low = 9};
    Vec2f arrival = {-17120.f, 17020.f}; // the engine's 146 > 162 row
    GmPlayer *player = GameSrv_CreatePlayer(&a, 41, account, ch);
    stbds_hmput(a.connections, 41, ((GameConnection){.token = 41, .player_id = player->player_id}));
    a.district.map_id = 146, a.district.map_type = MapType_MainExplorable;
    a.srv_msg.header = GAME_SMSG_TRANSFER_GAME_SERVER_INFO;
    a.srv_msg.transfer_game_server_info.map_id = 162;
    memcpy(a.srv_msg.transfer_game_server_info.host, &arrival, sizeof(arrival));
    relay_transfer(&a, NULL); // the logic's Onward order, in A

    // A asked the auth for the transfer, and the arrival is in the request
    CtrlMsg sent = {0};
    assert(a.ctrl_conn.outgoing.len == sizeof(sent.StartPlayerTransfer));
    memcpy(&sent, a.ctrl_conn.outgoing.ptr, a.ctrl_conn.outgoing.len);
    assert(sent.msg_id == CtrlMsgId_StartPlayerTransfer && sent.StartPlayerTransfer.district.map_id == 162);
    assert(sent.StartPlayerTransfer.arrival.x == arrival.x && sent.StartPlayerTransfer.arrival.y == arrival.y);
    Vec2f left;
    assert(!relay_arrival_take(&a, &ch, &left)); // A keeps none: it never loads him again

    // the auth: the account keeps it until the connection is handed over, then the hand-over takes it once
    GlobalAccountRegistry *rec = AuthSrv_AddConnectedAccount(&auth, account);
    rec->char_id = ch;
    GameSrvMetadata *meta = AuthSrvCtrl_AddGameSrvMetadata(&auth, 222);
    meta->district = sent.StartPlayerTransfer.district, meta->ctrl_conn = 5, meta->ready = true;
    static CtrlConnection from_a;
    assert(AuthSrvCtrl_HandlerStartPlayerTransfer(&auth, &from_a, &sent.StartPlayerTransfer) == ERR_OK);
    rec = AuthSrv_GetAccount(&auth, account);
    static CtrlMsg tc; // zeroed whole (a union's = {} sets only its first member)
    tc.msg_id = CtrlMsgId_TransferConnection;
    tc.TransferConnection.token = 77, tc.TransferConnection.account_id = account, tc.TransferConnection.char_id = ch;
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && iocp_setup(&b.iocp) == 0); // the client's socket, as the auth hands it over
    IoSource_setup(&tc.TransferConnection.source, (uintptr_t) sv[0]);
    tc.TransferConnection.arrival = AuthSrv_TakeArrival(rec);
    assert(tc.TransferConnection.arrival.x == arrival.x && tc.TransferConnection.arrival.y == arrival.y);
    Vec2f again = AuthSrv_TakeArrival(rec);
    assert(again.x == 0.f && again.y == 0.f); // taken once: a later play is not sent there

    // B: a new instance of 162 (no spawnpoint row) joins him through OT's own hand-over; he spawns at the arrival, not at (0, 0)
    GmMapConfig none = {.map_id = (MapId) 162, .map_file_id = 113437};
    b.map_static_config = &none;
    b.district.map_id = 162, b.district.map_type = MapType_CharacterCreation; // the explorable's first packets read the DB character (none here); the spawn is picked before them either way
    GameSrvCtrl_HandleTransferConnection(&b, &tc.TransferConnection);
    GameConnection *conn = GameSrv_GetConnection(&b, 77);
    assert(conn != NULL);
    GmPlayer *joined = GameSrv_GetPlayer(&b, conn->player_id);
    assert(joined != NULL && uuid_equals(&joined->char_id, &ch));
    GmAgent *agent = GameSrv_GetAgent(&b, joined->agent_id);
    assert(agent != NULL && agent->position.x == arrival.x && agent->position.y == arrival.y);
    close(sv[1]);
}

// milestone: the logic wire tests. Each uses its own RelayLink on a port the kernel picks and an instance with its own tag; a deadline, never a sleep, decides when a thing must have happened.
typedef struct SLink { RelayLink l; uint16_t port; GameSrv srv; } SLink;
static uint64_t sl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t) t.tv_sec * 1000 + (uint64_t) t.tv_nsec / 1000000; }
static void sl_start(SLink *s, uint32_t tag)
{
    s->l = (RelayLink) { .mtx = PTHREAD_MUTEX_INITIALIZER, .listen_fd = -1, .conn_fd = -1, .wake = { -1, -1 } };
    s->srv.server_id = tag;
    relay_inbox_init(&s->srv), relay_attach(&s->srv);
    s->port = relay_link_listen(&s->l, 0);
    assert(s->port != 0);
    pthread_t th;
    assert(pthread_create(&th, NULL, relay_link_main, &s->l) == 0);
    pthread_detach(th);
}
static int sl_connect(SLink *s)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(s->port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    assert(connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    for (uint64_t end = sl_now_ms() + 10000; sl_now_ms() < end;) { // the reader has accepted it
        pthread_mutex_lock(&s->l.mtx);
        int c = s->l.conn_fd;
        pthread_mutex_unlock(&s->l.mtx);
        if (c >= 0) return fd;
        usleep(1000);
    }
    assert(!"the reader did not accept");
    return -1;
}
// A frame [u32 len][datagram of `dn` bytes: 0x9C, 0, ..., counter at 6, ..., tag] for the instance.
static size_t sl_frame(uint8_t *o, uint32_t i, size_t dn, uint32_t tag)
{
    uint32_t len = (uint32_t) (dn + 4);
    memset(o, 0, 4 + len);
    memcpy(o, &len, 4), o[4] = 0x9C, memcpy(o + 4 + 6, &i, 4), memcpy(o + 4 + dn, &tag, 4);
    return 4 + len;
}
typedef struct SLWriter { int fd; uint32_t from, to, tag; size_t dn; volatile uint32_t sent; } SLWriter;
static void *sl_writer(void *arg)
{
    SLWriter *w = arg;
    uint8_t f[1100];
    for (uint32_t i = w->from; i < w->to; ++i) {
        size_t n = sl_frame(f, i, w->dn, w->tag);
        for (size_t o = 0; o < n;) { ssize_t k = send(w->fd, f + o, n - o, MSG_NOSIGNAL); assert(k > 0); o += (size_t) k; }
        w->sent = i + 1;
    }
    return NULL;
}
// Pops from the instance until `want` are in, the counters in order from `first`; true on time.
static bool sl_collect(SLink *s, uint32_t first, uint32_t want, uint64_t ms, uint32_t *got)
{
    uint8_t d[MSG_MAX_BUFFER_SIZE];
    size_t n;
    for (uint64_t end = sl_now_ms() + ms; *got < want && sl_now_ms() < end;) {
        if (!relay_inbox_pop(&s->srv, d, &n)) { usleep(500); continue; }
        uint32_t i;
        memcpy(&i, d + 6, sizeof(i));
        assert(i == first + *got); // in order, none missing
        ++*got;
    }
    return *got == want;
}
static void sl_stop(SLink *s, int fd) { close(fd), relay_detach(&s->srv); }

static void test_stream_hold(void)
{   // milestone: the reader holds its reads (the instance thread busy in a load frame) while a writer pushes far more than the kernel buffers keep (60000 x 404 B, 24 MB): the writer BLOCKS (TCP's
    // backpressure, asserted), nothing drops, and every frame is in the inbox, in order, once the reads go on. Red on the UDP wire: the datagrams past the buffer are gone.
    static SLink s;
    sl_start(&s, 333);
    size_t keep = relay_inbox_max;
    relay_inbox_max = 128u << 20;
    int fd = sl_connect(&s);
    s.l.hold = true;
    static SLWriter w;
    w = (SLWriter) { .fd = fd, .from = 0, .to = 60000, .tag = 333, .dn = 400 };
    pthread_t th;
    assert(pthread_create(&th, NULL, sl_writer, &w) == 0);
    usleep(300000);
    uint32_t at_release = w.sent;
    pthread_mutex_lock(&s.srv.relay.inbox.mtx);
    assert(s.srv.relay.inbox.len == 0); // held: nothing was read
    pthread_mutex_unlock(&s.srv.relay.inbox.mtx);
    assert(at_release < 60000); // the writer is stuck in send: the buffers are full, the rest waits on its side
    s.l.hold = false;
    uint32_t got = 0;
    assert(sl_collect(&s, 0, 60000, 60000, &got));
    pthread_join(th, NULL);
    relay_inbox_max = keep;
    sl_stop(&s, fd);
}

static void test_stream_split(void)
{   // milestone: a frame split at every byte (three frames, one byte per send) is whole at the inbox; the partial frame waits for its bytes.
    static SLink s;
    sl_start(&s, 334);
    int fd = sl_connect(&s);
    uint8_t f[64];
    for (uint32_t i = 0; i < 3; ++i) {
        size_t n = sl_frame(f, i, 16, 334);
        for (size_t k = 0; k < n; ++k) assert(send(fd, f + k, 1, MSG_NOSIGNAL) == 1), usleep(300);
    }
    uint32_t got = 0;
    assert(sl_collect(&s, 0, 3, 10000, &got));
    sl_stop(&s, fd);
}

static void test_stream_bad_length(void)
{   // milestone: a zero or over-long length is a stream out of step: the connection is closed (the engine connects again), and a new connect works.
    static SLink s;
    sl_start(&s, 335);
    uint32_t bad[2] = { 0, RELAY_FRAME_MAX + 1 };
    for (int k = 0; k < 2; ++k) {
        int fd = sl_connect(&s);
        assert(send(fd, &bad[k], 4, MSG_NOSIGNAL) == 4);
        char c;
        struct pollfd p = { .fd = fd, .events = POLLIN };
        assert(poll(&p, 1, 10000) == 1 && recv(fd, &c, 1, 0) == 0); // closed by the reader
        close(fd);
    }
    int fd = sl_connect(&s);
    uint8_t f[64];
    size_t n = sl_frame(f, 0, 16, 335);
    assert(send(fd, f, n, MSG_NOSIGNAL) == (ssize_t) n);
    uint32_t got = 0;
    assert(sl_collect(&s, 0, 1, 10000, &got));
    sl_stop(&s, fd);
}

static void test_stream_full_inbox(void)
{   // milestone: a full inbox stops the reads and drops NOTHING: 2000 frames into a 4 KB inbox, the reader holds the frame it cannot place; the owner pops and every frame arrives in order. And while the
    // reads are held the reader keeps flushing OUTBOUND (the engine's forwards): 6 MB sent by the instance threads reach the engine side with the inbox still full (no deadlock).
    static SLink s;
    sl_start(&s, 336);
    size_t keep = relay_inbox_max;
    relay_inbox_max = 4096;
    int fd = sl_connect(&s);
    static SLWriter w;
    w = (SLWriter) { .fd = fd, .from = 0, .to = 2000, .tag = 336, .dn = 100 };
    pthread_t th;
    assert(pthread_create(&th, NULL, sl_writer, &w) == 0);
    for (uint64_t end = sl_now_ms() + 10000; sl_now_ms() < end;) { // the inbox fills and the reader is holding
        pthread_mutex_lock(&s.srv.relay.inbox.mtx);
        size_t l = s.srv.relay.inbox.len;
        pthread_mutex_unlock(&s.srv.relay.inbox.mtx);
        if (l > 3000) break;
        usleep(1000);
    }
    usleep(100000);
    size_t outbound = 0;
    uint8_t d[400] = { 0x9C };
    for (uint32_t i = 0; i < 15000; ++i) assert(relay_link_send(&s.l, d, sizeof(d), 336) == (ssize_t) sizeof(d)), outbound += sizeof(d) + 8; // 6 MB: more than the buffers keep
    uint8_t buf[65536];
    size_t read_back = 0;
    for (uint64_t end = sl_now_ms() + 20000; read_back < outbound && sl_now_ms() < end;) {
        ssize_t k = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
        if (k > 0) read_back += (size_t) k; else usleep(500);
    }
    assert(read_back == outbound); // the engine side got all of it while the reads were held
    pthread_mutex_lock(&s.srv.relay.inbox.mtx);
    assert(s.srv.relay.inbox.len > 3000); // and the inbox was still full: the reads were held all the time
    pthread_mutex_unlock(&s.srv.relay.inbox.mtx);
    uint32_t got = 0;
    assert(sl_collect(&s, 0, 2000, 20000, &got)); // popped, the reads go on, none dropped
    pthread_join(th, NULL);
    relay_inbox_max = keep;
    sl_stop(&s, fd);
}

static void test_stream_before_instance(void)
{   // milestone fix round 1: the listener is up from the process start, BEFORE any instance (an instance exists only after a client's Play), so the engine connects during its boot and a join's hello finds
    // the connection: it arrives on the wire carrying the instance's tag, and a note the engine sends back with that tag reaches the instance's inbox. Red when the listener starts in the first instance's frame.
    assert(GameSrv_RelayLogicStart()); // what main does; no GameSrv exists yet in this test
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(6620), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    assert(connect(fd, (struct sockaddr *)&a, sizeof(a)) == 0); // the engine, before any instance
    for (uint64_t end = sl_now_ms() + 10000; sl_now_ms() < end;) {
        pthread_mutex_lock(&relay_link.mtx);
        int c = relay_link.conn_fd;
        pthread_mutex_unlock(&relay_link.mtx);
        if (c >= 0) break;
        usleep(1000);
    }
    static GameSrv srv;
    srv.server_id = 4242;
    relay_inbox_init(&srv), relay_attach(&srv);
    GameSrv_ForwardHello(&srv, 7); // the join hello: [0x65, 0, 1, player u16] + the instance tag
    uint8_t f[64];
    size_t got = 0;
    for (uint64_t end = sl_now_ms() + 10000; got < 4 + 5 + 4 && sl_now_ms() < end;) {
        ssize_t k = recv(fd, f + got, sizeof(f) - got, MSG_DONTWAIT);
        if (k > 0) got += (size_t) k; else usleep(500);
    }
    uint32_t len, tag;
    memcpy(&len, f, 4), memcpy(&tag, f + 4 + 5, 4);
    assert(got == 13 && len == 9 && f[4] == 0x65 && f[6] == 1 && tag == 4242); // the hello, tagged
    uint8_t note[64];
    size_t n = sl_frame(note, 99, 16, 4242); // a note from the engine for that instance
    assert(send(fd, note, n, MSG_NOSIGNAL) == (ssize_t) n);
    uint32_t seen = 0;
    uint8_t d[MSG_MAX_BUFFER_SIZE];
    size_t dn;
    for (uint64_t end = sl_now_ms() + 10000; !seen && sl_now_ms() < end;) {
        if (relay_inbox_pop(&srv, d, &dn)) seen = 1; else usleep(500);
    }
    assert(seen);
    relay_detach(&srv);
    close(fd);
}

// F-2 round 4b: a key answer goes out as live's does, the 0x2B (his speed for that key, its type) first, then the 0x29 (log 7: 254 of 257
// own-agent 0x2Bs come just before a 0x29). Round 4c: a stop is a bare 0x28 (live: none of its 36 has a 0x2B). Returns the other messages,
// from out[0]; the 0x2B is kept in test_speed (agent 0 when none came).
static GameSrv_AgentUpdateSpeed test_speed;
// Round 4c guard (notes 12:23Z): a 0x2B sets the client's layer STALE flag, and only a 0x29 for that agent clears it; a movement
// event falling due in between asserts, !(m_flags & INTERNAL_FLAG_MOVEMENT_STALE) AgAgent.cpp:1198 (rev out-fstairs4b, rev out-g2sw-e2/e3:
// round 4b's 0x2B after a stop's 0x28). So every 0x2B is followed, next for its agent, by its 0x29.
static void test_speed_guard(const GameSrvMsg *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (out[i].header != GAME_SMSG_AGENT_UPDATE_SPEED)
            continue;
        uint32_t agent_id = out[i].agent_update_speed.agent_id;
        size_t k = i + 1;
        while (k < n && !(out[k].header == GAME_SMSG_AGENT_MOVE_TO_POINT && out[k].move_agent_to_point.agent_id == agent_id) &&
               !(out[k].header == GAME_SMSG_AGENT_STOP_MOVING && out[k].agent_stop_moving.agent_id == agent_id) &&
               !(out[k].header == GAME_SMSG_AGENT_UPDATE_SPEED && out[k].agent_update_speed.agent_id == agent_id))
            ++k;
        assert(k < n && out[k].header == GAME_SMSG_AGENT_MOVE_TO_POINT); // its 0x29, before anything else of its agent's movement
    }
}

static size_t test_key_sent(GameConnection *conn, GameSrvMsg *out)
{
    size_t n = test_sent(conn, out, 8);
    test_speed_guard(out, n);
    memset(&test_speed, 0, sizeof(test_speed));
    if (n == 0)
        return 0;
    if (out[0].header == GAME_SMSG_AGENT_STOP_MOVING) { // a stop: exactly one message (a driven hero's)
        assert(n == 1);
        return 1;
    }
    if (n == 2 && out[0].header == GAME_SMSG_AGENT_UPDATE_POSITION && out[1].header == GAME_SMSG_AGENT_STOP_MOVING) { // F-7: his stop, the pin then its 0x28
        assert(out[1].agent_stop_moving.agent_id == out[0].update_agent_position.agent_id);
        return 2;
    }
    // F-7c: no pin on a walk. A 0x2C mid-walk hard-sets the drawn body and unlatches it (005fbbe0 -> 00604100, notes 18:12Z), then
    // the predictor snaps it onto the copy's path: rev out-f7b1's 166/171 u lurches, and the body rode the 250 u leg to its end and stood
    // with W held (10 of 13 holds, 0.75-1.8 s still, on the leg's end to the unit).
    assert(out[0].header != GAME_SMSG_AGENT_UPDATE_POSITION);
    assert(out[0].header == GAME_SMSG_AGENT_UPDATE_SPEED); // a walk leads with its speed
    test_speed = out[0].agent_update_speed;
    memmove(out, out + 1, (n - 1) * sizeof(*out));
    return n - 1;
}

// F-2 (feel, the start stairs): the player's own 0x29 answers his key walk as live does, its dest ahead of him by the walk's offset (live
// logs 7 + 4: a key change's own 0x29 lands ~767 u ahead; a release, 0x47, at the stop spot). We sent the reported spot: on a long S
// leg the client's copy of him stayed there, and at the next key the client snapped him 434 u back to it (rev out-fstairs1), then froze.
void test_key_walk_dest()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 53, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 53, ((GameConnection){.token = 53, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 53);
    GameSrv_KeyWalk kw = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7747.f, 3058.f}, .plane = 24, .offset = {-766.78f, 0.f}, .key = 4};
    test_key_sent(conn, got);
    assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1 && got[0].header == GAME_SMSG_AGENT_MOVE_TO_POINT);
    GameSrv_MoveAgentToPoint *mv = &got[0].move_agent_to_point;
    assert(mv->agent_id == own->agent_id && own->position.v2.x == 7747.f && own->position.plane == 24); // his copy where the client says
    // F-7b: a leg of at most 250 u along his offset, not the whole 767 u: body-blocked in melee
    // (the client sends no 0x3D while he stands) his copy walked the far leg to its end and the client hard-set the body onto it at its
    // arrival or the next 0x29 (client study, 00603770's 300 u test; rev out-f7rs3 384 u, 526 u, seed 11656). Walking free, the client
    // re-reports every 0.5 s (~144 u), so a 250 u leg is re-aimed before his copy arrives.
    assert(fabsf(mv->dest.x - (7747.f - 250.f)) < 0.01f && mv->dest.y == 3058.f && mv->plane == 24 && mv->current_plane == 24); // 250 u along his offset
    // Round 4b: S (key 4) backpedals at 0.66 of his run (190 u/s), and the client walks his server layer at the 0x2B's speed: without it,
    // it ran at 288 u/s on the 767 u dest, ~255 u ahead after 2.7 s, and the stop's 0x28 put him 373 u on, onto it (rev out-fstairs4 12:05:54;
    // notes 12:10Z: the 0x28 runs the 0x29's resync check, 300 u). Live: key types 4-6 at 0.66, 7-8 at 0.75, 1-3 and 9 at 1 (log 7).
    assert(test_speed.agent_id == own->agent_id && test_speed.speed_modifier == 0.66f && test_speed.type == 4);
    GameSrv_LastPosBeforeMoveCanceled lp = {.pos = {7234.f, 3058.f}, .plane = 0};
    assert(GameSrv_HandleLastPosOnMoveCanceled(&srv, to, &lp) == ERR_OK && test_key_sent(conn, got) == 2);
    // F-2 round 4: the release answers a stop, 0x28, never a 0x29 at the spot, as live does (log 7: 36 0x28s for his agent, no 0x29 at a stop
    // spot). A 0x29 makes the client's resync check run, and her server layer, gone on 250+ u past a wall, pulled her 334 u (rev out-g2sw-d1 40.24).
    // F-7: a 0x29 for his own agent moves only the client's server-driven copy, and a 0x28 puts the drawn body on that copy (Rurik CANCELWALK
    // F31, build 38797, notes 16:44Z). Body-blocked in melee he stood while the copy walked the 767 u dest on, and the bare 0x28 snapped
    // him onto it (rev gate146-b13 out-b13ft1 736 u, out-b13ft2 205 u). So the copy is pinned at the reported spot first, 0x2C (R10).
    assert(got[0].header == GAME_SMSG_AGENT_UPDATE_POSITION && got[0].update_agent_position.agent_id == own->agent_id);
    assert(got[0].update_agent_position.position.x == 7234.f && got[0].update_agent_position.position.y == 3058.f && got[0].update_agent_position.plane == 0);
    assert(got[1].header == GAME_SMSG_AGENT_STOP_MOVING && got[1].agent_stop_moving.agent_id == own->agent_id);
    // Round 4c: the 0x2B [1, 1, 9] round 4b sent after it asserted the client, !(m_flags & INTERNAL_FLAG_MOVEMENT_STALE) AgAgent.cpp:1198
    // (rev out-fstairs4b 12:19:05; rev out-g2sw-e2, hers). Live sends none with or after its 0x28.
    assert(test_speed.agent_id == 0);
    assert(own->position.v2.x == 7234.f && own->position.plane == 0); // OT's copy at the stop spot
    kw.key = 1, kw.offset = (Vec2f) {766.78f, 0.f};
    assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1 && test_speed.speed_modifier == 1.f && test_speed.type == 1); // W: his run
    kw.key = 7;
    assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1 && test_speed.speed_modifier == 0.75f && test_speed.type == 7);
    // A slow from the logic (its relayed 0x2B for him) stays in the key's speed: 0.5 x 0.66.
    uint8_t slow[11] = {0x2B, 0};
    float half = 0.5f;
    memcpy(slow + 2, &own->agent_id, 4), memcpy(slow + 6, &half, 4), slow[10] = 1;
    srv.relay.agents[own->agent_id] = RELAY_LIVE;
    assert(relay_check(&srv, slow) == 0);
    kw.key = 4, kw.offset = (Vec2f) {-766.78f, 0.f};
    assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1 && test_speed.speed_modifier == 0.5f * 0.66f && test_speed.type == 4);
    srv.relay.agents[own->agent_id] = 0;
    // Round 4c: a click with no path (no map here) sends a 0x2C, no 0x29: so no reset 0x2B either (the guard).
    GameSrv_MoveToCoord click = {.pos = {7200.f, 3058.f}, .plane = 24};
    size_t sent;
    assert(GameSrv_HandleMoveToCoord(&srv, to, &click) == ERR_OK && 1 <= (sent = test_sent(conn, got, 8)) && got[0].header != GAME_SMSG_AGENT_UPDATE_SPEED);
    test_speed_guard(got, sent);
}

// F-2 round 2: the key walk's dest is cut where his straight walk leaves the pathing, as the body stops there (146's stair head: plane 24
// ends at x 7667..7675 on y 3180, then no plane holds the next ~160 u). The full +767 ran the client's copy of him through the stair wall,
// and the next key's 0x3D reported that spot: the body snapped to it ~2.6 s later (rev out-fstairs1b). A plane seam is no stop (0 -> 24 at
// x ~7394 on y 3058). Retail's key dests are short at walls too (70-655 u, logs 7 + 4). Same dat rule as test_nearest_no_sliver.
void test_key_walk_cut()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    static FileArchive fa;
    array_uint8_t c = {0};
    const char *dat = getenv("OT_TEST_DAT") ? getenv("OT_TEST_DAT") : "./local";
    if (FaOpen(&fa, dat) != 0) {
        printf("test_key_walk_cut: no dat at %s, skipped\n", dat);
        return;
    }
    assert(FaGetFile(&fa, 113021, &c) == 0 && GmImportMap(&srv.map_context, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) == 0);
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 54, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 54, ((GameConnection){.token = 54, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 54);
    GameSrv_KeyWalk head = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7667.f, 3180.f}, .plane = 24, .offset = {766.8f, 0.f}, .key = 1};
    test_key_sent(conn, got);
    assert(GameSrv_HandleKeyWalk(&srv, to, &head) == ERR_OK && test_key_sent(conn, got) == 1);
    GameSrv_MoveAgentToPoint *mv = &got[0].move_agent_to_point;
    assert(mv->dest.x > 7667.f && mv->dest.x < 7760.f && mv->dest.y < 3180.f && mv->plane == 24); // at the stair head: along its edge (round 3: the slide), not through it
    GameSrv_KeyWalk up = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7300.f, 3058.f}, .plane = 0, .offset = {766.8f, 0.f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &up) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(fabsf(mv->dest.x - 7550.f) < 0.01f && mv->plane == 24 && mv->current_plane == 0); // up the stairs: on through the seam (F-7b: 250 u)
    up.pos = (Vec2f) {7520.f, 3058.f}, up.plane = 24;
    assert(GameSrv_HandleKeyWalk(&srv, to, &up) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->dest.x > 7740.f && mv->dest.x < 7754.f && mv->plane == 24); // within 250 u of the head: cut at it
    // rev 18:03Z (mafter): the seam (x ~7394) lies past 250 u from x 7100 but inside the whole 767 u leg (to the head, plane 24): the cut
    // comes before PathStraightEnd, so the 0x29 stays on the start's plane. Cutting after it would carry the whole leg's plane 24 to x 7350.
    up.pos = (Vec2f) {7100.f, 3058.f}, up.plane = 0;
    assert(GameSrv_HandleKeyWalk(&srv, to, &up) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(fabsf(mv->dest.x - 7350.f) < 0.01f && mv->plane == 0 && mv->current_plane == 0);
    GameSrv_KeyWalk down = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7600.f, 3180.f}, .plane = 24, .offset = {-200.f, 0.f}, .key = 4};
    assert(GameSrv_HandleKeyWalk(&srv, to, &down) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->dest.x == 7400.f && mv->dest.y == 3180.f); // room for the whole walk: the whole offset
}

// F-2 round 4: a key answer is one leg the client can walk straight from the start (snapped within 2 u), as every live dest is (log 7: 594 of
// 595 on 146): the client's server layer walks the dest straight, and a dest the body does not walk straight runs it on through the wall
// until a 0x29 resyncs the body onto it (rev out-g2sw-d1: 175 u, 334 u). Returns the leg's length.
static float test_key_leg(GameSrv *srv, const GameSrv_KeyWalk *kw, const GameSrv_MoveAgentToPoint *mv)
{
    GmPos st = {0};
    st.v2 = kw->pos, st.plane = (uint16_t) kw->plane;
    if (!PathHolds(&srv->map_context.path, st))
        st = PathNearest(&srv->map_context.path, st);
    Vec2f b;
    GmPos e = PathWalkCut(&srv->map_context.path, st, mv->dest, &b, NULL, NULL);
    assert(hypotf(e.x - mv->dest.x, e.y - mv->dest.y) < 2.f); // straight from the start
    return hypotf(mv->dest.x - kw->pos.x, mv->dest.y - kw->pos.y);
}

// F-2 round 3: a start just off the pathing never answers through the wall. The body stalls ON plane 24's edge at the stair head, where
// 10-94 of 121 points within the log's 0.05 u are in no trapezoid (probe 11-13); round 2's "start not held: dest uncut" sent +767 through
// the wall there (rev out-fstairs1c: every W dest 748-769 u ahead) and her 0x47 came back as that spot (rev out-fs2: 694, 732 u). The
// start is snapped onto the pathing (within 2 u) and the walk cut from there; the dest lies on the pathing, short of the gap (x ~7752..7864).
void test_key_walk_edge()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    static FileArchive fa;
    array_uint8_t c = {0};
    const char *dat = getenv("OT_TEST_DAT") ? getenv("OT_TEST_DAT") : "./local";
    if (FaOpen(&fa, dat) != 0) {
        printf("test_key_walk_edge: no dat at %s, skipped\n", dat);
        return;
    }
    assert(FaGetFile(&fa, 113021, &c) == 0 && GmImportMap(&srv.map_context, (slice_uint8_t) {.ptr = c.ptr, .len = c.len}) == 0);
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 56, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 56, ((GameConnection){.token = 56, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 56);
    float edge[][2] = {{7745.2f, 3068.3f}, {7743.2f, 3079.8f}, {7747.f, 3058.f}, {7666.6f, 3180.7f}, {7745.21f, 3068.31f}, {7743.17f, 3079.83f}};
    GameSrv_MoveAgentToPoint *mv = &got[0].move_agent_to_point;
    test_key_sent(conn, got);
    for (int i = 0; i < 6; ++i) {
        for (int drive = 0; drive < 2; ++drive) {
            srv.relay.agents[90] = drive ? RELAY_LIVE : 0;
            srv.relay.note[to].playing = drive, srv.relay.note[to].drive = drive ? 90 : 0, srv.relay.note[to].drive_ok = drive;
            GameSrv_KeyWalk kw = {.header = GAME_CMSG_MASK | 0x3D, .pos = {edge[i][0], edge[i][1]}, .plane = 24, .offset = {762.948f, -77.575f}, .key = 1};
            assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == (i == 2 ? 0 : 1));
            if (i == 2)
                continue; // round 4: (7747, 3058) is the head-on corner, nothing walkable that way: no answer, not a 0x29 at the body
            assert(mv->agent_id == (drive ? 90 : own->agent_id));
            assert(mv->dest.x < 7760.f); // short of the gap: not through the wall
            GmPos d = {0};
            d.v2 = mv->dest, d.plane = mv->plane;
            GmPos n = PathNearest(&srv.map_context.path, d);
            assert(fabsf(n.x - d.x) < 2.f && fabsf(n.y - d.y) < 2.f); // on the pathing
        }
    }
    srv.relay.agents[90] = 0;
    srv.relay.note[to].playing = false, srv.relay.note[to].drive = 0, srv.relay.note[to].drive_ok = false;
    // Round 4c: after a backpedal (key 4, 0.66) his server layer walks slow; a click's 0x29 resets it first, 0x2B [agent, 1, 9] in the same
    // frame just before (live's pairing: 0x2B then 0x29). Once: the next click has none, nor one after a key at run speed (W).
    GameSrv_KeyWalk back = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7600.f, 3040.f}, .plane = 24, .offset = {-766.78f, 0.f}, .key = 4};
    assert(GameSrv_HandleKeyWalk(&srv, to, &back) == ERR_OK && test_key_sent(conn, got) == 1 && test_speed.speed_modifier == 0.66f);
    GameSrv_MoveToCoord click = {.pos = {7650.f, 3040.f}, .plane = 24};
    size_t sent;
    assert(GameSrv_HandleMoveToCoord(&srv, to, &click) == ERR_OK && 2 <= (sent = test_sent(conn, got, 8)) && got[0].header == GAME_SMSG_AGENT_UPDATE_SPEED);
    test_speed_guard(got, sent);
    assert(got[0].agent_update_speed.agent_id == own->agent_id && got[0].agent_update_speed.speed_modifier == 1.f && got[0].agent_update_speed.type == 9);
    assert(GameSrv_HandleMoveToCoord(&srv, to, &click) == ERR_OK && 1 <= (sent = test_sent(conn, got, 8)) && got[0].header != GAME_SMSG_AGENT_UPDATE_SPEED);
    back.key = 1, back.offset = (Vec2f) {766.78f, 0.f};
    assert(GameSrv_HandleKeyWalk(&srv, to, &back) == ERR_OK && test_key_sent(conn, got) == 1 && test_speed.type == 1);
    assert(GameSrv_HandleMoveToCoord(&srv, to, &click) == ERR_OK && 1 <= (sent = test_sent(conn, got, 8)) && got[0].header != GAME_SMSG_AGENT_UPDATE_SPEED);
    // A walk into a slanted wall slides along it, as the game does (author 11-13 10:12Z; protocol notes: dests near walls turned 40-55 deg from his
    // facing, 300-480 u). Trapezoid 5659's right side runs (7687, 3047) to (7747, 3058); W +x from (7700, 3052) meets it at x ~7714 and
    // slides up along it to the stair head, not 0 u (round 2's cut) and not through it.
    GameSrv_KeyWalk slant = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7700.f, 3052.f}, .plane = 24, .offset = {766.8f, 0.f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &slant) == ERR_OK && test_key_sent(conn, got) == 1);
    // Round 4: open ahead, the answer is the cut at the wall (one leg); the next key, from the wall, slides.
    assert(mv->dest.x > 7705.f && mv->dest.x < 7716.f && fabsf(mv->dest.y - 3052.f) < 0.5f && test_key_leg(&srv, &slant, mv) < 16.f);
    slant.pos = mv->dest;
    assert(GameSrv_HandleKeyWalk(&srv, to, &slant) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->dest.x > slant.pos.x + 20.f && mv->dest.y > 3055.f && test_key_leg(&srv, &slant, mv) <= 100.5f); // along the wall, up, to its end (~(7739, 3058))
    GmPos d = {0};
    d.v2 = mv->dest, d.plane = mv->plane;
    GmPos n = PathNearest(&srv.map_context.path, d);
    assert(fabsf(n.x - d.x) < 2.f && fabsf(n.y - d.y) < 2.f); // on the pathing
    // A start exactly on a slanted side slides along it, not 0 u: the slide walked the side's own line, and the point lookup drops half of
    // a line's points (rev out-fstairs3, leg 0: W at these three starts answered 0, 40 and 0 u, exact floats from its log). The wall runs
    // on across the p0/p24 seam to the bend below the stair head (t5660's corner, ~(7734, 3132), where the client's body stalls too): each
    // dest reaches it.
    static const float on_side[][3] = {{0x1.d285c6p+12f, 0x1.9f9c80p+11f, 0}, {0x1.d89310p+12f, 0x1.970b1ep+11f, 0}, {0x1.df2034p+12f, 0x1.8da424p+11f, 24}};
    for (size_t i = 0; i < ARRAY_SIZE(on_side); ++i) {
        GameSrv_KeyWalk kw = {.header = GAME_CMSG_MASK | 0x3D, .pos = {on_side[i][0], on_side[i][1]}, .plane = (uint32_t) on_side[i][2], .offset = {0x1.7f6842p+9f, 0.f}, .key = 1};
        assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1);
        float gone = test_key_leg(&srv, &kw, mv);
        // Round 4: toward the bend, at most 100 u a key (the cap): the far starts stop short of it, the near one reaches it.
        assert(gone > 50.f && gone <= 100.5f && mv->dest.x > kw.pos.x && mv->dest.y < kw.pos.y);
        assert(i < 2 || (fabsf(mv->dest.x - 7731.f) < 6.f && fabsf(mv->dest.y - 3133.f) < 6.f && mv->plane == 24));
        d.v2 = mv->dest, d.plane = mv->plane;
        n = PathNearest(&srv.map_context.path, d);
        assert(fabsf(n.x - d.x) < 2.f && fabsf(n.y - d.y) < 2.f);
    }
    // A bend in the wall slides on by the KEY projected on the next side, not by the last slide's target: NE from the head's right wall
    // (rev out-f2sw-b1 51.300, exact floats) slides up it to t5660's corner (7734, 3132), where NE points back into the wall, and stands
    // there as the client did. fbab8b6 re-projected the northward slide on t5660's side and sent 334.6 u NW to (7489, 3306) p0: the
    // client stood at the corner 0.75 s, then appeared there.
    GameSrv_KeyWalk ne = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.e32202p+12f, 0x1.803fd6p+11f}, .plane = 24, .offset = {0x1.ffd0a0p+8f, 0x1.1d6a0cp+9f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &ne) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(test_key_leg(&srv, &ne, mv) < 24.f); // round 4: open ahead, the cut at the wall first (16 u)
    for (int k = 0; k < 4 && hypotf(mv->dest.x - ne.pos.x, mv->dest.y - ne.pos.y) >= 1.f; ++k) { // then a key a leg, up the wall to the corner
        ne.pos = mv->dest, ne.plane = mv->plane;
        assert(GameSrv_HandleKeyWalk(&srv, to, &ne) == ERR_OK);
        if (test_key_sent(conn, got) == 0)
            break; // at the corner, head-on: no answer
        assert(test_key_leg(&srv, &ne, mv) <= 100.5f && mv->dest.y < 3138.f); // never past the corner
    }
    assert(fabsf(ne.pos.x - 7734.f) < 6.f && fabsf(ne.pos.y - 3132.f) < 6.f && ne.plane == 24); // at the corner, not past it
    // A slide past a bend spends the walk's length once: a 120 u E key from the p0 wall slides up past the p0/p24 seam onto t5660's side
    // and ends at most 120 u away (the bend is ~1 deg, so the straight distance is the path). Each slide restarting from the full length
    // left after the first cut answered 185.3 u here (rev's mutant ml).
    GameSrv_KeyWalk two = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.d89310p+12f, 0x1.970b1ep+11f}, .plane = 0, .offset = {120.f, 0}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &two) == ERR_OK && test_key_sent(conn, got) == 1);
    float gone = test_key_leg(&srv, &two, mv);
    assert(mv->dest.x > two.pos.x + 30.f && gone <= 100.5f); // along the wall, within the key and the cap
    // A slide ends where the wall does: the key's own way open again, the rest of the walk goes on it, as the client's body did. rev out-g2sw
    // 81.742 (exact floats): S (-73.8, 764.0) from (7431.9, 3347.9) p0 slid 501.7 u SW to (7022.1, 3637.3) while his body turned S past the
    // wall's end at (7413, 3419); the client's server layer followed our dests, and at the stop's 0x29 he jumped 238 u onto it.
    GameSrv_KeyWalk ends = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.d07e86p+12f, 0x1.a27b9ep+11f}, .plane = 0, .offset = {-0x1.2757c6p+6f, 0x1.7e018ep+9f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &ends) == ERR_OK && test_key_sent(conn, got) == 1);
    // Round 4: the slide stops at the wall's end (7418.6, 3356.7), ~16 u SW, and the next key goes on S from there: 3d answered the turn in the
    // same dest (to (7186.1, 3881.5)), a dest the client walks straight from the start, through the wall.
    gone = test_key_leg(&srv, &ends, mv);
    assert(mv->plane == 0 && fabsf(mv->dest.x - 7418.6f) < 4.f && fabsf(mv->dest.y - 3356.7f) < 4.f && gone < 24.f);
    // Where the wall goes on, the slide still slides: a 120 u S key from out-g2sw 81.242's start slides SW along it (his body there: 81.04
    // at (7541, 3271), still sliding).
    GameSrv_KeyWalk on = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.dab504p+12f, 0x1.940634p+11f}, .plane = 0, .offset = {-11.5f, 119.4f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &on) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->plane == 0 && mv->dest.x < on.pos.x - 40.f && mv->dest.y < on.pos.y + 60.f); // W along the wall, not S through it
    assert(test_key_leg(&srv, &on, mv) <= 100.5f);
    // The same with the key exactly on the y axis (the client's facing can sit on an axis, rev out-fstairs3c): 16 u along it moved no x,
    // and a wall's-end test of x alone read a step blocked at once as open, ending the slide every 8 u (rev's 3d review: 32.9 u).
    on.offset = (Vec2f) {0.f, 120.f};
    assert(GameSrv_HandleKeyWalk(&srv, to, &on) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->plane == 0 && hypotf(mv->dest.x - on.pos.x, mv->dest.y - on.pos.y) > 60.f && mv->dest.x < on.pos.x - 40.f);
    assert(test_key_leg(&srv, &on, mv) <= 100.5f);
    // Round 4, her two starts in rev out-g2sw-d1 (exact floats; she is the driven hero, the answer is the same). 46:56.992: E into a wall that
    // runs NNE; 3d slid 146 u, went 80 u E past its end, slid again, to (7995.9, 3388.7): her body slid NNE at ~95 u/s, the server layer went
    // straight for the dest, and the next 0x29 put her 175 u on. 47:19.192: NE key, 3d slid ~140 u NW, then 520 u NE on the key to (8245, 2623):
    // the stop's 0x29 put her 334 u on. Now one slide leg each, at most 100 u, the way her body went.
    GameSrv_KeyWalk ep1 = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.e208f2p+12f, 0x1.acd0bep+11f}, .plane = 0, .offset = {0x1.7fd636p+9f, 0x1.38867ep-10f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &ep1) == ERR_OK && test_key_sent(conn, got) == 1);
    gone = test_key_leg(&srv, &ep1, mv);
    assert(gone > 50.f && gone <= 100.5f && mv->dest.y > ep1.pos.y + 40.f && mv->plane == 0); // NNE along the wall
    GameSrv_KeyWalk ep2 = {.header = GAME_CMSG_MASK | 0x3D, .pos = {0x1.ef99aep+12f, 0x1.9a6f50p+11f}, .plane = 0, .offset = {0x1.c67540p+8f, -0x1.3540c6p+9f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &ep2) == ERR_OK && test_key_sent(conn, got) == 1);
    gone = test_key_leg(&srv, &ep2, mv);
    assert(gone > 50.f && gone <= 100.5f && mv->dest.x < ep2.pos.x && mv->dest.y < ep2.pos.y && mv->plane == 0); // NW along the wall
    // A start 0-2 u off the pathing with room ahead is snapped and walks on (rev's ask 1: a start that is not snapped stays put, 0 u):
    // ~0.8 u east of t2254's slanted right side (x 7443.0 at y 3340), W due west, into the open plane.
    GameSrv_KeyWalk near = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7443.8f, 3340.f}, .plane = 0, .offset = {-766.8f, 0.f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &near) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(mv->dest.x < 7443.8f - 240.f && mv->plane == 0); // F-7b: 250 u on
    // A start further off than 2 u stays where it is (rev's ask 2: the OFF branch, never the uncut dest).
    GameSrv_KeyWalk off = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7460.f, 3340.f}, .plane = 0, .offset = {-766.8f, 0.f}, .key = 1};
    // Round 4: a 0 u answer is not sent: a 0x29 at the body resyncs the client's walk onto it and holds him (the 264a384 freeze, 23 s).
    // No answer leaves the client's own walk alone, as live never sends a 0 u dest (logs 7 + 4).
    assert(GameSrv_HandleKeyWalk(&srv, to, &off) == ERR_OK && test_key_sent(conn, got) == 0);
    // Fully blocked, head-on into the stair head's wall (no side to slide along): no answer either.
    GameSrv_KeyWalk head = {.header = GAME_CMSG_MASK | 0x3D, .pos = {7734.f, 3132.f}, .plane = 24, .offset = {0x1.ffd0a0p+8f, 0x1.1d6a0cp+9f}, .key = 1};
    assert(GameSrv_HandleKeyWalk(&srv, to, &head) == ERR_OK && test_key_sent(conn, got) == 0);
}

// F-2 round 2 + F-4 (coordinator 05:55Z): a key walk is answered for the agent his client controls. While he drives a hero, her 0x3D and
// 0x47 went unanswered (relay_drives_other), so the client's copy of her stayed at the drive's start and pulled her back (637 u). Her
// answer is her 0x29 (dest as his, cut the same way); his own agent stays where the logic has it (test_pc_drive).
void test_key_walk_drive()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 55, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 55, ((GameConnection){.token = 55, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 55);
    srv.relay.agents[90] = RELAY_LIVE;
    srv.relay.note[to].playing = true, srv.relay.note[to].drive = 90, srv.relay.note[to].drive_ok = true;
    Vec2f at = own->position.v2;
    GameSrv_KeyWalk kw = {.header = GAME_CMSG_MASK | 0x3D, .pos = {1000.f, 2000.f}, .plane = 3, .offset = {0.f, 766.8f}, .key = 1};
    test_key_sent(conn, got);
    assert(GameSrv_HandleKeyWalk(&srv, to, &kw) == ERR_OK && test_key_sent(conn, got) == 1 && got[0].header == GAME_SMSG_AGENT_MOVE_TO_POINT);
    GameSrv_MoveAgentToPoint *mv = &got[0].move_agent_to_point;
    assert(mv->agent_id == 90 && mv->dest.x == 1000.f && mv->dest.y == 2000.f + 766.8f && mv->plane == 3 && mv->current_plane == 3); // hers, ahead
    assert(test_speed.agent_id == 90 && test_speed.speed_modifier == 1.f && test_speed.type == 1); // her speed for the key (round 4b)
    GameSrv_LastPosBeforeMoveCanceled lp = {.pos = {1010.f, 2300.f}, .plane = 3};
    assert(GameSrv_HandleLastPosOnMoveCanceled(&srv, to, &lp) == ERR_OK && test_key_sent(conn, got) == 1);
    assert(got[0].header == GAME_SMSG_AGENT_STOP_MOVING && got[0].agent_stop_moving.agent_id == 90); // her release: her stop, 0x28 (round 4)
    assert(test_speed.agent_id == 0); // a bare 0x28 (round 4c)
    assert(own->position.v2.x == at.x && own->position.v2.y == at.y); // his agent untouched
    srv.relay.agents[90] = 0;
}

// F-7c (rev out-f7c2, client study): the logic's walk-in for the player crossed his fresh 0x3D in flight (it walks to 183 u off that report,
// computed on its poll before the 0x3D reached it) and re-aimed only the client's copy of him while W walked the body: a 392 u snap at the
// next answer. While his key walk is open (a 0x3D, and no 0x47, 0x3E, 0x28, 0x26 or 0x33 since) a logic 0x29 for him is dropped; Space
// closes it (after it the client sends no 0x3D/0x47 even with W down, and the walk-in is ours). A driven hero's 0x3D opens nothing of his.
size_t test_logic_walk(GameSrv *srv, GameConnection *conn, GameSrvMsg *got, uint32_t agent_id)
{
    uint16_t world = 0;
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_AGENT_MOVE_TO_POINT].unpack_size;
    test_sent(conn, got, 8);
    GameSrv_BuildMsg(srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    srv->srv_msg.move_agent_to_point.agent_id = agent_id;
    srv->srv_msg.move_agent_to_point.dest = (Vec2f){4715.2f, 1449.5f};
    memcpy(srv->srv_msg.buffer + n, &world, sizeof(world));
    relay_route(srv, n + sizeof(world));
    return test_sent(conn, got, 8);
}

void test_key_walk_logic_drop()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    static GameCliMsg msg;
    GmPlayer *player = GameSrv_CreatePlayer(&srv, 57, (GmUuid){0}, (GmUuid){0});
    GmAgent *own = GameSrv_CreateAgent(&srv);
    player->agent_id = own->agent_id;
    uint16_t to = (uint16_t) player->player_id;
    stbds_hmput(srv.connections, 57, ((GameConnection){.token = 57, .player_id = player->player_id}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 57);
    GameSrv_KeyWalk kw = {.header = GAME_CMSG_MASK | 0x3D, .pos = {4719.9f, 1631.8f}, .plane = 0, .offset = {-742.382f, -196.364f}, .key = 1};
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // no key walk: the walk-in goes
    msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    assert(test_logic_walk(&srv, conn, got, own->agent_id) == 0); // W walks him: dropped
    memset(&msg, 0, sizeof(msg)), msg.header = GAME_CMSG_ATTACK_AGENT, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // Space, W still down: the walk-in is ours
    msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    assert(test_logic_walk(&srv, conn, got, own->agent_id) == 0); // a new key-down: dropped again (f7c2's 42.372)
    memset(&msg, 0, sizeof(msg)), msg.header = GAME_CMSG_LAST_POS_BEFORE_MOVE_CANCELED, msg.last_pos_before_move_canceled.pos = kw.pos;
    GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // the stop: it goes
    // client study: a skill press (0x46, or 0x27 for an attack skill) goes through 0081a470 as Space does and silences a held W (00534930)
    // until a new key-down: the walk-in for its skill is the logic's. A skill that does not silence W re-opens it with W's next 0x3D.
    for (uint16_t press = 0x46; press != 0; press = press == 0x46 ? 0x27 : 0) {
        msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
        assert(test_logic_walk(&srv, conn, got, own->agent_id) == 0);
        memset(&msg, 0, sizeof(msg)), msg.header = GAME_CMSG_MASK | press, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
        assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // a skill press, W still down: the walk-in goes
    }
    // rev 18:48Z: control that changes with no key message. A fall's respawn (the logic's 0x2C for him, _restart) ends the key walk; so does
    // a take with W open (the drive starts in a note, not a key message): his follow goes. Then the drive set before the 0x3D.
    msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    uint16_t world = 0;
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_AGENT_UPDATE_POSITION].unpack_size;
    GameSrv_BuildMsg(&srv, GAME_SMSG_AGENT_UPDATE_POSITION);
    srv.srv_msg.update_agent_position.agent_id = own->agent_id, srv.srv_msg.update_agent_position.position = (Vec2f){100.f, 200.f};
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // after the respawn's 0x2C: it goes
    msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    srv.relay.agents[90] = RELAY_LIVE;
    srv.relay.note[to].playing = true, srv.relay.note[to].drive = 90, srv.relay.note[to].drive_ok = true;
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // a take with W open: his follow goes
    msg.key_walk = kw, GameSrv_ProcessPlayerMessage(&srv, to, &msg);
    assert(test_logic_walk(&srv, conn, got, own->agent_id) > 0); // driving: the keys walk her, his follow goes
    srv.relay.agents[90] = 0;
}

// F-6 (fork half): a logic 0x2B and its 0x29 go out with no 0x1E between them. A 0x2B sets the client's layer STALE flag and only a 0x29
// clears it (notes 12:23Z); F-1's tick before each relayed 0x29 put a 0x1E between them, and that 0x1E ran an arrived foe's queued
// arrival with STALE set: the assert, AgAgent.cpp:1198 (rev out-f6-b1, foe 113, the engine's 0x2B then 0x29 21 us apart). The tick now goes
// before the 0x2B, so the 0x29's is a no-op in the same frame: 0x1E, 0x2B, 0x29.
void test_relay_speed_tick()
{
    static GameSrv srv;
    static GameSrvMsg got[8];
    stbds_hmput(srv.connections, 22, ((GameConnection){.token = 22, .player_id = 1}));
    GameConnection *conn = GameSrv_GetConnection(&srv, 22);
    srv.relay.agents[113] = RELAY_LIVE;
    srv.last_world_tick = 1000, srv.current_frame_time = 1300;
    uint16_t world = 0;
    size_t n = GAME_SMSG_FORMATS[GAME_SMSG_AGENT_UPDATE_SPEED].unpack_size;
    GameSrv_BuildMsg(&srv, GAME_SMSG_AGENT_UPDATE_SPEED);
    srv.srv_msg.agent_update_speed.agent_id = 113, srv.srv_msg.agent_update_speed.speed_modifier = 0.5f, srv.srv_msg.agent_update_speed.type = 1;
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    n = GAME_SMSG_FORMATS[GAME_SMSG_AGENT_MOVE_TO_POINT].unpack_size;
    GameSrv_BuildMsg(&srv, GAME_SMSG_AGENT_MOVE_TO_POINT);
    srv.srv_msg.move_agent_to_point.agent_id = 113;
    srv.srv_msg.move_agent_to_point.dest = (Vec2f){7980.39f, 3151.73f};
    memcpy(srv.srv_msg.buffer + n, &world, sizeof(world));
    relay_route(&srv, n + sizeof(world));
    size_t sent = test_sent(conn, got, 8);
    test_speed_guard(got, sent);
    assert(sent == 3 && got[0].header == GAME_SMSG_WORLD_SIMULATION_TICK && got[0].world_simulation_tick.delta_ms == 300); // the clock first
    assert(got[1].header == GAME_SMSG_AGENT_UPDATE_SPEED && got[1].agent_update_speed.agent_id == 113 && got[1].agent_update_speed.speed_modifier == 0.5f);
    assert(got[2].header == GAME_SMSG_AGENT_MOVE_TO_POINT && got[2].move_agent_to_point.agent_id == 113);
}

int main()
{
    test_key_walk_dest();
    test_key_walk_cut();
    test_key_walk_edge();
    test_key_walk_drive();
    test_key_walk_logic_drop();
    test_nearest_no_sliver();
    test_spawn_on_pathing();
    test_import_counts();
    test_chat_fragments();
    test_arrival_travels();
    test_id_table_grow();
    test_drop_item_agents_grow();
    test_unknown_command();
    test_player_notes();
    test_player_body_arrival();
    test_profession_pick();
    test_party_size();
    test_route();
    test_visual_equipment_order();
    test_own_values();
    test_body_at_load();
    test_load_hold();
    test_reset_gadgets();
    test_two_instances();
    test_stream_hold();
    test_stream_split();
    test_stream_bad_length();
    test_stream_full_inbox();
    test_stream_before_instance();
    test_leave_clears_own();
    test_world_hold();
    test_relay_walk_tick();
    test_relay_speed_tick();
    test_pause_command();
    test_forward_list();
    test_worn_slot();
    test_upgrade_session();
    test_forward_fits();
    test_reachable_maps();
    test_merchant();
    test_item_modifiers();
    test_salvage_session();
    test_skill_window();
    test_trainer_page();
    test_capture_dialog();
    test_item_remove();
    test_quest_add();
    test_skill_learn();
    test_quest_load();
    test_parse_u16();
    test_parse_ipv4();
    test_parse_ipv6();
    test_cartography_at_load();
    test_pc_drive();

    return 0;
}
