#include "cluster_nav.h"
#include <assert.h>

static void receive(NavBridge *bridge, const char *json, uint32_t now)
{
    NavUpdate update;
    assert(nav_parse(json, &update));
    nav_update(bridge, &update, now);
}

static void start_right(NavBridge *bridge, uint32_t now)
{
    nav_reset(bridge);
    receive(bridge, "{\"NaviManeuverType\":2,\"NaviRemainDistance\":240}", now);
    assert(bridge->instruction.valid);
}

static void countdown_and_pair(void)
{
    NavBridge bridge;
    NavOwnership owner = {0};
    start_right(&bridge, 0);
    owner.factory_idle = 1;
    assert(nav_refresh(&owner, &bridge.instruction, 0) == NAV_DRAW);
    receive(&bridge, "{\"NaviRemainDistance\":220}", 500);
    assert(!nav_settle_countdown(&bridge, 699));
    assert(bridge.instruction.turn_meters == 240);
    assert(nav_settle_countdown(&bridge, 700));
    assert(bridge.instruction.turn_meters == 220 && bridge.instruction.direction == 0xc0);
    assert(nav_refresh(&owner, &bridge.instruction, 700) == NAV_DRAW);

    receive(&bridge, "{\"NaviRemainDistance\":700}", 1000);
    assert(!nav_settle_countdown(&bridge, 1100));
    assert(bridge.instruction.turn_meters == 220);
    receive(&bridge, "{\"NaviManeuverType\":1}", 1199);
    assert(bridge.instruction.valid && bridge.instruction.turn_meters == 700);
    assert(bridge.instruction.direction == 0x40);
    assert(!nav_settle_countdown(&bridge, 1200));
}

static void unmatched_and_implausible(void)
{
    NavBridge bridge;
    start_right(&bridge, 0);
    receive(&bridge, "{\"NaviRemainDistance\":239}", 100);
    assert(nav_settle_countdown(&bridge, 300));
    receive(&bridge, "{\"NaviManeuverType\":1}", 301);
    assert(!bridge.instruction.valid); /* A late turn cannot reuse the consumed distance. */

    start_right(&bridge, 0);
    receive(&bridge, "{\"NaviRemainDistance\":241}", 100);
    assert(nav_settle_countdown(&bridge, 300));
    assert(!bridge.instruction.valid);

    start_right(&bridge, 0);
    receive(&bridge, "{\"NaviRemainDistance\":18}", 100);
    receive(&bridge, "{\"NaviRemainDistance\":227}", 180);
    assert(nav_settle_countdown(&bridge, 380));
    assert(!bridge.instruction.valid); /* A subsequent small change can't undo a suspected reroute. */

    start_right(&bridge, 0);
    receive(&bridge, "{\"NaviRemainDistance\":220}", 100);
    receive(&bridge, "{\"NaviStatus\":0}", 200);
    assert(!nav_settle_countdown(&bridge, 300) && !bridge.instruction.valid);
}

static void expiry(void)
{
    NavBridge bridge;
    unsigned now;
    start_right(&bridge, 0);
    for (now = 1000; now <= 16000; now += 1000) {
        receive(&bridge, "{\"NaviRemainDistance\":240}", now);
        assert(nav_settle_countdown(&bridge, now + 200));
        assert(bridge.instruction.valid);
    }
    receive(&bridge, "{\"NaviRemainDistance\":235}", 18500);
    assert(!nav_settle_countdown(&bridge, 18700) && !bridge.instruction.valid);

    start_right(&bridge, 0);
    for (now = 1000; now < 15000; now += 1000)
        receive(&bridge, "{\"NaviStatus\":1}", now);
    receive(&bridge, "{\"NaviRemainDistance\":239}", 14900);
    assert(nav_settle_countdown(&bridge, 15100) && !bridge.instruction.valid);

    start_right(&bridge, UINT32_MAX - 500);
    receive(&bridge, "{\"NaviRemainDistance\":230}", UINT32_MAX - 100);
    assert(!nav_settle_countdown(&bridge, 98));
    assert(nav_settle_countdown(&bridge, 99) && bridge.instruction.valid);
}

static void expect_street(const NavInstruction *instruction, const char *label)
{
    unsigned n = 0;
    while (*label) {
        assert(n < NAV_STREET_UNITS - 1);
        assert(instruction->street[n++] == (uint16_t)*label++);
    }
    assert(!instruction->street[n]);
}

static void roundabout(void)
{
    NavBridge bridge;
    NavInstruction *instruction = &bridge.instruction;
    start_right(&bridge, 0);
    receive(&bridge, "{\"NaviRemainDistance\":65}", 1200);
    receive(&bridge, "{\"NaviRoadName\":\"W Main St\",\"NaviRoadName\":\"W Main St\","
            "\"NaviOrderType\":16,\"NaviRoundaboutExit\":2,\"NaviManeuverType\":29}", 1230);
    assert(instruction->valid && !instruction->shape && !instruction->direction);
    assert(instruction->turn_meters == 65);
    expect_street(instruction, "Roundabout - Exit 2");
    receive(&bridge, "{\"NaviRemainDistance\":47}", 2200);
    assert(nav_settle_countdown(&bridge, 2400));
    assert(instruction->turn_meters == 47 && !instruction->shape);
    expect_street(instruction, "Roundabout - Exit 2");

    receive(&bridge, "{\"NaviManeuverType\":2,\"NaviRemainDistance\":240,\"NaviRoundaboutExit\":0,"
            "\"NaviRoadName\":\"Main Street\"}", 2600);
    assert(instruction->valid && instruction->shape == 3 && instruction->direction == 0xc0);
    expect_street(instruction, "Main Street");

    receive(&bridge, "{\"NaviManeuverType\":46,\"NaviRemainDistance\":300}", 3000);
    assert(instruction->valid && !instruction->shape);
    expect_street(instruction, "Roundabout - Exit 19");
    receive(&bridge, "{\"NaviRoundaboutExit\":12,\"NaviRemainDistance\":205}", 4000);
    assert(instruction->valid && !instruction->shape);
    expect_street(instruction, "Roundabout - Exit 12");
    receive(&bridge, "{\"NaviManeuverType\":6,\"NaviRoundaboutExit\":20,\"NaviRemainDistance\":300}", 5000);
    assert(instruction->valid && !instruction->shape);
    expect_street(instruction, "Roundabout");
    receive(&bridge, "{\"NaviManeuverType\":8,\"NaviRemainDistance\":300}", 6000);
    assert(!instruction->valid);
}

static void maneuver_and_payload(void)
{
    NavBridge bridge;
    NavInstruction *instruction = &bridge.instruction;
    NavUpdate update;

    nav_reset(&bridge);
    receive(&bridge, "{\"NaviManeuverType\":0,\"NaviRemainDistance\":300}\0\0", 0);
    assert(instruction->valid);
    assert(instruction->direction == 0x00 && instruction->shape == 0x11);
    assert(instruction->turn_meters == 300);

    receive(&bridge, "{\"NaviManeuverType\":18,\"NaviRemainDistance\":180}", 100);
    assert(instruction->valid);
    assert(instruction->direction == 0xff && instruction->shape == 0x04);
    assert(instruction->turn_meters == 180);

    assert(nav_parse("{\"NaviManeuverType\":2}\0\0", &update));
    assert(!nav_parse("{\"NaviManeuverType\":2\0,\"NaviRemainDistance\":100}", &update));
}

int main(void)
{
    countdown_and_pair();
    unmatched_and_implausible();
    expiry();
    roundabout();
    maneuver_and_payload();
    return 0;
}
