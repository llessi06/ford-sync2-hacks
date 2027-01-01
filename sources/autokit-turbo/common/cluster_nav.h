#ifndef CLUSTER_NAV_H
#define CLUSTER_NAV_H

#include <stdint.h>

#define NAV_STREET_UNITS 21
#define NAV_DEST_UNITS 20
#define NAV_PAIR_MS 200u
#define NAV_DATA_MS 2500u
#define NAV_INSTRUCTION_MS 15000u

/* A complete instruction. Strings are bounded, NUL-terminated UTF-16. */
typedef struct {
    uint32_t valid, data_at;
    uint32_t instruction_at; /* last matched pair or accepted countdown */
    uint32_t reroute, reroute_at;
    uint32_t turn_meters;
    int32_t destination_meters, eta_seconds; /* -1 until supplied */
    uint16_t street[NAV_STREET_UNITS], destination[NAV_DEST_UNITS];
    uint8_t direction, shape; /* shape 0: text and distance without an arrow */
    uint8_t imperial, extra, progress_view;
} NavInstruction;

typedef struct {
    int32_t status, maneuver, turn_meters, destination_meters, eta_seconds;
    int32_t roundabout_exit;
    uint16_t street[NAV_STREET_UNITS], destination[NAV_DEST_UNITS];
    int has_destination;
} NavUpdate;

typedef struct {
    NavInstruction instruction;
    uint32_t pending_at;
    int32_t pending_meters;
    int stopped;
} NavBridge;

typedef struct {
    int factory_idle, phone_owned;
    uint32_t last_draw, instruction_at;
} NavOwnership;

enum NavAction { NAV_KEEP, NAV_DRAW, NAV_CLEAR };

int nav_parse(const char *json, NavUpdate *update);
void nav_reset(NavBridge *bridge);
void nav_update(NavBridge *bridge, const NavUpdate *update, uint32_t now);
int nav_settle_countdown(NavBridge *bridge, uint32_t now);
int nav_instruction_fresh(const NavInstruction *instruction, uint32_t now);
enum NavAction nav_refresh(NavOwnership *owner, const NavInstruction *instruction, uint32_t now);
uint32_t nav_distance_value(uint32_t meters, int imperial, int extra, uint8_t *unit);
uint16_t nav_turn_value(const NavInstruction *instruction, uint8_t *regime, uint8_t *progress);

#endif
