#define _POSIX_C_SOURCE 200809L
#include "xbox_services.h"
#include "../auth/msa_auth.h"
#include "cJSON.h"
#include "../../third_party/orbita/source/login/xc_port.h"
#include "../../third_party/orbita/source/login/xbox_auth.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define XBS_BODY_LIMIT (1024u * 1024u)
typedef struct { char *data; size_t size; size_t capacity; int failed; } xbs_buffer_t;
static pthread_mutex_t g_xbs_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_xbs_thread;
static int g_xbs_thread_valid;
static atomic_int g_xbs_busy;
static atomic_int g_xbs_shutdown;
static xbs_status_t g_xbs_status;
static xbs_cloud_game_t g_xbs_cloud_games[XBS_CLOUD_GAME_LIMIT];
static int g_xbs_cloud_game_count;

static size_t xbs_write(char *ptr,size_t size,size_t nmemb,void *userdata) {
    xbs_buffer_t *b=(xbs_buffer_t*)userdata;
    if(size && nmemb>SIZE_MAX/size)return 0;
    size_t n=size*nmemb;
    if(n>XBS_BODY_LIMIT-b->size){b->failed=1;return 0;}
    if(b->size+n+1>b->capacity) {
        size_t cap=b->capacity?b->capacity:4096;
        while(cap<b->size+n+1)cap*=2;
        char *p=(char*)realloc(b->data,cap);
        if(!p){b->failed=1;return 0;}
        b->data=p;b->capacity=cap;
    }
    memcpy(b->data+b->size,ptr,n);
    b->size+=n;b->data[b->size]=0;
    return n;
}
static int xbs_get_contract(const char *url,const char *token,const char *uhs,
                              const char *contract,char **body,long *status) {
    *body=NULL;*status=0;
    CURL *curl=curl_easy_init();
    if(!curl)return -1;
    size_t auth_size=strlen(token)+strlen(uhs)+40;
    char *authorization=(char*)malloc(auth_size);
    if(!authorization){curl_easy_cleanup(curl);return -1;}
    snprintf(authorization,auth_size,"Authorization: XBL3.0 x=%s;%s",uhs,token);
    char contract_header[64];
    snprintf(contract_header,sizeof(contract_header),"x-xbl-contract-version: %s",contract?contract:"2");
    struct curl_slist *headers=NULL;
    headers=curl_slist_append(headers,"Accept: application/json");
    headers=curl_slist_append(headers,"Content-Type: application/json");
    headers=curl_slist_append(headers,contract_header);
    headers=curl_slist_append(headers,"Accept-Language: pt-BR,pt,en-US");
    headers=curl_slist_append(headers,authorization);
    xbs_buffer_t buffer={0};
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_HTTPGET,1L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,xbs_write);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&buffer);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,8L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,18L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
#endif
    CURLcode result=curl_easy_perform(curl);
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    volatile char *wipe=authorization;
    for(size_t i=0;i<auth_size;i++)wipe[i]=0;
    free(authorization);
    if(result!=CURLE_OK||buffer.failed||!buffer.data) {
        free(buffer.data);
        return -1;
    }
    *body=buffer.data;
    return 0;
}
static int xbs_get(const char *url,const char *token,const char *uhs,char **body,long *status) {
    return xbs_get_contract(url,token,uhs,"2",body,status);
}
static const char *xbs_string(cJSON *object,const char *key) {
    cJSON *v=cJSON_GetObjectItemCaseSensitive(object,key);
    return cJSON_IsString(v)?v->valuestring:NULL;
}
static void xbs_copy(char *dst,size_t capacity,const char *src) {
    if(!dst||capacity==0)return;
    snprintf(dst,capacity,"%s",src?src:"");
}
static cJSON *xbs_first_profile(cJSON *root) {
    cJSON *users=cJSON_GetObjectItemCaseSensitive(root,"profileUsers");
    return cJSON_IsArray(users)?cJSON_GetArrayItem(users,0):NULL;
}
static const char *xbs_setting(cJSON *profile,const char *id) {
    cJSON *settings=cJSON_GetObjectItemCaseSensitive(profile,"settings");
    int count=cJSON_GetArraySize(settings);
    for(int i=0;i<count;i++) {
        cJSON *entry=cJSON_GetArrayItem(settings,i);
        const char *name=xbs_string(entry,"id");
        if(name&&strcmp(name,id)==0)return xbs_string(entry,"value");
    }
    return NULL;
}
static int xbs_fetch_profile(const char *token,const char *uhs,xbs_status_t *out) {
    static const char url[]="https://profile.xboxlive.com/users/me/profile/settings?settings=Gamertag,ModernGamertag,GameDisplayName,Gamerscore,GameDisplayPicRaw,AccountTier,Bio,Location";
    char *body=NULL;long status=0;
    if(xbs_get(url,token,uhs,&body,&status)!=0)return -1;
    if(status<200||status>=300){free(body);return (int)status;}
    cJSON *root=cJSON_Parse(body);free(body);
    if(!root)return -1;
    cJSON *profile=xbs_first_profile(root);
    if(!profile){cJSON_Delete(root);return -1;}
    xbs_copy(out->profile.gamertag,sizeof(out->profile.gamertag),xbs_setting(profile,"Gamertag"));
    xbs_copy(out->profile.modern_gamertag,sizeof(out->profile.modern_gamertag),xbs_setting(profile,"ModernGamertag"));
    xbs_copy(out->profile.display_name,sizeof(out->profile.display_name),xbs_setting(profile,"GameDisplayName"));
    xbs_copy(out->profile.gamerscore,sizeof(out->profile.gamerscore),xbs_setting(profile,"Gamerscore"));
    xbs_copy(out->profile.avatar_url,sizeof(out->profile.avatar_url),xbs_setting(profile,"GameDisplayPicRaw"));
    xbs_copy(out->profile.account_tier,sizeof(out->profile.account_tier),xbs_setting(profile,"AccountTier"));
    xbs_copy(out->profile.bio,sizeof(out->profile.bio),xbs_setting(profile,"Bio"));
    xbs_copy(out->profile.location,sizeof(out->profile.location),xbs_setting(profile,"Location"));
    cJSON_Delete(root);
    return out->profile.gamertag[0]?0:-1;
}
static int xbs_fetch_friends(const char *token,const char *uhs,xbs_status_t *out) {
    static const char url[]="https://profile.xboxlive.com/users/me/profile/settings/people/people?settings=Gamertag,GameDisplayName,GameDisplayPicRaw,Gamerscore";
    char *body=NULL;long status=0;
    if(xbs_get(url,token,uhs,&body,&status)!=0)return -1;
    if(status<200||status>=300){free(body);return (int)status;}
    cJSON *root=cJSON_Parse(body);free(body);
    if(!root)return -1;
    cJSON *users=cJSON_GetObjectItemCaseSensitive(root,"profileUsers");
    int count=cJSON_GetArraySize(users);
    out->friends_count=count;
    for(int i=0;i<count&&out->friends_shown<XBS_FRIEND_LIMIT;i++) {
        cJSON *profile=cJSON_GetArrayItem(users,i);
        xbs_friend_t *friend=&out->friends[out->friends_shown];
        xbs_copy(friend->xuid,sizeof(friend->xuid),xbs_string(profile,"id"));
        xbs_copy(friend->gamertag,sizeof(friend->gamertag),xbs_setting(profile,"Gamertag"));
        xbs_copy(friend->display_name,sizeof(friend->display_name),xbs_setting(profile,"GameDisplayName"));
        xbs_copy(friend->gamerscore,sizeof(friend->gamerscore),xbs_setting(profile,"Gamerscore"));
        xbs_copy(friend->avatar_url,sizeof(friend->avatar_url),xbs_setting(profile,"GameDisplayPicRaw"));
        if(friend->gamertag[0]||friend->display_name[0])out->friends_shown++;
    }
    cJSON_Delete(root);
    return 0;
}
static int xbs_fetch_presence(const char *token,const char *uhs,const char *xuid,xbs_status_t *out) {
    char url[320];
    snprintf(url,sizeof(url),"https://userpresence.xboxlive.com/users/xuid(%s)/groups/People?level=all",xuid);
    char *body=NULL;long status=0;
    if(xbs_get_contract(url,token,uhs,"3",&body,&status)!=0)return -1;
    if(status<200||status>=300){free(body);return (int)status;}
    cJSON *root=cJSON_Parse(body);free(body);
    if(!cJSON_IsArray(root)){cJSON_Delete(root);return -1;}
    const cJSON *record;
    cJSON_ArrayForEach(record,root) {
        const char *record_xuid=xbs_string((cJSON*)record,"xuid");
        if(!record_xuid)continue;
        for(int i=0;i<out->friends_shown;i++) {
            xbs_friend_t *friend=&out->friends[i];
            if(!friend->xuid[0]||strcmp(friend->xuid,record_xuid)!=0)continue;
            xbs_copy(friend->presence_state,sizeof(friend->presence_state),
                     xbs_string((cJSON*)record,"state"));
            const cJSON *devices=cJSON_GetObjectItemCaseSensitive((cJSON*)record,"devices");
            const cJSON *device;
            cJSON_ArrayForEach(device,devices) {
                const cJSON *titles=cJSON_GetObjectItemCaseSensitive((cJSON*)device,"titles");
                const cJSON *title;
                cJSON_ArrayForEach(title,titles) {
                    const char *state=xbs_string((cJSON*)title,"state");
                    if(state&&strcasecmp(state,"active")!=0)continue;
                    xbs_copy(friend->current_game,sizeof(friend->current_game),
                             xbs_string((cJSON*)title,"name"));
                    const cJSON *activity=cJSON_GetObjectItemCaseSensitive((cJSON*)title,"activity");
                    xbs_copy(friend->rich_presence,sizeof(friend->rich_presence),
                             xbs_string((cJSON*)activity,"richPresence"));
                    if(friend->current_game[0]||friend->rich_presence[0])break;
                }
                if(friend->current_game[0]||friend->rich_presence[0])break;
            }
            break;
        }
    }
    for(int i=0;i<out->friends_shown;i++) {
        if(!out->friends[i].presence_state[0])
            xbs_copy(out->friends[i].presence_state,sizeof(out->friends[i].presence_state),"Indisponivel");
    }
    cJSON_Delete(root);
    return 0;
}
static int xbs_fetch_self_presence(const char *token,const char *uhs,
                                    xbs_status_t *out) {
    static const char url[]="https://userpresence.xboxlive.com/users/me?level=all";
    char *body=NULL;long status=0;
    if(xbs_get_contract(url,token,uhs,"3",&body,&status)!=0)return -1;
    if(status<200||status>=300){free(body);return (int)status;}
    cJSON *root=cJSON_Parse(body);free(body);
    if(!cJSON_IsObject(root)){cJSON_Delete(root);return -1;}
    xbs_copy(out->profile.presence_state,sizeof(out->profile.presence_state),
             xbs_string(root,"state"));
    const cJSON *devices=cJSON_GetObjectItemCaseSensitive(root,"devices");
    const cJSON *device;
    cJSON_ArrayForEach(device,devices) {
        const cJSON *titles=cJSON_GetObjectItemCaseSensitive((cJSON*)device,"titles");
        const cJSON *title;
        cJSON_ArrayForEach(title,titles) {
            const char *state=xbs_string((cJSON*)title,"state");
            if(state&&strcasecmp(state,"active")!=0)continue;
            xbs_copy(out->profile.current_game,sizeof(out->profile.current_game),
                     xbs_string((cJSON*)title,"name"));
            const cJSON *activity=cJSON_GetObjectItemCaseSensitive((cJSON*)title,"activity");
            xbs_copy(out->profile.rich_presence,sizeof(out->profile.rich_presence),
                     xbs_string((cJSON*)activity,"richPresence"));
            if(out->profile.current_game[0]||out->profile.rich_presence[0])break;
        }
        if(out->profile.current_game[0]||out->profile.rich_presence[0])break;
    }
    int ok=out->profile.presence_state[0]!=0;
    cJSON_Delete(root);
    return ok?0:-1;
}
static int xbs_fetch_achievements(const char *token,const char *uhs,const char *xuid,xbs_status_t *out) {
    char url[320];
    snprintf(url,sizeof(url),"https://achievements.xboxlive.com/users/xuid(%s)/achievements?maxItems=%d&unlockedOnly=true&orderBy=UnlockTime",
             xuid,XBS_ACHIEVEMENT_LIMIT);
    char *body=NULL;long status=0;
    if(xbs_get(url,token,uhs,&body,&status)!=0)return -1;
    if(status<200||status>=300){free(body);return (int)status;}
    cJSON *root=cJSON_Parse(body);free(body);
    if(!root)return -1;
    cJSON *items=cJSON_GetObjectItemCaseSensitive(root,"achievements");
    int count=cJSON_GetArraySize(items);
    out->achievements_unlocked=count;
    for(int i=0;i<count&&out->achievements_shown<XBS_ACHIEVEMENT_LIMIT;i++) {
        cJSON *item=cJSON_GetArrayItem(items,i);
        xbs_achievement_t *achievement=&out->achievements[out->achievements_shown];
        xbs_copy(achievement->name,sizeof(achievement->name),xbs_string(item,"name"));
        xbs_copy(achievement->description,sizeof(achievement->description),xbs_string(item,"description"));
        xbs_copy(achievement->progress_state,sizeof(achievement->progress_state),xbs_string(item,"progressState"));
        cJSON *rewards=cJSON_GetObjectItemCaseSensitive(item,"rewards");
        cJSON *reward=cJSON_IsArray(rewards)?cJSON_GetArrayItem(rewards,0):NULL;
        const char *score=xbs_string(reward,"value");
        xbs_copy(achievement->gamerscore,sizeof(achievement->gamerscore),score);
        if(achievement->name[0])out->achievements_shown++;
    }
    cJSON_Delete(root);
    return 0;
}
static int xbs_valid_avatar_key(const char *key,int allow_profile) {
    if(!key||!*key||strlen(key)>23)return 0;
    if(allow_profile&&strcmp(key,"profile")==0)return 1;
    for(const char *p=key;*p;p++)if(*p<'0'||*p>'9')return 0;
    return 1;
}
static int xbs_download_avatar(const char *url,const char *key) {
    if(!url||strncmp(url,"https://",8)!=0||!xbs_valid_avatar_key(key,1))return -1;
    char path[96];
    snprintf(path,sizeof(path),"account/avatars/%s.jpg",key);
    unsigned char probe[1];
    if(xc_store_load(path,probe,sizeof(probe))>0)return 0;
    CURL *curl=curl_easy_init();
    if(!curl)return -1;
    xbs_buffer_t image={0};
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPGET,1L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,xbs_write);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&image);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,4L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,8L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
#endif
    long status=0;
    CURLcode result=curl_easy_perform(curl);
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_cleanup(curl);
    int ok=result==CURLE_OK&&status>=200&&status<300&&image.data&&image.size>16;
    if(ok)ok=xc_store_save(path,image.data,image.size)==0;
    free(image.data);
    return ok?0:-1;
}
int xbox_services_read_avatar(const char *key,unsigned char **data,size_t *size) {
    if(!data||!size||!xbs_valid_avatar_key(key,1))return -1;
    *data=NULL;*size=0;
    char path[96];
    snprintf(path,sizeof(path),"account/avatars/%s.jpg",key);
    size_t cap=512u*1024u;
    unsigned char *buffer=(unsigned char*)malloc(cap);
    if(!buffer)return -1;
    int n=xc_store_load(path,buffer,cap);
    if(n<=0||(size_t)n==cap){free(buffer);return -1;}
    *data=buffer;*size=(size_t)n;
    return 0;
}
static int xbs_fetch_cloud_library(xbs_cloud_game_t *out,int capacity,int *out_count) {
    if(out_count)*out_count=0;
    if(!out||capacity<1||!out_count)return -1;
    char *gs_token=NULL,*refresh=NULL,*gssv_xsts=NULL;
    char host[128]={0};
    xa_title_t *titles=NULL,*ads=NULL;
    int count=0,ads_count=0,result=-1;
    xc_err_t err={0};
    xa_endpoint_t standard={0},f2p={0};
    if(msa_auth_copy_cloud_credentials(&gs_token,&refresh,host,sizeof(host))!=0 ||
       msa_auth_copy_gssv_xsts(&gssv_xsts)!=0)goto done;
    standard.token=gs_token; /* emprestado: nao liberar aqui */
    snprintf(standard.host,sizeof(standard.host),"%s",host);
    if(xa_fetch_titles(&standard,&titles,&count,&err)!=XA_OK)goto done;
    if(xa_streaming_login("xgpuwebf2p",gssv_xsts,&f2p,&err)==XA_OK) {
        if(xa_fetch_titles(&f2p,&ads,&ads_count,&err)==XA_OK && ads_count>0)
            (void)xa_merge_f2p(&titles,&count,ads,ads_count);
    }
    count=xa_finalize(titles,count);
    if(count>0)(void)xa_fetch_names(titles,count,NULL,&err);
    for(int i=0;i<count && *out_count<capacity;i++) {
        const xa_title_t *t=&titles[i];
        if(!t->product[0]||!t->id[0])continue;
        xbs_cloud_game_t *g=&out[(*out_count)++];
        memset(g,0,sizeof(*g));
        snprintf(g->product,sizeof(g->product),"%s",t->product);
        snprintf(g->title_id,sizeof(g->title_id),"%s",t->id);
        snprintf(g->name,sizeof(g->name),"%s",t->name[0]?t->name:t->product);
        g->flags=XBS_GAME_CLOUD;
        /* hasEntitlement alone also covers subscription entitlements;
           only mark a purchase when no active subscription program explains it. */
        if((t->flags&XA_F_OWNED) && !(t->flags&XA_F_INSUB))g->flags|=XBS_GAME_OWNED;
        if(t->flags&XA_F_INSUB)g->flags|=XBS_GAME_GAMEPASS;
        if(t->flags&(XA_F_ADPLAY|XA_F_ADGRANT))g->flags|=XBS_GAME_F2P;
    }
    result=0;
done:
    free(titles);free(ads);
    xa_endpoint_free(&f2p);
    msa_auth_secure_free(&gs_token);
    msa_auth_secure_free(&refresh);
    msa_auth_secure_free(&gssv_xsts);
    return result;
}

