#pragma once
#include <stdint.h>
#include "EPPractice.h"
#ifdef __cplusplus
extern "C" {
#endif
// Read-only stage data. No x86, Windows or managed code is loaded as executable.
typedef struct {
    int x, y, z, face, heavy, punch, walk, hp, hurt;
} EPStagePlayer;
typedef struct {
    EPStagePlayer hero;
    int cameraX, cameraY, backX, backY, mapWidth, mapHeight;
    int tick, defeated, enemies, complete, hasFloor, phase, remaining;
    int gateX, gateY;
    int pcMotion, running, longJumpReady, hop; // 0 none, 1 short, 2 long
    int runs, shortJumps, longJumps;
    int stageEnemies,eastOpen;
    int hasNext,mapIndex,passage;
    int keyPhase; // 0 hidden, 1 revealing, 2 available, 3 held, 4 lift active
    int liftHeight;
    int upper; // 1 lower pair, 2 climb and upper disc, 3 north bridge
    int hasNorth, north; // 1 fighting, 2 key available, 3 returning, 4 second lift, 5 upper exit
    int hasThird; // HD MAP002 entry available
    int hasCrossing, crossing; // 1 Tracers, 2 gap, 3 far bank, 4 ambush, 5 drops or legacy clear, 6 saws, 7 discs, 8 clear
    int hasSaws,drops,mines,planted; // drops bit 0 energy, bit 1 mine
    int pickupTarget,picking; // 1 energy, 2 mine, 3 candy, 4 special key, 5 small battery, 6 east disk, 7 center disk, 8 MAP003 first disk, 9 second disk, 0 none
    int pickupNotice,healed; // ticks left for the last pickup, actual HP gained (-1 for mine)
    int hasIsland,dialogue; // crossing 8 path, 9 approach, 10 dialogue, 11 return or legacy clear
    int hasTrade,candy,specialKey; // 12 climb, 13 return shortcut, 14 deliver, 15 approach, 16 talk, 17 reward, 18 collect, 19 return or legacy clear
    int tradeAction; // 1 shortcut to candy, 2 shortcut back, 3 give candy, 4 east road, 5 return to lift, 6 insert east disk, 7 insert center disk
    int hasWestRoute,bridgeAge,westEnergy; // 20 saws, 21 discs, 22..27 steps, 28 bridge, 29 guard, 30 onward
    int hasUpperRoute,routeJump; // 30..33 posts, 34 combat, 35 climb, 36..40 return, 41 candy descent
    int hasEastRoute; // 19 return with key, 42..43 road, 44..46 posts, 47..49 upper deck
    int hasRamp,eastDisk,jumpWarning; // 49 launch, 50 incline, 51..59 stairs, 61 deck, 62..63 disk
    int hasDiskLift,centerDisk; // 63..66 key battle, 67..72 lift, 73..76 center key
    int hasTerminal; // 76..83 descent and Diod, 84..89 west, 90..98 return to upper gate
    int hasBoss1,bossPhase,bossHP; // MAPBOSS1: drop, approach, punch, dive, recovery, break, victory
    int hasMap3,rainPhase; // MAP003: entry, first group, second group, nut, conveyor
    int hasRainBelts; // rainPhase 6 mount, 7 belt, 8 guards, 9 approach, 10 belt, 11 landing
    int hasRainGate; // 11 west nut, 12 stairs, 13 bolts, 14 east nut, 15 door, 16 clear
    int hasRainKey,rainKey; // 16 ledge, 17 drop, 18 approach, 19..20 bolts, 21..24 climb, 25 handoff, 26 disk, 27 clear
    int hasRainLower,rainSecondKey; // 27..36 descent, 37 encounter, 38 silver disk, 39 clear
    int hasRainEast; // 39 approach, 40..44 belts, 45 motor, 46..48 guards, 49..50 stairs
    int hasCliff,cliffPhase;
    int hasSwitches,pressedMask,sinkTicks; // MAP004 plate bits: left, top, right
    int hasMachine,machineMask,beamCue; // MAPBOSS3 live fans (top=1, center=2, bottom=4), 1 warning / 2 live / 3 warning with wall arc
    int hasTunnel,tunnelReach; // MAPBOSS3 tunnel and rock contact
    int hasEncounter,encounterLines; // MAP004 summit conversation and exit
    int hasHeights,upperFlight; // MAP004 eastern steps and upper gallery
    int hasCave,rockHP; // MAP004 eastern crossing, phone and breakable rock
    int pillarJump; // MAP004: 0 walking, 1 waiting for A, 2 airborne
    int hasSummit; // 50 stairs, 51..52 landing, 53..54 fence, 55 guards, 56..61 steps, 62..63 exit
    int guide; // EP_GUIDE_* for the path above the lift
} EPStageState;
enum {
    EP_GUIDE_FIGHT=0, EP_GUIDE_CENTER, EP_GUIDE_CLIMB, EP_GUIDE_CROSS,
    EP_GUIDE_DOWN, EP_GUIDE_UP, EP_GUIDE_STEP, EP_GUIDE_NORTH, EP_GUIDE_EAST,
    EP_GUIDE_ENTRY, EP_GUIDE_PAD, EP_GUIDE_KEY,
    EP_GUIDE_DESCEND, EP_GUIDE_ALIGN, EP_GUIDE_WEST, EP_GUIDE_BOARD,
    EP_GUIDE_RIDE, EP_GUIDE_EXIT, EP_GUIDE_LANDING, EP_GUIDE_GAP, EP_GUIDE_APPROACH
};
// Touch flags supplement a horizontal direction. Hardware pads use the
// original direction edges, independent of the touch gesture recognizer.
enum { EP_TOUCH_MOVE=128, EP_TOUCH_RUN=256 };
enum { EP_MAP3_ARRIVE=1073741824 };
enum { EP_BOSS_ARRIVE=134217728, EP_BOSS_SLAM=268435456, EP_BOSS_CLEAR=536870912 };
enum { EP_STAGE_W=320, EP_STAGE_H=200, EP_STAGE_DAMAGE=32, EP_STAGE_BREAK=64, EP_STAGE_RUN=128, EP_STAGE_MEDIUM=256, EP_STAGE_HEAVY=512, EP_STAGE_FINISH=1024, EP_STAGE_STAIRS=2048, EP_STAGE_ARRIVE=4096, EP_STAGE_LIFT=8192, EP_STAGE_UPPER=16384, EP_STAGE_NORTH=32768, EP_STAGE_KEY=65536, EP_STAGE_RETURN=131072, EP_STAGE_WEST_LIFT=262144, EP_STAGE_THIRD=524288, EP_STAGE_GAP=1048576, EP_STAGE_AMBUSH=2097152, EP_STAGE_LOOT=4194304, EP_STAGE_SAWS=8388608, EP_STAGE_MINE=16777216, EP_STAGE_ISLAND=33554432, EP_STAGE_TALK=67108864 };
void *ep_stage_open(const char *play, char *error, int capacity);
// PNG bytes are borrowed until the synchronous callback returns. It writes
// top-down premultiplied RGBA, cropping the upper-left source rectangle first.
typedef int (*EPStagePNG)(const uint8_t *png, int length, int sourceW, int sourceH,
                          int cropW, int cropH, int w, int h, uint8_t *out);
// Probe folder structure or the PAK index, then verify PAK contents on import.
int ep_stage_check_pak(const char *path);
int ep_stage_has_hd(const char *root);
int ep_stage_attach_hd(void *handle, const char *root, EPStagePNG decode, char *error, int capacity);
enum { EP_HD_W=640, EP_HD_H=400 };
void ep_stage_reset(void *handle);
void ep_stage_start_next(void *handle);
void ep_stage_start_machine(void *stage,int heavy,int skipDialogue);
void ep_stage_start_tunnel(void *stage,int heavy,int inner);
void ep_stage_start_encounter(void *stage,int heavy,int battle);
void ep_stage_start_heights(void *stage,int heavy,int onGallery);
void ep_stage_start_cave(void *stage,int heavy,int atPhone);
void ep_stage_start_switches(void *stage,int heavy,int inRoom);
void ep_stage_start_cliff(void *stage,int heavy);
void ep_stage_start_summit(void *stage,int heavy);
void ep_stage_start_rain_east(void *stage,int heavy);
void ep_stage_start_rain_lower(void *stage,int heavy);
void ep_stage_start_rain_key(void *stage,int heavy);
void ep_stage_start_rain_gate(void *stage,int heavy);
void ep_stage_start_belts(void *stage,int heavy);
void ep_stage_start_map3(void *stage,int heavy);
void ep_stage_start_boss1(void *stage,int heavy);
void ep_stage_start_terminal(void *stage,int heavy,int powered);
void ep_stage_start_disk(void *handle,int heavy,int byLift);
void ep_stage_start_ramp(void *handle,int heavy);
void ep_stage_start_east(void *handle,int heavy);
void ep_stage_start_posts(void *handle,int heavy);
void ep_stage_start_west(void *handle,int heavy,int atBridge);
void ep_stage_start_trade(void *handle,int heavy);
void ep_stage_start_island(void *handle,int heavy);
void ep_stage_start_rewards(void *handle, int heavy);
void ep_stage_start_crossing(void *handle, int heavy, int farBank);
void ep_stage_start_return(void *handle, int heavy);
void ep_stage_start_north(void *handle, int heavy);
void ep_stage_start_upper(void *handle, int heavy);
void ep_stage_close(void *handle);
unsigned ep_stage_tick(void *handle, unsigned keys);
EPStageState ep_stage_state(const void *handle);
int ep_stage_draw(const void *handle, uint8_t *rgba, int length, int transparent);
#ifdef __cplusplus
}
#endif
