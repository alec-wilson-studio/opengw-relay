#pragma once

GmMapConfig s_KamadanJewelOfIstanOutpost = {
    .map_id = MapId_KamadanJewelOfIstanOutpost,
    .map_file_id = 0x345CC,
    .n_spawnpoints = 1,
    .spawnpoints = {
        { -9067.f, 13218.f, 0 },
    },
};

GmMapConfig s_KainengCenterOutpost = {
    .map_id = MapId_KainengCenterOutpost,
    .map_file_id = 0x265F7,
};

GmMapConfig s_LionsArchOutpost = {
    .map_id = MapId_LionsArchOutpost,
    .map_file_id = 352808,
};

GmMapConfig s_DomainOfAnguish = {
    .map_id = MapId_DomainOfAnguish,
    .map_file_id = 219215,
};

GmMapConfig s_SparkflySwamp = {
    .map_id = MapId_SparkflySwamp,
    .map_file_id = 287493,
};

GmMapConfig s_LornarsPass = {
    .map_id = MapId_LornarsPass,
    .map_file_id = 46594,
};

// rev run-v: step (b)'s map. File id from opengw-core/map_files.json; spawn = placements.json player_start (pathing frame).
GmMapConfig s_LakesideCounty = {
    .map_id = MapId_LakesideCounty,
    .map_file_id = 113021,
    .n_spawnpoints = 1,
    .spawnpoints = {
        { 7319.f, 3343.f, 0 },
    },
};

// rev: the maps a portal row reaches, by id. No spawn row: the logic's arrival point places the player.
// rev test map (jobs/test-map-ascalon.md): the city loads as an explorable instance; spawn = the engine's arrival point (placements.json portal into map148).
// milestone: the live fast-travel arrival (protocol notes, 0x196, plane 0), on the pathing of 113021. The old (6900, 5500) was in no trapezoid: the
// player spawned in a wall and OT's own walks found no path (tests.c test_spawn_on_pathing).
GmMapConfig s_Map148 = { .map_id = (MapId) 148, .map_file_id = 113021, .n_spawnpoints = 1, .spawnpoints = { { 9781.19f, 7863.19f, 0 } } };
GmMapConfig s_Map161 = { .map_id = (MapId) 161, .map_file_id = 113355 };  // stage 2 of act 1 (counsel/act1-ladder.md): the reaper's Onward from 146
GmMapConfig s_Map162 = { .map_id = (MapId) 162, .map_file_id = 113437 };
// fix-spec (rev t10c): every other map a portal, a stage row, an outpost or the boss zone reaches (the engine's maps.json ref_file_id);
// no spawn where a transfer always brings the logic's arrival (the stages); an outpost, loaded straight too (a run's start, map travel), spawns at the
// engine's own start (placements.json's player row), as 148 (fix-spec: else OT puts him near (0, 0), far from the npcs). No town flag, as 148: an outpost loads as an explorable instance, the engine keeps its rules.
GmMapConfig s_Map145 = { .map_id = (MapId) 145, .map_file_id = 116016 };
GmMapConfig s_Map147 = { .map_id = (MapId) 147, .map_file_id = 116025 };  // the act's boss zone
GmMapConfig s_Map160 = { .map_id = (MapId) 160, .map_file_id = 113190 };
GmMapConfig s_Map163 = { .map_id = (MapId) 163, .map_file_id = 113190, .n_spawnpoints = 1, .spawnpoints = { { -6600.f, 1580.f, 0 } } };  // 160's outpost (O1); spawn = placements map163_start
GmMapConfig s_Map164 = { .map_id = (MapId) 164, .map_file_id = 116016 };
GmMapConfig s_Map165 = { .map_id = (MapId) 165, .map_file_id = 113355, .n_spawnpoints = 1, .spawnpoints = { { -500.f, 10000.f, 0 } } };  // 161's outpost (O1); spawn = placements map165_start

GmMapConfig* GetMapConfigForMapId(MapId map_id)
{
    switch (map_id) {
    case MapId_KamadanJewelOfIstanOutpost:
        return &s_KamadanJewelOfIstanOutpost;
    case MapId_KainengCenterOutpost:
        return &s_KainengCenterOutpost;
    case MapId_LionsArchOutpost:
        return &s_LionsArchOutpost;
    case MapId_DomainOfAnguish:
        return &s_DomainOfAnguish;
    case MapId_SparkflySwamp:
        return &s_SparkflySwamp;
    case MapId_LornarsPass:
        return &s_LornarsPass;
    case MapId_LakesideCounty:
        return &s_LakesideCounty;
    case 148:
        return &s_Map148;
    case 161:
        return &s_Map161;
    case 162:
        return &s_Map162;
    case 145:
        return &s_Map145;
    case 147:
        return &s_Map147;
    case 160:
        return &s_Map160;
    case 163:
        return &s_Map163;
    case 164:
        return &s_Map164;
    case 165:
        return &s_Map165;
    default:
        return NULL;
    }
}
