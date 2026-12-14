#include "xs_machine.h"
#include "xc_session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void) {
    xsm_cfg_t cfg;
    xsm_cfg_defaults(&cfg, "FORZAHORIZON5", "Forza Horizon 5");
    CHECK(cfg.waittime == 1);
    CHECK(cfg.max_attempts == 2);
    CHECK(cfg.poll_ms == 1000);
    CHECK(cfg.keepalive_ms == 5000);

    char *play = xs_build_play_body("FORZAHORIZON5", "pt-BR");
    CHECK(play != NULL);
    CHECK(strstr(play, "\"titleId\":\"FORZAHORIZON5\"") != NULL);
    CHECK(strstr(play, "\"locale\":\"pt-BR\"") != NULL);
    CHECK(strstr(play, "\"timezoneOffsetMinutes\":180") != NULL);
    free(play);

    CHECK(xs_parse_wait_time("{\"estimatedTotalWaitTimeInSeconds\":125}") == 125);
    xs_status_t status;
    CHECK(xs_parse_state("{\"state\":\"WaitingForResources\",\"estimatedTotalWaitTimeInSeconds\":45}", &status) == 0);
    CHECK(status.st == XS_SS_WAITING);
    CHECK(status.wait_s == 45);

    xs_active_t active[2];
    CHECK(xs_parse_active("{\"sessions\":[{\"sessionPath\":\"v5/sessions/cloud/ABC\",\"titleId\":\"T1\"}]}", active, 2) == 1);
    CHECK(strcmp(active[0].path, "/v5/sessions/cloud/ABC") == 0);
    puts("upstream ORBITA session engine smoke: PASS");
    return 0;
}
