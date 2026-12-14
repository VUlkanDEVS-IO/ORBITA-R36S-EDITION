#define _POSIX_C_SOURCE 200809L
#include "xbox_services.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
int main(void) {
    xbs_status_t status;
    xbox_services_get_status(&status);
    if(status.state!=XBS_IDLE)return 1;
    if(xbox_services_refresh_async()!=0)return 2;
    for(int i=0;i<100;i++) {
        struct timespec pause={0,10000000L};
        nanosleep(&pause,NULL);
        xbox_services_get_status(&status);
        if(status.state==XBS_FAILED||status.state==XBS_READY)break;
    }
    if(status.state!=XBS_FAILED)return 3;
    if(strstr(status.error,"Token Xbox Live")==NULL)return 4;
    xbox_services_shutdown();
    puts("Xbox account service no-session smoke: PASS");
    return 0;
}
