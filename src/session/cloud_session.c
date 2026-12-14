#define _POSIX_C_SOURCE 200809L
#include "cloud_session.h"
#include "msa_auth.h"
#include "cJSON.h"
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#define CLOUD_BODY_MAX (256u*1024u)
#define MSA_CLIENT_ID "1f907974-e22b-4810-a9de-d9647380c97e"
#define PASSPORT_SCOPE "service::http://Passport.NET/purpose::PURPOSE_XBOX_CLOUD_CONSOLE_TRANSFER_TOKEN"

typedef struct { char *data; size_t size, capacity; int failed; } cloud_response;
struct orbita_cloud_session {
    char *gs_token;
    char *refresh_token;
    char *passport;
    char host[128];
    char path[192];
    char title_id[48];
};

static void secret_free(char **p) {
    if(!p||!*p)return;
    volatile char *v=*p;size_t n=strlen(*p);while(n--)*v++=0;
    free(*p);*p=NULL;
}
static size_t write_response(char *ptr,size_t size,size_t nmemb,void *userdata) {
    cloud_response *r=userdata;
    if(size && nmemb>SIZE_MAX/size)return 0;
    size_t n=size*nmemb;
    if(n>CLOUD_BODY_MAX-r->size){r->failed=1;return 0;}
    if(r->size+n+1>r->capacity){
        size_t cap=r->capacity?r->capacity:4096;
        while(cap<r->size+n+1)cap*=2;
        char *p=realloc(r->data,cap);if(!p){r->failed=1;return 0;}
        r->data=p;r->capacity=cap;
    }
    memcpy(r->data+r->size,ptr,n);r->size+=n;r->data[r->size]=0;return n;
}
static int request(const char *url,const char *method,struct curl_slist *headers,
                   const char *body,char **response,long *status) {
    *response=NULL;*status=0;
    CURL *curl=curl_easy_init();if(!curl)return -1;
    cloud_response r={0};
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers);
    curl_easy_setopt(curl,CURLOPT_CUSTOMREQUEST,method);
    if(body){curl_easy_setopt(curl,CURLOPT_POSTFIELDS,body);curl_easy_setopt(curl,CURLOPT_POSTFIELDSIZE,(long)strlen(body));}
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,write_response);
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,&r);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,12L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,25L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl,CURLOPT_PROTOCOLS_STR,"https");
#endif
    CURLcode rc=curl_easy_perform(curl);
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,status);
    curl_easy_cleanup(curl);
    if(rc!=CURLE_OK||r.failed){free(r.data);return -1;}
    if(!r.data)r.data=strdup("");
    *response=r.data;return 0;
}
static char *form_encode(const char *s) {
    static const char hex[]="0123456789ABCDEF";
    size_t n=strlen(s);char *out=malloc(n*3+1);if(!out)return NULL;char *p=out;
    for(;*s;s++){unsigned char ch=(unsigned char)*s;
        if((ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_'||ch=='.'||ch=='~')*p++=(char)ch;
        else if(ch==' ')*p++='+';
        else {*p++='%';*p++=hex[ch>>4];*p++=hex[ch&15];}
    }*p=0;return out;
}
static const char *jstr(const cJSON *j,const char *key) {
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,key);
    return cJSON_IsString(v)?v->valuestring:NULL;
}
static int make_ms_cv(char *out,size_t cap) {
    static const char b64[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned char raw[16]={0};
    FILE *random=fopen("/dev/urandom","rb");
    size_t got=random?fread(raw,1,sizeof(raw),random):0;
    if(random)fclose(random);
    if(got!=sizeof(raw)) {
        struct timespec ts;clock_gettime(CLOCK_REALTIME,&ts);
        uint64_t seed=(uint64_t)ts.tv_sec^((uint64_t)ts.tv_nsec<<17)^(uint64_t)getpid();
        for(size_t i=0;i<sizeof(raw);i++){seed^=seed<<13;seed^=seed>>7;seed^=seed<<17;raw[i]=(unsigned char)seed;}
    }
    char encoded[25];size_t j=0;
    for(size_t i=0;i<sizeof(raw);i+=3) {
        uint32_t v=(uint32_t)raw[i]<<16;
        if(i+1<sizeof(raw))v|=(uint32_t)raw[i+1]<<8;
        if(i+2<sizeof(raw))v|=raw[i+2];
        encoded[j++]=b64[(v>>18)&63];encoded[j++]=b64[(v>>12)&63];
        encoded[j++]=(i+1<sizeof(raw))?b64[(v>>6)&63]:'=';
        encoded[j++]=(i+2<sizeof(raw))?b64[v&63]:'=';
    }
    encoded[j]=0;
    int n=snprintf(out,cap,"MS-CV: %s.0",encoded);
    return n>0&&(size_t)n<cap?0:-1;
}
static int is_2xx(long status){return status>=200&&status<300;}
static int gssv_request(orbita_cloud_session *s,const char *method,const char *path,
                        const char *body,char **response,long *status) {
    char url[512],auth[512];
    snprintf(url,sizeof(url),"https://%s%s",s->host,path);
    snprintf(auth,sizeof(auth),"Authorization: Bearer %s",s->gs_token);
    struct curl_slist *h=NULL;
    h=curl_slist_append(h,"Accept: application/json");
    h=curl_slist_append(h,"Content-Type: application/json");
    h=curl_slist_append(h,"Cache-Control: no-store, must-revalidate, no-cache");
    h=curl_slist_append(h,"X-Gssv-Client: XboxComBrowser");
    char ms_cv[64];
    if(make_ms_cv(ms_cv,sizeof(ms_cv))==0)h=curl_slist_append(h,ms_cv);
    h=curl_slist_append(h,"X-MS-Device-Info: {\"appInfo\":{\"env\":{\"clientAppId\":\"www.xbox.com\",\"clientAppType\":\"browser\",\"clientAppVersion\":\"26.1.97\",\"clientSdkVersion\":\"10.3.7\",\"httpEnvironment\":\"prod\",\"sdkInstallId\":\"\"}},\"dev\":{\"browser\":{\"browserName\":\"chrome\",\"browserVersion\":\"140.0.3485.54\"},\"displayInfo\":{\"dimensions\":{\"heightInPixels\":720,\"widthInPixels\":1280},\"pixelDensity\":{\"dpiX\":1,\"dpiY\":1}},\"hw\":{\"make\":\"Microsoft\",\"model\":\"unknown\",\"sdktype\":\"web\"},\"os\":{\"name\":\"android\",\"platform\":\"desktop\",\"ver\":\"22631.2715\"}}}");
    h=curl_slist_append(h,auth);
    int rc=request(url,method,h,body,response,status);
    curl_slist_free_all(h);return rc;
}
static int get_passport(orbita_cloud_session *s) {
    char *rt=form_encode(s->refresh_token),*scope=form_encode(PASSPORT_SCOPE);
    if(!rt||!scope){free(rt);free(scope);return -1;}
    size_t n=strlen(rt)+strlen(scope)+strlen(MSA_CLIENT_ID)+128;
    char *body=malloc(n);if(!body){free(rt);free(scope);return -1;}
    snprintf(body,n,"client_id=%s&scope=%s&grant_type=refresh_token&refresh_token=%s",MSA_CLIENT_ID,scope,rt);
    secret_free(&rt);free(scope);
    struct curl_slist *h=NULL;
    h=curl_slist_append(h,"Content-Type: application/x-www-form-urlencoded");
    h=curl_slist_append(h,"Accept: application/json");
    char *response=NULL;long status=0;
    int rc=request("https://login.live.com/oauth20_token.srf","POST",h,body,&response,&status);
    curl_slist_free_all(h);secret_free(&body);
    if(rc||!is_2xx(status)){free(response);return -1;}
    cJSON *j=cJSON_Parse(response);free(response);
    const char *token=jstr(j,"access_token");
    char *copy=token?strdup(token):NULL;cJSON_Delete(j);
    if(!copy)return -1;
    secret_free(&s->passport);s->passport=copy;return 0;
}
orbita_cloud_session *orbita_cloud_session_open(void) {
    orbita_cloud_session *s=calloc(1,sizeof(*s));if(!s)return NULL;
    if(msa_auth_copy_cloud_credentials(&s->gs_token,&s->refresh_token,s->host,sizeof(s->host))!=0) {
        orbita_cloud_session_close(s);return NULL;
    }
    return s;
}
int orbita_cloud_session_play(orbita_cloud_session *s,const char *title_id) {
    if(!s||!title_id||!title_id[0]||strlen(title_id)>=sizeof(s->title_id))return -1;
    cJSON *o=cJSON_CreateObject(),*settings=NULL;
    if(!o)return -1;
    cJSON_AddStringToObject(o,"clientSessionId","");
    cJSON_AddArrayToObject(o,"fallbackRegionNames");
    cJSON_AddStringToObject(o,"serverId","");
    settings=cJSON_AddObjectToObject(o,"settings");
    cJSON_AddBoolToObject(settings,"enableOptionalDataCollection",0);
    cJSON_AddBoolToObject(settings,"enableTextToSpeech",0);
    cJSON_AddNumberToObject(settings,"highContrast",0);
    cJSON_AddStringToObject(settings,"locale","pt-BR");
    cJSON_AddStringToObject(settings,"nanoVersion","V3;WebrtcTransport.dll");
    cJSON_AddStringToObject(settings,"osName","android");
    cJSON_AddStringToObject(settings,"sdkType","web");
    cJSON_AddNumberToObject(settings,"timezoneOffsetMinutes",180);
    cJSON_AddBoolToObject(settings,"useIceConnection",0);
    cJSON_AddStringToObject(o,"systemUpdateGroup","");
    cJSON_AddStringToObject(o,"titleId",title_id);
    char *body=cJSON_PrintUnformatted(o);cJSON_Delete(o);
    if(!body)return -1;
    char *response=NULL;long status=0;
    int rc=gssv_request(s,"POST","/v5/sessions/cloud/play",body,&response,&status);
    free(body);
    if(rc||!is_2xx(status)){
        const char *err_code=NULL,*err_message=NULL;
        cJSON *ej=response?cJSON_Parse(response):NULL;
        if(ej){
            err_code=jstr(ej,"code");
            if(!err_code)err_code=jstr(ej,"errorCode");
            err_message=jstr(ej,"message");
            if(!err_message)err_message=jstr(ej,"errorMessage");
            cJSON *details=cJSON_GetObjectItemCaseSensitive(ej,"errorDetails");
            if(!err_code)err_code=jstr(details,"code");
            if(!err_code)err_code=jstr(details,"errorCode");
            if(!err_message)err_message=jstr(details,"message");
            if(!err_message)err_message=jstr(details,"errorMessage");
        }
        fprintf(stderr,"[ORBITA][GSSV] cloud/play rejected transport=%d http=%ld title=%s code=%s message=%s\\n",
                rc,status,title_id,err_code?err_code:"(none)",err_message?err_message:"(none)");
        cJSON_Delete(ej);free(response);return -1;
    }
    cJSON *j=cJSON_Parse(response);free(response);
    const char *path=jstr(j,"sessionPath");
    if(path&&path[0])snprintf(s->path,sizeof(s->path),"%s%s",path[0]=='/'?"":"/",path);
    cJSON_Delete(j);
    if(!s->path[0])return -1;
    snprintf(s->title_id,sizeof(s->title_id),"%s",title_id);
    return 0;
}
int orbita_cloud_session_state(orbita_cloud_session *s,orbita_cloud_status *out) {
    if(!s||!out||!s->path[0])return -1;
    memset(out,0,sizeof(*out));out->queue_position=out->wait_seconds=-1;
    char path[224];snprintf(path,sizeof(path),"%s/state",s->path);
    char *response=NULL;long status=0;
    int rc=gssv_request(s,"GET",path,NULL,&response,&status);
    if(rc||!is_2xx(status)){free(response);return -1;}
    cJSON *j=cJSON_Parse(response);free(response);
    const char *state=jstr(j,"state");if(state)snprintf(out->raw,sizeof(out->raw),"%s",state);
    if(!state)out->state=ORBITA_CLOUD_UNKNOWN;
    else if(!strcmp(state,"New"))out->state=ORBITA_CLOUD_NEW;
    else if(!strcmp(state,"Provisioning"))out->state=ORBITA_CLOUD_PROVISIONING;
    else if(!strcmp(state,"WaitingForResources"))out->state=ORBITA_CLOUD_WAITING;
    else if(!strcmp(state,"ReadyToConnect"))out->state=ORBITA_CLOUD_READY;
    else if(!strcmp(state,"Provisioned"))out->state=ORBITA_CLOUD_PROVISIONED;
    else if(!strcmp(state,"Failed")||!strcmp(state,"Error"))out->state=ORBITA_CLOUD_FAILED;
    cJSON *ed=cJSON_GetObjectItemCaseSensitive(j,"errorDetails");
    const char *err=jstr(ed,"message");if(err)snprintf(out->error,sizeof(out->error),"%s",err);
    cJSON_Delete(j);return state?0:-1;
}
int orbita_cloud_session_connect(orbita_cloud_session *s) {
    if(!s||!s->path[0])return -1;
    if(!s->passport&&get_passport(s)!=0)return -1;
    cJSON *o=cJSON_CreateObject();if(!o)return -1;
    cJSON_AddStringToObject(o,"userToken",s->passport);
    char *body=cJSON_PrintUnformatted(o);cJSON_Delete(o);if(!body)return -1;
    char path[224];snprintf(path,sizeof(path),"%s/connect",s->path);
    char *response=NULL;long status=0;
    int rc=gssv_request(s,"POST",path,body,&response,&status);
    secret_free(&body);free(response);
    if(rc||!is_2xx(status)){secret_free(&s->passport);return -1;}
    return 0;
}
int orbita_cloud_session_send_offer(orbita_cloud_session *s,const char *sdp) {
    if(!s||!s->path[0]||!sdp)return -1;
    cJSON *o=cJSON_CreateObject(),*cfg=cJSON_AddObjectToObject(o,"configuration");
    const char *names[]={"chat","control","input","message","reliableinput","unreliableinput"};
    const int maxv[]={1,3,9,1,9,9},minv[]={1,1,1,1,9,9};
    for(int i=0;i<6;i++){cJSON *v=cJSON_AddObjectToObject(cfg,names[i]);cJSON_AddNumberToObject(v,"maxVersion",maxv[i]);cJSON_AddNumberToObject(v,"minVersion",minv[i]);}
    cJSON *cc=cJSON_AddObjectToObject(cfg,"chatConfiguration");
    cJSON_AddNumberToObject(cc,"bytesPerSample",2);
    cJSON_AddNumberToObject(cc,"expectedClipDurationMs",20);
    cJSON *fmt=cJSON_AddObjectToObject(cc,"format");
    cJSON_AddStringToObject(fmt,"codec","opus");cJSON_AddStringToObject(fmt,"container","webm");
    cJSON_AddNumberToObject(cc,"numChannels",1);cJSON_AddNumberToObject(cc,"sampleFrequencyHz",24000);
    cJSON_AddStringToObject(o,"messageType","offer");cJSON_AddStringToObject(o,"requestId","1");cJSON_AddStringToObject(o,"sdp",sdp);
    char *body=cJSON_PrintUnformatted(o);cJSON_Delete(o);if(!body)return -1;
    char path[224];snprintf(path,sizeof(path),"%s/sdp",s->path);
    char *response=NULL;long status=0;int rc=gssv_request(s,"POST",path,body,&response,&status);
    free(body);free(response);return rc==0&&is_2xx(status)?0:-1;
}
int orbita_cloud_session_poll_answer(orbita_cloud_session *s,char **answer) {
    if(!s||!answer||!s->path[0])return -1;*answer=NULL;
    char path[224];snprintf(path,sizeof(path),"%s/sdp",s->path);
    char *response=NULL;long status=0;int rc=gssv_request(s,"GET",path,NULL,&response,&status);
    if(rc){free(response);return -1;}
    if(status==204){free(response);return 1;}
    if(!is_2xx(status)){free(response);return -1;}
    cJSON *j=cJSON_Parse(response);const char *exchange=jstr(j,"exchangeResponse");
    cJSON *ex=exchange?cJSON_Parse(exchange):NULL;const char *sdp=jstr(ex,"sdp");
    *answer=sdp?strdup(sdp):NULL;cJSON_Delete(ex);cJSON_Delete(j);free(response);
    return *answer?0:-1;
}
int orbita_cloud_session_send_ice(orbita_cloud_session *s,const char *const *candidates,int count,const char *ufrag) {
    if(!s||!s->path[0]||count<0||count>16)return -1;
    cJSON *o=cJSON_CreateObject(),*list=cJSON_AddArrayToObject(o,"candidate");
    for(int i=0;i<=count;i++){
        cJSON *it=cJSON_CreateObject();
        cJSON_AddStringToObject(it,"candidate",i==count?"a=end-of-candidates":candidates[i]);
        cJSON_AddNumberToObject(it,"sdpMLineIndex",0);cJSON_AddStringToObject(it,"sdpMid","0");
        cJSON_AddStringToObject(it,"usernameFragment",ufrag?ufrag:"");
        char *item=cJSON_PrintUnformatted(it);cJSON_Delete(it);
        if(item){cJSON_AddItemToArray(list,cJSON_CreateString(item));free(item);}
    }
    cJSON_AddStringToObject(o,"messageType","iceCandidate");
    char *body=cJSON_PrintUnformatted(o);cJSON_Delete(o);if(!body)return -1;
    char path[224];snprintf(path,sizeof(path),"%s/ice",s->path);
    char *response=NULL;long status=0;int rc=gssv_request(s,"POST",path,body,&response,&status);
    free(body);free(response);return rc==0&&is_2xx(status)?0:-1;
}
static int teredo_decode(const char *addr,char *ipv4,size_t cap,int *port) {
    char g[8][8];int ng=0;const char *p=addr;
    for(;;){const char *colon=strchr(p,':');size_t n=colon?(size_t)(colon-p):strlen(p);
        if(ng>=8||n>=sizeof(g[0]))return 0;
        memcpy(g[ng],p,n);g[ng][n]=0;ng++;if(!colon)break;p=colon+1;
    }
    if(ng!=8||strcmp(g[0],"2001")!=0)return 0;
    char iphex[16];snprintf(iphex,sizeof(iphex),"%s%s",g[6],g[7]);
    if(strlen(iphex)!=8)return 0;
    unsigned pf=(unsigned)strtoul(g[5],NULL,16),b[4];
    for(int i=0;i<4;i++){char hex[3]={iphex[i*2],iphex[i*2+1],0};b[i]=(~(unsigned)strtoul(hex,NULL,16))&0xff;}
    *port=(int)((~pf)&0xffff);
    snprintf(ipv4,cap,"%u.%u.%u.%u",b[0],b[1],b[2],b[3]);return 1;
}
static int normalize_remote_candidate(const char *input,char out[][256],int cap,int *foundation) {
    if(!input||cap<=0)return 0;
    const char *src=!strncmp(input,"a=",2)?input+2:input;
    if(strstr(src,"end-of-candidates")||strncmp(src,"candidate:",10)!=0)return 0;
    char line[256];snprintf(line,sizeof(line),"%s",src);
    size_t n=strlen(line);while(n&&(line[n-1]==' '||line[n-1]=='\r'))line[--n]=0;
    char tmp[256],*parts[8];int np=0;snprintf(tmp,sizeof(tmp),"%s",line);
    for(char *t=tmp;*t&&np<8;){while(*t==' '||*t=='\t')*t++=0;if(!*t)break;parts[np++]=t;while(*t&&*t!=' '&&*t!='\t')t++;}
    if(np<6)return 0;
    if(!strchr(parts[4],':')){snprintf(out[0],256,"%s",line);return 1;}
    char ip[20];int port=0;if(!teredo_decode(parts[4],ip,sizeof(ip),&port))return 0;
    int count=0;int ports[2]={port,9002};
    for(int i=0;i<2&&count<cap;i++){
        snprintf(out[count],256,"candidate:%d 1 UDP 1 %s %d typ host",(*foundation)++,ip,ports[i]);count++;
    }
    return count;
}
int orbita_cloud_session_poll_ice(orbita_cloud_session *s,char candidates[][256],int capacity) {
    if(!s||!s->path[0]||!candidates||capacity<1)return -1;
    char path[224];snprintf(path,sizeof(path),"%s/ice",s->path);
    char *response=NULL;long status=0;int rc=gssv_request(s,"GET",path,NULL,&response,&status);
    if(rc){free(response);return -1;}if(status==204){free(response);return 0;}
    if(!is_2xx(status)){free(response);return -1;}
    cJSON *j=cJSON_Parse(response);free(response);
    const char *exchange=jstr(j,"exchangeResponse");cJSON *ex=exchange?cJSON_Parse(exchange):NULL;
    const cJSON *arr=cJSON_IsArray(ex)?ex:cJSON_GetObjectItemCaseSensitive(ex,"candidates");
    int count=0;
    for(int i=0;i<cJSON_GetArraySize(arr)&&count<capacity;i++){
        cJSON *item=cJSON_GetArrayItem(arr,i);const char *cand=NULL;cJSON *parsed=NULL;
        if(cJSON_IsString(item)){parsed=cJSON_Parse(item->valuestring);cand=jstr(parsed,"candidate");}
        else cand=jstr(item,"candidate");
        if(cand&&count<capacity){int foundation=20+count;count+=normalize_remote_candidate(cand,candidates+count,capacity-count,&foundation);}
        cJSON_Delete(parsed);
    }
    cJSON_Delete(ex);cJSON_Delete(j);return count;
}
int orbita_cloud_session_keepalive(orbita_cloud_session *s) {
    if(!s||!s->path[0])return -1;
    char path[224];snprintf(path,sizeof(path),"%s/keepalive",s->path);
    char *response=NULL;long status=0;int rc=gssv_request(s,"POST",path,"",&response,&status);
    free(response);return rc==0&&is_2xx(status)?0:-1;
}
void orbita_cloud_session_stop(orbita_cloud_session *s) {
    if(!s||!s->path[0])return;
    char *response=NULL;long status=0;
    (void)gssv_request(s,"DELETE",s->path,NULL,&response,&status);
    free(response);s->path[0]=0;
}
void orbita_cloud_session_close(orbita_cloud_session *s) {
    if(!s)return;
    orbita_cloud_session_stop(s);
    secret_free(&s->gs_token);secret_free(&s->refresh_token);secret_free(&s->passport);
    free(s);
}
