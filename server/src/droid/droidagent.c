/* droidagent.c — whether what an Android app starts now is an AI agent's doing (droidagent.h). */
#include "droidagent.h"
#include "../hands/hands.h"
#include "../media/mdroidcam.h"
#include "../sound/snd.h"

static int last_agent;                  /* Android's last input was an agent's */
static int late;                        /* what is sent now was asked for by an agent (droidagent_late) */

int droidagent_asks(void) { return late || hands_delivering() || hands_agent_owns_input(); }
void droidagent_late(int agent) { late = !!agent; }

void droidagent_input(int agent) { last_agent = agent || late; }

int droidagent_now(void) { return droidagent_rule(hands_agent_owns_input(), hands_agent_age(), last_agent); }

int droidagent_refused(int what) {
    if (!(what == DROIDAGENT_WHEEL ? late || hands_delivering() : droidagent_asks())) return 0;
    if (!mdroidcam_open() && !snd_android_records()) return 0;
    hands_refuse_delivery(HANDS_WHY_NEVER);
    return 1;
}