static void *xbs_worker(void *unused) {
    (void)unused;
    xbs_status_t next;
    memset(&next,0,sizeof(next));
    next.state=XBS_LOADING;
    xbs_cloud_game_t cloud_games[XBS_CLOUD_GAME_LIMIT];
    memset(cloud_games,0,sizeof(cloud_games));
    int cloud_count=0;
    char *token=NULL;
    char user_hash[64]={0},xuid[32]={0};
    if(msa_auth_copy_xbox_credentials(&token,user_hash,sizeof(user_hash),xuid,sizeof(xuid))!=0) {
        xbs_copy(next.error,sizeof(next.error),"Token Xbox Live para perfil/social indisponivel.");
        next.state=XBS_FAILED;
    } else {
        int profile=xbs_fetch_profile(token,user_hash,&next);
        int friends=xbs_fetch_friends(token,user_hash,&next);
        int presence=-1;
        if(friends==0&&next.friends_shown>0)
            presence=xbs_fetch_presence(token,user_hash,xuid,&next);
        else if(friends==0)presence=0;
        int self_presence=xbs_fetch_self_presence(token,user_hash,&next);
        if(profile==0&&next.profile.avatar_url[0])
            (void)xbs_download_avatar(next.profile.avatar_url,"profile");
        if(friends==0) {
            for(int i=0;i<next.friends_shown;i++) {
                xbs_friend_t *friend=&next.friends[i];
                if(friend->avatar_url[0]&&friend->xuid[0])
                    (void)xbs_download_avatar(friend->avatar_url,friend->xuid);
            }
        }
        int achievements=xbs_fetch_achievements(token,user_hash,xuid,&next);
        next.profile_ok=profile==0;
        next.friends_ok=friends==0;
        next.presence_ok=presence==0;
        next.self_presence_ok=self_presence==0;
        next.achievements_ok=achievements==0;
        if(next.state!=XBS_FAILED) {
            if(profile!=0 && friends!=0 && achievements!=0) {
                if(profile>0)snprintf(next.error,sizeof(next.error),"Perfil Xbox: HTTP %d.",profile);
                else if(friends>0)snprintf(next.error,sizeof(next.error),"Lista de amigos: HTTP %d.",friends);
                else if(achievements>0)snprintf(next.error,sizeof(next.error),"Conquistas: HTTP %d.",achievements);
                else xbs_copy(next.error,sizeof(next.error),"Servicos Xbox nao retornaram dados validos.");
                next.state=XBS_FAILED;
            } else next.state=XBS_READY;
        }
    }
    next.cloud_library_ok=xbs_fetch_cloud_library(cloud_games,XBS_CLOUD_GAME_LIMIT,&cloud_count)==0;
    next.cloud_game_count=next.cloud_library_ok?cloud_count:0;
    msa_auth_secure_free(&token);
    pthread_mutex_lock(&g_xbs_lock);
    next.generation=g_xbs_status.generation+1;
    g_xbs_cloud_game_count=next.cloud_game_count;
    if(g_xbs_cloud_game_count>0)
        memcpy(g_xbs_cloud_games,cloud_games,(size_t)g_xbs_cloud_game_count*sizeof(cloud_games[0]));
    else memset(g_xbs_cloud_games,0,sizeof(g_xbs_cloud_games));
    g_xbs_status=next;
    pthread_mutex_unlock(&g_xbs_lock);
    atomic_store(&g_xbs_busy,0);
    return NULL;
}
int xbox_services_refresh_async(void) {
    pthread_mutex_lock(&g_xbs_lock);
    if(atomic_load(&g_xbs_busy)) {
        pthread_mutex_unlock(&g_xbs_lock);
        return 1;
    }
    if(g_xbs_thread_valid) {
        pthread_t old=g_xbs_thread;
        g_xbs_thread_valid=0;
        pthread_mutex_unlock(&g_xbs_lock);
        pthread_join(old,NULL);
        pthread_mutex_lock(&g_xbs_lock);
    }
    if(atomic_load(&g_xbs_shutdown)) {
        pthread_mutex_unlock(&g_xbs_lock);
        return -1;
    }
    atomic_store(&g_xbs_busy,1);
    g_xbs_status.state=XBS_LOADING;
    g_xbs_status.error[0]=0;
    g_xbs_status.cloud_library_ok=0;g_xbs_status.cloud_game_count=0;
    g_xbs_cloud_game_count=0;
    memset(g_xbs_cloud_games,0,sizeof(g_xbs_cloud_games));
    if(pthread_create(&g_xbs_thread,NULL,xbs_worker,NULL)!=0) {
        atomic_store(&g_xbs_busy,0);
        g_xbs_status.state=XBS_FAILED;
        xbs_copy(g_xbs_status.error,sizeof(g_xbs_status.error),"Falha ao iniciar consultas Xbox.");
        pthread_mutex_unlock(&g_xbs_lock);
        return -1;
    }
    g_xbs_thread_valid=1;
    pthread_mutex_unlock(&g_xbs_lock);
    return 0;
}
void xbox_services_get_status(xbs_status_t *out) {
    if(!out)return;
    pthread_mutex_lock(&g_xbs_lock);
    *out=g_xbs_status;
    pthread_mutex_unlock(&g_xbs_lock);
}
int xbox_services_cloud_game_count(void) {
    pthread_mutex_lock(&g_xbs_lock);
    int count=g_xbs_cloud_game_count;
    pthread_mutex_unlock(&g_xbs_lock);
    return count;
}
int xbox_services_cloud_game_get(int index,xbs_cloud_game_t *out) {
    if(!out)return 0;
    pthread_mutex_lock(&g_xbs_lock);
    int ok=index>=0&&index<g_xbs_cloud_game_count;
    if(ok)*out=g_xbs_cloud_games[index];
    pthread_mutex_unlock(&g_xbs_lock);
    return ok;
}
int xbox_services_cloud_game_find(const char *product,xbs_cloud_game_t *out) {
    if(!product||!product[0]||!out)return 0;
    pthread_mutex_lock(&g_xbs_lock);
    int ok=0;
    for(int i=0;i<g_xbs_cloud_game_count;i++)
        if(strcasecmp(g_xbs_cloud_games[i].product,product)==0) {
            *out=g_xbs_cloud_games[i];ok=1;break;
        }
    pthread_mutex_unlock(&g_xbs_lock);
    return ok;
}
void xbox_services_shutdown(void) {
    atomic_store(&g_xbs_shutdown,1);
    pthread_mutex_lock(&g_xbs_lock);
    int join=g_xbs_thread_valid;
    pthread_t thread=g_xbs_thread;
    g_xbs_thread_valid=0;
    pthread_mutex_unlock(&g_xbs_lock);
    if(join)pthread_join(thread,NULL);
    pthread_mutex_lock(&g_xbs_lock);
    memset(&g_xbs_status,0,sizeof(g_xbs_status));
    memset(g_xbs_cloud_games,0,sizeof(g_xbs_cloud_games));
    g_xbs_cloud_game_count=0;
    pthread_mutex_unlock(&g_xbs_lock);
}
