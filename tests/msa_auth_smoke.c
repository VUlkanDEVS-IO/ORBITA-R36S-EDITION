#include "msa_auth.h"
#include <stdio.h>
#include <string.h>
int main(void) {
    int rc=msa_auth_start();
    if(rc==0)return 1;
    msa_status_t status;
    msa_auth_get_status(&status);
    if(status.state!=MSA_FAILED)return 2;
    if(strstr(status.error,"Client ID do Xbox.com")==NULL)return 3;
    msa_auth_shutdown();
    puts("Xbox auth safe-mode gate: PASS");
    return 0;
}
