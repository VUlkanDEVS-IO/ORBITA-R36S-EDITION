#include "xbox_auth.h"
#include "../src/xbox/cloud_entitlement.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); return 1; } } while (0)
int main(void) {
    const char *owned_json =
        "{\"results\":[{\"titleId\":\"CLOUD-OWNED-1\",\"details\":{\"productId\":\"OWNED123456\",\"hasEntitlement\":true,\"programs\":[\"GAMEPASS\"],\"userSubscriptions\":[\"GAMEPASS\"]}}]}";
    const char *hybrid_json =
        "{\"results\":[{\"titleId\":\"CLOUD-HYBRID-3\",\"details\":{\"productId\":\"HYBRID12345\",\"hasEntitlement\":true,\"programs\":[\"F2P\"]}}]}";
    const char *f2p_json =
        "{\"results\":[{\"titleId\":\"CLOUD-F2P-2\",\"details\":{\"productId\":\"FREE123456\",\"hasEntitlement\":true,\"programs\":[\"F2P\"],\"userPrograms\":[\"F2P\"]}}]}";
    xa_title_t *owned=NULL,*ads=NULL;int owned_n=0,ads_n=0;
    CHECK(xa_parse_titles(owned_json,&owned,&owned_n)==0 && owned_n==1);
    CHECK(strcmp(owned[0].id,"CLOUD-OWNED-1")==0 && strcmp(owned[0].product,"OWNED123456")==0);
    CHECK((owned[0].flags&XA_F_OWNED)!=0 && (owned[0].flags&XA_F_INSUB)!=0);
    CHECK(xa_playable(&owned[0])==1);
    xa_title_t *hybrid=NULL;int hybrid_n=0;
    CHECK(xa_parse_titles(hybrid_json,&hybrid,&hybrid_n)==0 && hybrid_n==1);
    CHECK((hybrid[0].flags&XA_F_ADSUP)!=0);
    CHECK((hybrid[0].flags&XA_F_OWNED)!=0);
    CHECK((hybrid[0].flags&XA_F_ADGRANT)==0);
    free(hybrid);
    CHECK(xa_parse_titles(f2p_json,&ads,&ads_n)==0 && ads_n==1);
    CHECK((ads[0].flags&XA_F_ADGRANT)!=0);
    CHECK((ads[0].flags&XA_F_ADSUP)!=0);
    CHECK((ads[0].flags&XA_F_OWNED)==0); /* ad grant is not a purchase */
    CHECK(xa_merge_f2p(&owned,&owned_n,ads,ads_n)==0);
    int playable=xa_finalize(owned,owned_n);CHECK(playable==2);
    int got_f2p=0;
    for(int i=0;i<playable;i++)if(strcmp(owned[i].product,"FREE123456")==0) {
        got_f2p=1;CHECK(strcmp(owned[i].id,"CLOUD-F2P-2")==0);CHECK((owned[i].flags&XA_F_ADPLAY)!=0);
    }
    CHECK(got_f2p);free(owned);free(ads);
    CHECK(!orbita_cloud_entitlement_may_show_store_qr(ORBITA_CLOUD_ENTITLEMENT_UNKNOWN));
    CHECK(!orbita_cloud_entitlement_may_show_store_qr(ORBITA_CLOUD_ENTITLEMENT_AVAILABLE));
    CHECK(orbita_cloud_entitlement_may_show_store_qr(ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED));
    CHECK(orbita_cloud_entitlement_may_try_cloud(ORBITA_CLOUD_ENTITLEMENT_UNKNOWN));
    CHECK(orbita_cloud_entitlement_may_try_cloud(ORBITA_CLOUD_ENTITLEMENT_AVAILABLE));
    CHECK(!orbita_cloud_entitlement_may_try_cloud(ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED));
    puts("Cloud entitlement/F2P and explicit Store QR gate smoke: PASS");return 0;
}
