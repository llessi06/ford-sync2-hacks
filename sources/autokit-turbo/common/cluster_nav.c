#include "cluster_nav.h"
#include <string.h>

#define COUNTDOWN_MAX_METERS_PER_SECOND 60u
#define COUNTDOWN_SLACK_METERS 20u

void nav_reset(NavBridge *bridge)
{
    memset(bridge, 0, sizeof(*bridge));
    bridge->pending_meters = -1;
    bridge->instruction.destination_meters = -1;
    bridge->instruction.eta_seconds = -1;
}

/* Apple CPManeuverType to stock direction/shape pairs. A missing exit angle
   or direction (e.g. generic off-ramp) is not enough to pick an arrow. */
static const uint8_t symbols[54][2] = {
    [0] = {0x00, 0x11}, /* no turn / straight ahead */
    [1] = {0x40, 0x03}, /* left */
    [2] = {0xc0, 0x03}, /* right */
    [3] = {0x00, 0x11}, /* straight */
    [4] = {0xff, 0x04}, /* U-turn */
    [5] = {0x00, 0x11}, /* follow road */
    [12] = {0x00, 0x15}, /* destination */
    [13] = {0x20, 0x12}, /* keep left */
    [14] = {0xe0, 0x12}, /* keep right */
    [18] = {0xff, 0x04}, /* U-turn at route start */
    [20] = {0x40, 0x03}, /* left at end */
    [21] = {0xc0, 0x03}, /* right at end */
    [24] = {0x40, 0x15}, /* destination left */
    [25] = {0xc0, 0x15}, /* destination right */
    [26] = {0xff, 0x04}, /* U-turn when possible */
    [47] = {0x60, 0x03}, /* sharp left */
    [48] = {0xa0, 0x03}, /* sharp right */
    [49] = {0x20, 0x03}, /* slight left */
    [50] = {0xf0, 0x03}, /* slight right */
};

#define ROUNDABOUT_FIRST_EXIT 28
#define ROUNDABOUT_LAST_EXIT 46
#define ROUNDABOUT_EXIT_MAX (ROUNDABOUT_LAST_EXIT - ROUNDABOUT_FIRST_EXIT + 1)

static void roundabout_label(uint16_t *street, int32_t exit)
{
    const char *label = exit ? "Roundabout - Exit " : "Roundabout";
    unsigned n = 0;

    /* The longest label, "Roundabout - Exit 19", fits the 20-character field. */
    memset(street, 0, NAV_STREET_UNITS * sizeof(*street));
    while (*label)
        street[n++] = (uint16_t)*label++;
    if (exit >= 10)
        street[n++] = (uint16_t)('0' + exit / 10);
    if (exit)
        street[n] = (uint16_t)('0' + exit % 10);
}

int nav_instruction_fresh(const NavInstruction *instruction, uint32_t now)
{
    return instruction->valid && now - instruction->data_at < NAV_DATA_MS
        && now - instruction->instruction_at < NAV_INSTRUCTION_MS
        && (!instruction->reroute || now - instruction->reroute_at < NAV_PAIR_MS);
}

int nav_settle_countdown(NavBridge *bridge, uint32_t now)
{
    NavInstruction *instruction = &bridge->instruction;
    int32_t meters = bridge->pending_meters;

    if (meters < 0 || now - bridge->pending_at < NAV_PAIR_MS)
        return 0;
    bridge->pending_meters = -1;
    if (!instruction->valid)
        return 0;
    if (!nav_instruction_fresh(instruction, now)) {
        instruction->valid = 0;
    } else {
        instruction->turn_meters = (uint32_t)meters;
        instruction->instruction_at = bridge->pending_at;
    }
    return 1;
}

static int plausible_countdown(const NavInstruction *instruction, uint32_t meters, uint32_t now)
{
    uint32_t elapsed = now - instruction->instruction_at;
    if (elapsed > NAV_DATA_MS)
        elapsed = NAV_DATA_MS;
    return meters <= instruction->turn_meters &&
        instruction->turn_meters - meters <= COUNTDOWN_SLACK_METERS +
            elapsed * COUNTDOWN_MAX_METERS_PER_SECOND / 1000;
}

