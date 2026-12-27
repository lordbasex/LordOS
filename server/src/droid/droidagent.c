/* droidagent.c — whether what an Android app starts now is an AI agent's doing (droidagent.h). */
#include "droidagent.h"
#include "../hands/hands.h"
#include "../media/mdroidcam.h"
#include "../sound/snd.h"

static int last_agent;                  /* Android's last input was an agent's */
static int late;                        /* what is sent now was asked for by an agent (droidagent_late) */

int droidagent_asks(void) { return late || hands_delivering() || hands_agent_owns_input(); }
int droidagent_late(int agent) {
    int was = late;
    late |= !!agent;
    return was;
}
void droidagent_back(int was) { late = was; }

void droidagent_input(int agent) { last_agent = !!agent; }

int droidagent_now(void) { return droidagent_rule(hands_agent_owns_input(), hands_agent_age(), last_agent); }

int droidagent_busy(void) { return mdroidcam_open() || snd_android_records(); }

int droidagent_gate(int what) {
    if (what == DROIDAGENT_PASS || what == DROIDAGENT_MOVE) return 1;
    int agent = droidagent_asks(), refused = what == DROIDAGENT_PRESS ? agent : what == DROIDAGENT_WHEEL && (late || hands_delivering());
    if (refused && droidagent_busy()) {
        hands_refuse_delivery(HANDS_WHY_NEVER);
        return 0;
    }
    if (refused && (late || !hands_droid_passed())) {
        hands_refuse_delivery(HANDS_WHY_POLICY);
        return 0;
    }
    if (agent || what == DROIDAGENT_PRESS) droidagent_input(agent);
    return 1;
}
