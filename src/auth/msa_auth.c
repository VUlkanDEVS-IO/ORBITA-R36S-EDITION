#define _POSIX_C_SOURCE 200809L
#include "msa_auth.h"
#include "xc_port.h"
#include "cJSON.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define MSA_CLIENT_ID_DEFAULT "1f907974-e22b-4810-a9de-d9647380c97e"
#define MSA_SCOPE "XboxLive.signin openid profile offline_access"
#define MSA_BODY_LIMIT (256u * 1024u)
#define MSA_REFRESH_FILE "auth/refresh-token.dat"

typedef struct { char *p; size_t n, cap; int failed; } response_t;
static pthread_mutex_t g_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid=0;
static atomic_int g_cancel=0;
static msa_status_t g_status={0};
static char *g_gssv_token;
static char *g_gssv_xsts;
static char *g_cloud_refresh;
static char *g_xbl_token;
static char g_xbl_uhs[64];
static char g_xbl_xuid[32];
static char g_gssv_host[128];

void msa_auth_secure_free(char **p) {
    if(!p||!*p)return;
    volatile char *v=*p; size_t n=strlen(*p);
    while(n--)*v++=0;
    free(*p);*p=NULL;
}
static void set_status(msa_state_t state,const char *msg,const char *err) {
    pthread_mutex_lock(&g_lock);
    g_status.state=state;
    if(msg)snprintf(g_status.message,sizeof(g_status.message),"%s",msg);
    if(err)snprintf(g_status.error,sizeof(g_status.error),"%s",err);
    pthread_mutex_unlock(&g_lock);
}
void msa_auth_get_status(msa_status_t *out) {
    if(!out)return;
    pthread_mutex_lock(&g_lock);*out=g_status;pthread_mutex_unlock(&g_lock);
}
static size_t append_body(char *ptr,size_t size,size_t nmemb,void *userdata) {
    response_t *r=(response_t*)userdata;
    if(size && nmemb>SIZE_MAX/size)return 0;
    size_t n=size*nmemb;
    if(n>MSA_BODY_LIMIT-r->n){r->failed=1;return 0;}
    if(r->n+n+1>r->cap){
        size_t cap=r->cap?r->cap:4096;
        while(cap<r->n+n+1)cap*=2;
        char *p=(char*)realloc(r->p,cap);
        if(!p){r->failed=1;return 0;}r->p=p;r->cap=cap;
    }
    memcpy(r->p+r->n,ptr,n);r->n+=n;r->p[r->n]=0;return n;
}
static int https_post_extra(const char *url,const char *content_type,const char *extra_header,const char *body,char **out,long *http) {
    *out=NULL;*http=0;
    CURL *c=curl_easy_init();if(!c)return -1;
    response_t r={0};
    struct curl_slist *headers=NULL;
    char h1[128];snprintf(h1,sizeof(h1),"Content-Type: %s",content_type);
    headers=curl_slist_append(headers,h1);
    headers=curl_slist_append(headers,"Accept: application/json");
    if(extra_header)headers=curl_slist_append(headers,extra_header);
    headers=curl_slist_append(headers,"Connection: close");
    curl_easy_setopt(c,CURLOPT_URL,url);
    curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(c,CURLOPT_POST,1L);
    curl_easy_setopt(c,CURLOPT_POSTFIELDS,body);
    curl_easy_setopt(c,CURLOPT_POSTFIELDSIZE,(long)strlen(body));
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,append_body);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&r);
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,12L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,25L);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");
#endif
    CURLcode rc=curl_easy_perform(c);
    curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,http);
    curl_slist_free_all(headers);curl_easy_cleanup(c);
    if(rc!=CURLE_OK||r.failed||!r.p){free(r.p);return -1;}
    *out=r.p;return 0;
}
static int https_post(const char *url,const char *content_type,const char *body,char **out,long *http) {
    return https_post_extra(url,content_type,NULL,body,out,http);
}
static const char *jstr(cJSON *j,const char *key) {
    cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);
    return cJSON_IsString(v)?v->valuestring:NULL;
}
static int jint(cJSON *j,const char *key,int def) {
    cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);
    return cJSON_IsNumber(v)?v->valueint:def;
}
static char *form_encode(const char *s) {
    static const char hex[]="0123456789ABCDEF";
    size_t n=strlen(s);char *o=malloc(n*3+1);if(!o)return NULL;char *p=o;
    for(;*s;s++){unsigned char c=(unsigned char)*s;
        if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')*p++=(char)c;
        else if(c==' ')*p++='+';
        else {*p++='%';*p++=hex[c>>4];*p++=hex[c&15];}
    }*p=0;return o;
}
static int cancelled(void){return atomic_load(&g_cancel)!=0;}
static int wait_seconds(int sec) {
    for(int i=0;i<sec*10;i++){if(cancelled())return -1;xcn_sleep_ms(100);}
    return 0;
}
static const char *client_id(void) {
    const char *v=getenv("ORBITA_CLIENT_ID");
    return v&&*v?v:MSA_CLIENT_ID_DEFAULT;
}
static int request_device(char **device,char **user,char **uri,int *interval,int *expires) {
    *device=*user=*uri=NULL;
    char *id=form_encode(client_id()),*scope=form_encode(MSA_SCOPE);
    if(!id||!scope){free(id);free(scope);return -1;}
    size_t n=strlen(id)+strlen(scope)+sizeof("client_id=&scope=");char *body=malloc(n);
    if(!body){free(id);free(scope);return -1;}
    int body_len=snprintf(body,n,"client_id=%s&scope=%s",id,scope);
    free(id);free(scope);
    if(body_len<0||(size_t)body_len>=n){msa_auth_secure_free(&body);return -1;}
    char *resp=NULL;long code=0;
    int rc=https_post("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode","application/x-www-form-urlencoded",body,&resp,&code);
    msa_auth_secure_free(&body);if(rc||code<200||code>=300){free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j)return -1;
    const char *d=jstr(j,"device_code"),*u=jstr(j,"user_code"),*v=jstr(j,"verification_uri");
    if(d&&u&&v){*device=strdup(d);*user=strdup(u);*uri=strdup(v);}
    *interval=jint(j,"interval",5);*expires=jint(j,"expires_in",900);
    cJSON_Delete(j);
    if(!*device||!*user||!*uri){msa_auth_secure_free(device);free(*user);*user=NULL;free(*uri);*uri=NULL;return -1;}
    if(*interval<1)*interval=5;if(*interval>30)*interval=30;
    return 0;
}
static int poll_device(const char *device,char **access,char **refresh,int *slowdown) {
    *access=*refresh=NULL;
    char *id=form_encode(client_id()),*dc=form_encode(device);
    if(!id||!dc){free(id);free(dc);return -1;}
    size_t n=strlen(id)+strlen(dc)+128;char *body=malloc(n);
    if(!body){free(id);free(dc);return -1;}
    snprintf(body,n,"grant_type=urn:ietf:params:oauth:grant-type:device_code&client_id=%s&device_code=%s",id,dc);
    msa_auth_secure_free(&id);msa_auth_secure_free(&dc);
    char *resp=NULL;long code=0;
    int rc=https_post("https://login.microsoftonline.com/consumers/oauth2/v2.0/token","application/x-www-form-urlencoded",body,&resp,&code);
    msa_auth_secure_free(&body);if(rc){free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j)return -1;
    if(code>=200&&code<300){
        const char *a=jstr(j,"access_token"),*r=jstr(j,"refresh_token");
        if(a)*access=strdup(a);if(r)*refresh=strdup(r);cJSON_Delete(j);
        return *access&&*refresh?1:-1;
    }
    const char *e=jstr(j,"error");int result=-1;
    if(e&&!strcmp(e,"authorization_pending"))result=0;
    else if(e&&!strcmp(e,"slow_down")){*slowdown+=5;result=0;}
    else if(e&&(!strcmp(e,"expired_token")||!strcmp(e,"bad_verification_code")))result=-2;
    else if(e&&(!strcmp(e,"authorization_declined")||!strcmp(e,"access_denied")))result=-3;
    cJSON_Delete(j);return result;
}
static int refresh_access(const char *refresh,char **access,char **new_refresh,int *invalid_grant) {
    *access=*new_refresh=NULL;
    if(invalid_grant)*invalid_grant=0;
    char *id=form_encode(client_id()),*rt=form_encode(refresh),*scope=form_encode(MSA_SCOPE);
    if(!id||!rt||!scope){free(id);free(rt);free(scope);return -1;}
    size_t n=strlen(id)+strlen(rt)+strlen(scope)+100;char *body=malloc(n);
    if(!body){free(id);free(rt);free(scope);return -1;}
    snprintf(body,n,"client_id=%s&grant_type=refresh_token&refresh_token=%s&scope=%s",id,rt,scope);
    msa_auth_secure_free(&id);msa_auth_secure_free(&rt);free(scope);
    char *resp=NULL;long code=0;
    int rc=https_post("https://login.microsoftonline.com/consumers/oauth2/v2.0/token","application/x-www-form-urlencoded",body,&resp,&code);
    msa_auth_secure_free(&body);
    if(rc){free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j)return -1;
    if(code<200||code>=300) {
        const char *error=jstr(j,"error");
        if(invalid_grant&&error&&!strcmp(error,"invalid_grant"))*invalid_grant=1;
        cJSON_Delete(j);return -1;
    }
    const char *a=jstr(j,"access_token"),*r=jstr(j,"refresh_token");
    if(a)*access=strdup(a);if(r)*new_refresh=strdup(r);cJSON_Delete(j);
    return *access?0:-1;
}
static void log_auth_http_failure(const char *stage,int transport,long http,const char *response) {
    cJSON *j=response?cJSON_Parse(response):NULL;
    const char *error=jstr(j,"error");
    const char *description=jstr(j,"error_description");
    if(!description)description=jstr(j,"message");
    if(!description)description=jstr(j,"Message");
    cJSON *xerr=cJSON_GetObjectItemCaseSensitive(j,"XErr");
    int xerr_value=cJSON_IsNumber(xerr)?xerr->valueint:0;
    xc_log("[auth][diag] stage=%s transport=%d http=%ld error=%s xerr=%d description=%s",
           stage,transport,http,error?error:"(none)",xerr_value,
           description?description:"(none)");
    cJSON_Delete(j);
}
static int xsts_authorize(const char *user_token,const char *relying_party,
                          char **xsts,char *uhs,size_t uhs_cap,
                          char *xuid,size_t xuid_cap) {
    *xsts=NULL;
    cJSON *req=cJSON_CreateObject(),*props=cJSON_CreateObject();
    cJSON *users=cJSON_CreateArray();
    if(!req||!props||!users){cJSON_Delete(req);cJSON_Delete(props);cJSON_Delete(users);return -1;}
    cJSON_AddStringToObject(props,"SandboxId","RETAIL");
    cJSON_AddItemToArray(users,cJSON_CreateString(user_token));
    cJSON_AddItemToObject(props,"UserTokens",users);
    cJSON_AddItemToObject(req,"Properties",props);
    cJSON_AddStringToObject(req,"RelyingParty",relying_party);
    cJSON_AddStringToObject(req,"TokenType","JWT");
    char *body=cJSON_PrintUnformatted(req);cJSON_Delete(req);
    if(!body)return -1;
    char *resp=NULL;long code=0;
    int rc=https_post_extra("https://xsts.auth.xboxlive.com/xsts/authorize",
        "application/json","x-xbl-contract-version: 1",body,&resp,&code);
    msa_auth_secure_free(&body);
    if(rc||code<200||code>=300){log_auth_http_failure("xsts.authorize",rc,code,resp);free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j){xc_log("[auth][diag] stage=xsts.authorize invalid_json");return -1;}
    const char *token=jstr(j,"Token");
    cJSON *claims=cJSON_GetObjectItemCaseSensitive(j,"DisplayClaims");
    cJSON *xui=claims?cJSON_GetObjectItemCaseSensitive(claims,"xui"):NULL;
    cJSON *first=cJSON_IsArray(xui)?cJSON_GetArrayItem(xui,0):NULL;
    const char *claim_uhs=first?jstr(first,"uhs"):NULL;
    const char *claim_xid=first?jstr(first,"xid"):NULL;
    if(token)*xsts=strdup(token);
    if(uhs&&uhs_cap&&claim_uhs)snprintf(uhs,uhs_cap,"%s",claim_uhs);
    if(xuid&&xuid_cap&&claim_xid)snprintf(xuid,xuid_cap,"%s",claim_xid);
    cJSON_Delete(j);
    return *xsts?0:-1;
}
static int xbox_exchange(const char *access,char **xsts,char **xsts_xbox,
                         char *uhs,size_t uhs_cap,char *xuid,size_t xuid_cap) {
    *xsts=NULL;*xsts_xbox=NULL;
    if(uhs&&uhs_cap)uhs[0]=0;
    if(xuid&&xuid_cap)xuid[0]=0;
    cJSON *req=cJSON_CreateObject(),*props=cJSON_CreateObject();
    if(!req||!props){cJSON_Delete(req);cJSON_Delete(props);return -1;}
    cJSON_AddStringToObject(props,"AuthMethod","RPS");
    cJSON_AddStringToObject(props,"SiteName","user.auth.xboxlive.com");
    size_t ticket_len=strlen(access)+3;char *ticket=malloc(ticket_len);
    if(!ticket){cJSON_Delete(req);cJSON_Delete(props);return -1;}
    snprintf(ticket,ticket_len,"d=%s",access);
    cJSON_AddStringToObject(props,"RpsTicket",ticket);msa_auth_secure_free(&ticket);
    cJSON_AddItemToObject(req,"Properties",props);
    cJSON_AddStringToObject(req,"RelyingParty","http://auth.xboxlive.com");
    cJSON_AddStringToObject(req,"TokenType","JWT");
    char *body=cJSON_PrintUnformatted(req);cJSON_Delete(req);
    if(!body)return -1;
    char *resp=NULL;long code=0;
    int rc=https_post("https://user.auth.xboxlive.com/user/authenticate",
                      "application/json",body,&resp,&code);
    msa_auth_secure_free(&body);
    if(rc||code<200||code>=300){free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j)return -1;
    const char *user_token=jstr(j,"Token");
    char *user=user_token?strdup(user_token):NULL;
    cJSON_Delete(j);
    if(!user)return -1;

    set_status(MSA_XSTS,"Validando autorização XSTS...",NULL);
    int cloud_rc=xsts_authorize(user,"http://gssv.xboxlive.com/",xsts,NULL,0,NULL,0);
    if(cloud_rc==0) {
        /* Profile, People and Achievements use a distinct Xbox Live relying party. */
        (void)xsts_authorize(user,"http://xboxlive.com",xsts_xbox,uhs,uhs_cap,xuid,xuid_cap);
    }
    msa_auth_secure_free(&user);
    if(cloud_rc!=0)return -1;
    return 0;
}
static int xbox_gssv_login(const char *xsts,const char *offering,char **gs_token,char *host,size_t host_cap) {
    *gs_token=NULL;
    char url[256];
    snprintf(url,sizeof(url),"https://%s.gssv-play-prod.xboxlive.com/v2/login/user",offering);
    cJSON *req=cJSON_CreateObject();
    if(!req)return -1;
    cJSON_AddStringToObject(req,"token",xsts);
    cJSON_AddStringToObject(req,"offeringId",offering);
    char *body=cJSON_PrintUnformatted(req);cJSON_Delete(req);
    if(!body)return -1;
    char *resp=NULL;long code=0;
    int rc=https_post_extra(url,"application/json","x-gssv-client: XboxComBrowser",body,&resp,&code);
    msa_auth_secure_free(&body);
    if(rc||code<200||code>=300){log_auth_http_failure("gssv.login",rc,code,resp);free(resp);return -1;}
    cJSON *j=cJSON_Parse(resp);free(resp);if(!j){xc_log("[auth][diag] stage=gssv.login invalid_json");return -1;}
    const char *token=jstr(j,"gsToken");
    cJSON *settings=cJSON_GetObjectItemCaseSensitive(j,"offeringSettings");
    cJSON *regions=settings?cJSON_GetObjectItemCaseSensitive(settings,"regions"):NULL;
    const char *base=NULL;
    int n=cJSON_GetArraySize(regions);
    for(int i=0;i<n;i++){
        cJSON *region=cJSON_GetArrayItem(regions,i);
        cJSON *is_default=cJSON_GetObjectItemCaseSensitive(region,"isDefault");
        if(cJSON_IsTrue(is_default)){base=jstr(region,"baseUri");break;}
    }
    char *copy=token?strdup(token):NULL;
    if(base&&copy){
        const char *p=strstr(base,"://");p=p?p+3:base;
        snprintf(host,host_cap,"%s",p);
        char *slash=strchr(host,'/');if(slash)*slash=0;
    }
    cJSON_Delete(j);
    if(!copy||!host[0]){msa_auth_secure_free(&copy);return -1;}
    *gs_token=copy;
    return 0;
}
static void *auth_worker(void *unused) {
    (void)unused;
    set_status(MSA_REQUESTING,"Conectando à Microsoft...",NULL);
    char *refresh=NULL,*access=NULL,*new_refresh=NULL,*device=NULL,*user=NULL,*uri=NULL,*xsts=NULL,*xsts_xbox=NULL;
    char hash[64]={0},xuid[32]={0};int interval=5,expires=900;
    char saved[8192]={0};
    int saved_n=xc_store_load(MSA_REFRESH_FILE,saved,sizeof(saved)-1);
    if(saved_n>0&&saved_n<(int)sizeof(saved)){saved[saved_n]=0;refresh=strdup(saved);}
    volatile char *sv=saved;for(size_t i=0;i<sizeof(saved);i++)sv[i]=0;

    if(refresh){
        int refresh_invalid=0;
        if(refresh_access(refresh,&access,&new_refresh,&refresh_invalid)==0){
            if(new_refresh){
                if(xc_store_save(MSA_REFRESH_FILE,new_refresh,strlen(new_refresh))==0) {
                    msa_auth_secure_free(&refresh);refresh=new_refresh;new_refresh=NULL;
                } else {
                    xc_log("[auth] Refresh token rotation could not be persisted; keeping prior token");
                }
            }
        } else {
            if(refresh_invalid) {
                /* Preserve the on-disk credential: only a successful interactive
                   replacement may overwrite it. A failed refresh is not permission
                   to erase the user's saved account. */
                xc_log("[auth] Microsoft rejected the refresh token (invalid_grant); preserving stored credential");
            } else {
                xc_log("[auth] OAuth refresh failed without invalid_grant; preserving stored refresh token");
            }
            msa_auth_secure_free(&refresh);
        }
    }
    if(!access){
        set_status(MSA_REQUESTING,"Solicitando código de dispositivo...",NULL);
        if(request_device(&device,&user,&uri,&interval,&expires)!=0){set_status(MSA_FAILED,NULL,"Não foi possível obter o código Microsoft");goto done;}
        pthread_mutex_lock(&g_lock);
        snprintf(g_status.verification_uri,sizeof(g_status.verification_uri),"%s",uri);
        snprintf(g_status.user_code,sizeof(g_status.user_code),"%s",user);
        g_status.expires_in=expires;g_status.state=MSA_WAITING;
        snprintf(g_status.message,sizeof(g_status.message),"Abra o endereço no celular/PC e informe o código.");
        pthread_mutex_unlock(&g_lock);
        uint64_t deadline=xcn_now_ms()+(uint64_t)expires*1000;
        int result=0;
        while(!cancelled()&&xcn_now_ms()<deadline){
            if(wait_seconds(interval)<0)break;
            result=poll_device(device,&access,&refresh,&interval);
            if(result==1)break;
            if(result==-2||result==-3)break;
            if(result<0){set_status(MSA_FAILED,NULL,"Falha na consulta de autorização");goto done;}
        }
        if(cancelled()){set_status(MSA_CANCELLED,NULL,"Login cancelado");goto done;}
        if(result!=1){set_status(MSA_FAILED,NULL,"Código expirado ou autorização recusada");goto done;}
        if(xc_store_save(MSA_REFRESH_FILE,refresh,strlen(refresh))!=0)
            xc_log("[auth] Não foi possível persistir o refresh token (sem detalhes sensíveis)");
    }
    if(cancelled())goto done;
    set_status(MSA_XBOX_USER,"Autorizando Xbox Live...",NULL);
    if(xbox_exchange(access,&xsts,&xsts_xbox,hash,sizeof(hash),xuid,sizeof(xuid))!=0){xc_log("[auth][diag] stage=xbox.exchange failed");set_status(MSA_FAILED,NULL,"A Microsoft autenticou, mas Xbox Live recusou a troca de token");goto done;}
    pthread_mutex_lock(&g_lock);
    msa_auth_secure_free(&g_xbl_token);
    g_xbl_uhs[0]=0;g_xbl_xuid[0]=0;
    if(xsts_xbox&&hash[0]&&xuid[0]) {
        g_xbl_token=strdup(xsts_xbox);
        snprintf(g_xbl_uhs,sizeof(g_xbl_uhs),"%s",hash);
        snprintf(g_xbl_xuid,sizeof(g_xbl_xuid),"%s",xuid);
    }
    pthread_mutex_unlock(&g_lock);
    char *gs_token=NULL;
    char region_host[128]={0};
    if(xbox_gssv_login(xsts,"xgpuweb",&gs_token,region_host,sizeof(region_host))==0){
        pthread_mutex_lock(&g_lock);
        msa_auth_secure_free(&g_gssv_token);
        msa_auth_secure_free(&g_gssv_xsts);
        msa_auth_secure_free(&g_cloud_refresh);
        g_gssv_token=gs_token;gs_token=NULL;
        g_gssv_xsts=xsts?strdup(xsts):NULL;
        g_cloud_refresh=refresh?strdup(refresh):NULL;
        snprintf(g_gssv_host,sizeof(g_gssv_host),"%s",region_host);
        pthread_mutex_unlock(&g_lock);
    } else {
        xc_log("[auth][diag] stage=gssv.login no_session_credentials");
        pthread_mutex_lock(&g_lock);
        msa_auth_secure_free(&g_gssv_token);
        msa_auth_secure_free(&g_gssv_xsts);
        msa_auth_secure_free(&g_cloud_refresh);
        g_gssv_host[0]=0;
        pthread_mutex_unlock(&g_lock);
    }
    msa_auth_secure_free(&gs_token);
    pthread_mutex_lock(&g_lock);
    g_status.state=MSA_AUTHENTICATED;
    snprintf(g_status.message,sizeof(g_status.message),"Conta Microsoft e Xbox Live autenticadas.");
    snprintf(g_status.user_hash,sizeof(g_status.user_hash),"%s",hash);
    g_status.verification_uri[0]=0;g_status.user_code[0]=0;
    pthread_mutex_unlock(&g_lock);
done:
    msa_auth_secure_free(&device);msa_auth_secure_free(&user);msa_auth_secure_free(&uri);msa_auth_secure_free(&access);
    msa_auth_secure_free(&refresh);msa_auth_secure_free(&new_refresh);msa_auth_secure_free(&xsts);msa_auth_secure_free(&xsts_xbox);
    return NULL;
}
int msa_auth_start(void) {
    pthread_mutex_lock(&g_lock);
    if(g_thread_valid){
        pthread_t previous=g_thread;g_thread_valid=0;
        pthread_mutex_unlock(&g_lock);pthread_join(previous,NULL);pthread_mutex_lock(&g_lock);
    }
    memset(&g_status,0,sizeof(g_status));g_status.state=MSA_REQUESTING;
    msa_auth_secure_free(&g_gssv_token);
    msa_auth_secure_free(&g_gssv_xsts);
    msa_auth_secure_free(&g_cloud_refresh);
    msa_auth_secure_free(&g_xbl_token);
    g_xbl_uhs[0]=0;g_xbl_xuid[0]=0;
    g_gssv_host[0]=0;
    atomic_store(&g_cancel,0);
    if(pthread_create(&g_thread,NULL,auth_worker,NULL)!=0){g_status.state=MSA_FAILED;snprintf(g_status.error,sizeof(g_status.error),"Não foi possível iniciar a thread");pthread_mutex_unlock(&g_lock);return -1;}
    g_thread_valid=1;pthread_mutex_unlock(&g_lock);return 0;
}
void msa_auth_cancel(void){atomic_store(&g_cancel,1);}
int msa_auth_copy_cloud_credentials(char **gssv_token,char **refresh_token,char *region_host,size_t host_capacity) {
    if(!gssv_token||!refresh_token||!region_host||host_capacity==0)return -1;
    *gssv_token=NULL;*refresh_token=NULL;region_host[0]=0;
    pthread_mutex_lock(&g_lock);
    if(g_gssv_token&&g_cloud_refresh&&g_gssv_host[0]){
        *gssv_token=strdup(g_gssv_token);
        *refresh_token=strdup(g_cloud_refresh);
        snprintf(region_host,host_capacity,"%s",g_gssv_host);
    }
    pthread_mutex_unlock(&g_lock);
    if(!*gssv_token||!*refresh_token||!region_host[0]){
        msa_auth_secure_free(gssv_token);msa_auth_secure_free(refresh_token);region_host[0]=0;return -1;
    }
    return 0;
}
int msa_auth_copy_gssv_xsts(char **xsts_token) {
    if(!xsts_token)return -1;
    *xsts_token=NULL;
    pthread_mutex_lock(&g_lock);
    if(g_gssv_xsts)*xsts_token=strdup(g_gssv_xsts);
    pthread_mutex_unlock(&g_lock);
    if(!*xsts_token)return -1;
    return 0;
}
int msa_auth_refresh_cloud_credentials(void) {
    char *refresh=NULL,*access=NULL,*rotated=NULL,*xsts=NULL,*xsts_xbox=NULL,*gs=NULL;
    char host[128]={0},hash[64]={0},xuid[32]={0};
    int invalid=0,rc=-1;
    pthread_mutex_lock(&g_lock);
    if(g_cloud_refresh) refresh=strdup(g_cloud_refresh);
    pthread_mutex_unlock(&g_lock);
    if(!refresh) { xc_log("[auth][refresh] no stored cloud refresh credential"); return -1; }

    if(refresh_access(refresh,&access,&rotated,&invalid)!=0) {
        xc_log("[auth][refresh] OAuth refresh failed invalid_grant=%d; saved credential preserved",invalid);
        goto done;
    }
    if(rotated && strcmp(rotated,refresh)!=0) {
        if(xc_store_save(MSA_REFRESH_FILE,rotated,strlen(rotated))!=0) {
            xc_log("[auth][refresh] rotated refresh credential could not be persisted; aborting safely");
            goto done;
        }
        msa_auth_secure_free(&refresh);
        refresh=strdup(rotated);
        if(!refresh) goto done;
    }
    if(xbox_exchange(access,&xsts,&xsts_xbox,hash,sizeof(hash),xuid,sizeof(xuid))!=0) {
        xc_log("[auth][refresh] Xbox user/XSTS exchange failed");
        goto done;
    }
    if(xbox_gssv_login(xsts,"xgpuweb",&gs,host,sizeof(host))!=0) {
        xc_log("[auth][refresh] GSSV login failed");
        goto done;
    }

    pthread_mutex_lock(&g_lock);
    msa_auth_secure_free(&g_gssv_token);
    msa_auth_secure_free(&g_cloud_refresh);
    g_gssv_token=gs; gs=NULL;
    msa_auth_secure_free(&g_gssv_xsts);
    g_gssv_xsts=xsts?strdup(xsts):NULL;
    g_cloud_refresh=strdup(refresh);
    snprintf(g_gssv_host,sizeof(g_gssv_host),"%s",host);
    if(xsts_xbox && hash[0] && xuid[0]) {
        msa_auth_secure_free(&g_xbl_token);
        g_xbl_token=strdup(xsts_xbox);
        snprintf(g_xbl_uhs,sizeof(g_xbl_uhs),"%s",hash);
        snprintf(g_xbl_xuid,sizeof(g_xbl_xuid),"%s",xuid);
    }
    pthread_mutex_unlock(&g_lock);
    rc=0;
    set_status(MSA_AUTHENTICATED,"Credenciais Xbox Cloud renovadas.",NULL);
    xc_log("[auth][refresh] cloud credentials renewed successfully");
done:
    msa_auth_secure_free(&refresh); msa_auth_secure_free(&access);
    msa_auth_secure_free(&rotated); msa_auth_secure_free(&xsts);
    msa_auth_secure_free(&xsts_xbox); msa_auth_secure_free(&gs);
    return rc;
}
int msa_auth_copy_xbox_credentials(char **xsts_token,char *user_hash,size_t hash_capacity,
                                   char *xuid,size_t xuid_capacity) {
    if(!xsts_token||!user_hash||hash_capacity==0||!xuid||xuid_capacity==0)return -1;
    *xsts_token=NULL;user_hash[0]=0;xuid[0]=0;
    pthread_mutex_lock(&g_lock);
    if(g_xbl_token&&g_xbl_uhs[0]&&g_xbl_xuid[0]) {
        *xsts_token=strdup(g_xbl_token);
        snprintf(user_hash,hash_capacity,"%s",g_xbl_uhs);
        snprintf(xuid,xuid_capacity,"%s",g_xbl_xuid);
    }
    pthread_mutex_unlock(&g_lock);
    if(!*xsts_token||!user_hash[0]||!xuid[0]) {
        msa_auth_secure_free(xsts_token);user_hash[0]=0;xuid[0]=0;return -1;
    }
    return 0;
}
void msa_auth_shutdown(void) {
    if(g_thread_valid){atomic_store(&g_cancel,1);pthread_join(g_thread,NULL);g_thread_valid=0;}
    pthread_mutex_lock(&g_lock);
    msa_auth_secure_free(&g_gssv_token);
    msa_auth_secure_free(&g_gssv_xsts);
    msa_auth_secure_free(&g_cloud_refresh);
    msa_auth_secure_free(&g_xbl_token);
    g_xbl_uhs[0]=0;g_xbl_xuid[0]=0;
    g_gssv_host[0]=0;
    pthread_mutex_unlock(&g_lock);
}