void nav_update(NavBridge *bridge, const NavUpdate *update, uint32_t now)
{
    NavInstruction *instruction = &bridge->instruction;
    int32_t maneuver = update->maneuver;
    int32_t exit = update->roundabout_exit;
    int numbered_roundabout = maneuver >= ROUNDABOUT_FIRST_EXIT && maneuver <= ROUNDABOUT_LAST_EXIT;
    int has_exit = exit >= 1 && exit <= ROUNDABOUT_EXIT_MAX;
    int roundabout = numbered_roundabout || maneuver == 6 || maneuver == 7 || maneuver == 19
        || (maneuver < 0 && has_exit);
    int has_maneuver = maneuver >= 0 || roundabout;
    int32_t meters;

    if (update->status == 0 || update->status == 2) {
        nav_reset(bridge);
        bridge->stopped = 1;
        return;
    }
    if (!has_maneuver)
        nav_settle_countdown(bridge, now);
    if (!nav_instruction_fresh(instruction, now))
        instruction->valid = 0;
    if (update->status == 1)
        bridge->stopped = 0;
    if (bridge->stopped)
        return;

    if (update->destination_meters >= 0)
        instruction->destination_meters = update->destination_meters;
    if (update->eta_seconds >= 0)
        instruction->eta_seconds = update->eta_seconds;
    if (update->has_destination)
        memcpy(instruction->destination, update->destination, sizeof(instruction->destination));

    if (update->status == 1 || update->turn_meters >= 0 || has_maneuver)
        instruction->data_at = now;
    if (!has_maneuver) {
        if (update->turn_meters >= 0) {
            bridge->pending_meters = update->turn_meters;
            bridge->pending_at = now;
            /* Keep this candidate for pairing, but don't apply an implausible
               countdown by itself, even if another distance arrives first. */
            if (instruction->valid && !instruction->reroute
                    && !plausible_countdown(instruction, (uint32_t)update->turn_meters, now)) {
                instruction->reroute = 1;
                instruction->reroute_at = now;
            }
        }
        return;
    }

    meters = update->turn_meters;
    if (meters < 0 && now - bridge->pending_at < NAV_PAIR_MS)
        meters = bridge->pending_meters;
    bridge->pending_meters = -1;
    instruction->valid = 0;
    if (meters < 0)
        return;

    if (roundabout) {
        if (!has_exit)
            exit = numbered_roundabout ? maneuver - ROUNDABOUT_FIRST_EXIT + 1 : 0;
        instruction->direction = instruction->shape = 0;
        roundabout_label(instruction->street, exit);
    } else {
        if ((unsigned)maneuver >= sizeof(symbols) / sizeof(*symbols) || !symbols[maneuver][1])
            return;
        instruction->direction = symbols[maneuver][0];
        instruction->shape = symbols[maneuver][1];
        memcpy(instruction->street, update->street, sizeof(instruction->street));
    }
    instruction->turn_meters = (uint32_t)meters;
    instruction->instruction_at = now;
    instruction->reroute = 0;
    instruction->valid = 1;
}

enum NavAction nav_refresh(NavOwnership *owner, const NavInstruction *instruction, uint32_t now)
{
    if (!owner->factory_idle) {
        owner->phone_owned = 0;
        return NAV_KEEP;
    }
    if (!nav_instruction_fresh(instruction, now)) {
        int was_owned = owner->phone_owned;
        owner->phone_owned = 0;
        return was_owned ? NAV_CLEAR : NAV_KEEP;
    }
    if (!owner->phone_owned || owner->instruction_at != instruction->instruction_at
            || now - owner->last_draw >= 1000u) {
        owner->phone_owned = 1;
        owner->instruction_at = instruction->instruction_at;
        owner->last_draw = now;
        return NAV_DRAW;
    }
    return NAV_KEEP;
}

/* Native converter's near-distance thresholds, from the stock caller sweeps. */
static const uint16_t metric[] = {
    0, 11, 31, 51, 71, 91, 111, 131, 151, 171, 185, 209, 250,
    310, 350, 410, 450, 510, 550, 610, 650, 710, 750, 810, 850, 910
};
static const uint16_t feet[] = {0, 23, 36, 45, 61, 76, 92, 106, 122};
static const uint16_t feet_extra[] = {0, 10, 23, 45, 69, 92, 114};
static const uint16_t feet_extra_value[] = {100, 250, 500, 750, 1000, 1250, 1500};

static unsigned distance_bucket(uint32_t meters, const uint16_t *thresholds, unsigned count)
{
    unsigned n = 0;
    while (n + 1 < count && meters >= thresholds[n + 1])
        ++n;
    return n;
}

uint32_t nav_distance_value(uint32_t meters, int imperial, int extra, uint8_t *unit)
{
    unsigned n;
    if (imperial) {
        *unit = meters < 137 ? 3 : 2;
        if (meters >= 137)
            return (meters + 80u) / 160u;
        if (meters == 136)
            return 1;
        if (extra)
            return feet_extra_value[distance_bucket(meters, feet_extra, sizeof(feet_extra) / sizeof(*feet_extra))];
        return (distance_bucket(meters, feet, sizeof(feet) / sizeof(*feet)) + 1) * 500;
    }
    *unit = meters < 950 ? 1 : 0;
    if (meters >= 950)
        return (meters + 50u) / 100u;
    n = distance_bucket(meters, metric, sizeof(metric) / sizeof(*metric));
    return n <= 10 ? n * 200 : (n - 6) * 500;
}

uint16_t nav_turn_value(const NavInstruction *instruction, uint8_t *regime, uint8_t *progress)
{
    uint32_t meters = instruction->turn_meters;
    uint8_t unit;
    uint32_t value = nav_distance_value(meters, instruction->imperial, instruction->extra, &unit);
    *regime = unit == 1 ? 2 : unit == 2 ? 1 : unit;
    *progress = meters >= 1000 ? 255 : (uint8_t)(meters * 255 / 1000);
    if (unit == 1 || unit == 3)
        value /= 50;
    else if (instruction->progress_view)
        value *= 10;
    return value > 65535u ? 65535u : (uint16_t)value;
}
