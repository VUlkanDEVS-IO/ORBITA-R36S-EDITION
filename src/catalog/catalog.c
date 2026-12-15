#define _POSIX_C_SOURCE 200809L
#include "catalog.h"
#include "xc_port.h"
#include "cJSON.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

#define OC_MAX 768
#define OC_SIGL_MAX 4000
#define OC_BODY_MAX (4u*1024u*1024u)
#define OC_CACHE "catalog/games.json"
#define OC_FAV "catalog/favorites.txt"
#define OC_RECENT "catalog/recent.txt"
#define OC_POPULAR "6a589fa0-d493-472b-8e20-3813699d7056"
#define OC_NEW "06323672-b8c8-43cc-b0de-32d5a9834749"
#define OC_ALL_CLOUD "29a81209-df6f-41fd-a528-2ae6b91f719c"
#define OC_ALL_CONSOLE "f6f1f99f-9b49-4ccd-b3bf-4d9767a77f5e"

typedef struct { char *p; size_t n,cap; } buf_t;
static oc_game_t g_games[OC_MAX];
static int g_n=0;
static pthread_mutex_t g_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid=0;
static atomic_int g_busy=0;
static char g_message[128]="CACHE LOCAL";
static atomic_int g_shutdown=0;
static atomic_uint g_catalog_generation=0;

static size_t write_cb(char *p,size_t s,size_t n,void *u){
 buf_t*b=u;if(s&&n>SIZE_MAX/s)return 0;size_t z=s*n;
 if(z>OC_BODY_MAX-b->n)return 0;
 if(b->n+z+1>b->cap){size_t c=b->cap?b->cap:8192;while(c<b->n+z+1)c*=2;char*q=realloc(b->p,c);if(!q)return 0;b->p=q;b->cap=c;}
 memcpy(b->p+b->n,p,z);b->n+=z;b->p[b->n]=0;return z;
}
static int get_url(const char *url,char **out,size_t *len){
 *out=NULL;if(len)*len=0;CURL*c=curl_easy_init();if(!c)return -1;buf_t b={0};
 curl_easy_setopt(c,CURLOPT_URL,url);curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
 curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,12L);curl_easy_setopt(c,CURLOPT_TIMEOUT,30L);
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
 curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
#if LIBCURL_VERSION_NUM >= 0x075500
 curl_easy_setopt(c,CURLOPT_PROTOCOLS_STR,"https");
#endif
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,write_cb);
 curl_easy_setopt(c,CURLOPT_WRITEDATA,&b);curl_easy_setopt(c,CURLOPT_USERAGENT,"ORBITA-R36S/0.5");
 CURLcode rc=curl_easy_perform(c);long status=0;curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);curl_easy_cleanup(c);
 if(rc!=CURLE_OK||status<200||status>=300||!b.p){free(b.p);return -1;}
 *out=b.p;if(len)*len=b.n;return 0;
}
static int valid_id(const char*s){size_t n=strlen(s);if(n<4||n>23)return 0;for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i]))return 0;return 1;}
static int find_game(const char*p){for(int i=0;i<g_n;i++)if(!strcasecmp(g_games[i].product,p))return i;return -1;}
static int id_in(char ids[][24],int count,const char *id){for(int i=0;i<count;i++)if(!strcasecmp(ids[i],id))return 1;return 0;}
static int append_id(char ids[][24],int *count,int cap,const char *id){if(!id||!valid_id(id)||id_in(ids,*count,id)||*count>=cap)return 0;snprintf(ids[(*count)++],24,"%s",id);return 1;}
static void set_message(const char*m){pthread_mutex_lock(&g_lock);snprintf(g_message,sizeof(g_message),"%s",m);pthread_mutex_unlock(&g_lock);}
static int parse_sigl(const char*json,char ids[][24],int cap){
 cJSON*j=cJSON_Parse(json);if(!j)return 0;int n=0;const cJSON*v;
 cJSON_ArrayForEach(v,j){cJSON*x=cJSON_GetObjectItemCaseSensitive(v,"id");if(!cJSON_IsString(x)||!valid_id(x->valuestring))continue;
 int dup=0;for(int k=0;k<n;k++)if(!strcasecmp(ids[k],x->valuestring)){dup=1;break;}
 if(!dup&&n<cap)snprintf(ids[n++],24,"%s",x->valuestring);}
 cJSON_Delete(j);return n;
}
static void save_cache(void){
 pthread_mutex_lock(&g_lock);
 cJSON*root=cJSON_CreateArray();if(!root){pthread_mutex_unlock(&g_lock);return;}
 for(int i=0;i<g_n;i++){cJSON*o=cJSON_CreateObject();if(!o)continue;
 cJSON_AddStringToObject(o,"product",g_games[i].product);cJSON_AddStringToObject(o,"name",g_games[i].name);
 cJSON_AddStringToObject(o,"description",g_games[i].description);
 cJSON_AddStringToObject(o,"cover",g_games[i].cover_url);cJSON_AddStringToObject(o,"hero",g_games[i].hero_url);
 for(int s=0;s<3;s++){char key[16];snprintf(key,sizeof(key),"screenshot%d",s);cJSON_AddStringToObject(o,key,g_games[i].screenshot_url[s]);}
 cJSON_AddBoolToObject(o,"new",g_games[i].is_new);cJSON_AddBoolToObject(o,"popular",g_games[i].is_popular);cJSON_AddBoolToObject(o,"cloud",g_games[i].is_cloud);cJSON_AddBoolToObject(o,"console",g_games[i].is_console);cJSON_AddItemToArray(root,o);}
 char*json=cJSON_PrintUnformatted(root);cJSON_Delete(root);
 if(json){xc_store_save(OC_CACHE,json,strlen(json));free(json);}
 pthread_mutex_unlock(&g_lock);
}
static void load_flags(void){
 pthread_mutex_lock(&g_lock);
 char b[8192];int n=xc_store_load(OC_FAV,b,sizeof(b)-1);
 if(n>0){b[n]=0;char*save=NULL;for(char*p=strtok_r(b,"\n",&save);p;p=strtok_r(NULL,"\n",&save)){int i=find_game(p);if(i>=0)g_games[i].favorite=1;}}
 n=xc_store_load(OC_RECENT,b,sizeof(b)-1);
 if(n>0){b[n]=0;char*save=NULL;int rank=0;for(char*p=strtok_r(b,"\n",&save);p;p=strtok_r(NULL,"\n",&save)){int i=find_game(p);if(i>=0){g_games[i].recent=1;g_games[i].recent_rank=rank++;}}}
 pthread_mutex_unlock(&g_lock);
}
static void save_flags(const char*file,int recent){
 char b[8192];size_t n=0;
 if(recent){
  for(int rank=0;rank<12;rank++)for(int i=0;i<g_n;i++)if(g_games[i].recent&&g_games[i].recent_rank==rank){
   int z=snprintf(b+n,sizeof(b)-n,"%s\n",g_games[i].product);if(z<0||(size_t)z>=sizeof(b)-n)break;n+=(size_t)z;
  }
 }else{
  for(int i=0;i<g_n;i++)if(g_games[i].favorite){int z=snprintf(b+n,sizeof(b)-n,"%s\n",g_games[i].product);if(z<0||(size_t)z>=sizeof(b)-n)break;n+=(size_t)z;}
 }
 xc_store_save(file,b,n);
}
static int load_cache(void){
 char*b=malloc(OC_BODY_MAX);if(!b)return -1;int n=xc_store_load(OC_CACHE,b,OC_BODY_MAX-1);if(n<=0){free(b);return -1;}b[n]=0;
 cJSON*j=cJSON_Parse(b);free(b);if(!j)return -1;
 pthread_mutex_lock(&g_lock);g_n=0;const cJSON*o;
 cJSON_ArrayForEach(o,j){const char*p=cJSON_GetObjectItemCaseSensitive(o,"product")&&cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o,"product"))?cJSON_GetObjectItemCaseSensitive(o,"product")->valuestring:NULL;
 const char*name=cJSON_GetObjectItemCaseSensitive(o,"name")&&cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o,"name"))?cJSON_GetObjectItemCaseSensitive(o,"name")->valuestring:NULL;
 const char*cover=cJSON_GetObjectItemCaseSensitive(o,"cover")&&cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o,"cover"))?cJSON_GetObjectItemCaseSensitive(o,"cover")->valuestring:NULL;
 const char*hero=cJSON_GetObjectItemCaseSensitive(o,"hero")&&cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o,"hero"))?cJSON_GetObjectItemCaseSensitive(o,"hero")->valuestring:NULL;
 const char*description=cJSON_GetObjectItemCaseSensitive(o,"description")&&cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o,"description"))?cJSON_GetObjectItemCaseSensitive(o,"description")->valuestring:NULL;
 const cJSON*isnew=cJSON_GetObjectItemCaseSensitive(o,"new"),*popular=cJSON_GetObjectItemCaseSensitive(o,"popular"),*cloud=cJSON_GetObjectItemCaseSensitive(o,"cloud"),*console=cJSON_GetObjectItemCaseSensitive(o,"console");
 if(!p||!name||!valid_id(p)||g_n>=OC_MAX)continue;oc_game_t*g=&g_games[g_n++];snprintf(g->product,sizeof(g->product),"%s",p);snprintf(g->name,sizeof(g->name),"%s",name);if(description)snprintf(g->description,sizeof(g->description),"%s",description);if(cover)snprintf(g->cover_url,sizeof(g->cover_url),"%s",cover);if(hero)snprintf(g->hero_url,sizeof(g->hero_url),"%s",hero);
 for(int s=0;s<3;s++){char key[16];snprintf(key,sizeof(key),"screenshot%d",s);const cJSON*shot=cJSON_GetObjectItemCaseSensitive(o,key);if(cJSON_IsString(shot))snprintf(g->screenshot_url[s],sizeof(g->screenshot_url[s]),"%s",shot->valuestring);}
 g->is_new=cJSON_IsTrue(isnew);g->is_popular=cJSON_IsTrue(popular);g->is_cloud=cJSON_IsTrue(cloud)||!cloud;g->is_console=cJSON_IsTrue(console);}
 pthread_mutex_unlock(&g_lock);cJSON_Delete(j);load_flags();return g_n;
}
static int fetch_sigl(const char*id,char ids[][24],int cap){
 char url[512],*body=NULL;snprintf(url,sizeof(url),"https://catalog.gamepass.com/sigls/v3?id=%s&market=BR&language=pt-BR&subscriptionContext=none&platformContext=Cloud%%3AXGPUWEB",id);
 if(get_url(url,&body,NULL))return 0;int n=parse_sigl(body,ids,cap);free(body);return n;
}
static int fetch_sigl_v2(const char*id,char ids[][24],int cap){
 char url[512],*body=NULL;snprintf(url,sizeof(url),"https://catalog.gamepass.com/sigls/v2?id=%s&market=BR&language=pt-BR",id);
 if(get_url(url,&body,NULL))return 0;int n=parse_sigl(body,ids,cap);free(body);return n;
}
static int hydrate(char ids[][24],int n,
                   char pop[][24],int np,
                   char fresh[][24],int nn,
                   char cloud[][24],int ncloud,
                   char console[][24],int nconsole){
 for(int off=0;off<n;off+=20){
  char path[1024],*body=NULL;size_t used=0;used+=(size_t)snprintf(path+used,sizeof(path)-used,"https://displaycatalog.mp.microsoft.com/v7.0/products?bigIds=");
  int end=off+20<n?off+20:n;for(int i=off;i<end;i++)used+=(size_t)snprintf(path+used,sizeof(path)-used,"%s%s",i==off?"":",",ids[i]);
  snprintf(path+used,sizeof(path)-used,"&market=BR&languages=pt-BR&fieldsTemplate=Browse");
  if(get_url(path,&body,NULL))continue;cJSON*j=cJSON_Parse(body);free(body);if(!j)continue;
  const cJSON*products=cJSON_GetObjectItemCaseSensitive(j,"Products"),*p;
  pthread_mutex_lock(&g_lock);
  cJSON_ArrayForEach(p,products){
   const cJSON*pid=cJSON_GetObjectItemCaseSensitive(p,"ProductId");if(!cJSON_IsString(pid)||!valid_id(pid->valuestring))continue;
   const cJSON*lp=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(p,"LocalizedProperties"),0);
   const cJSON*title=lp?cJSON_GetObjectItemCaseSensitive(lp,"ProductTitle"):NULL;
   if(!cJSON_IsString(title)||!title->valuestring[0])continue;
   int idx=find_game(pid->valuestring);if(idx<0){if(g_n>=OC_MAX)continue;idx=g_n++;memset(&g_games[idx],0,sizeof(g_games[idx]));snprintf(g_games[idx].product,sizeof(g_games[idx].product),"%s",pid->valuestring);}
   snprintf(g_games[idx].name,sizeof(g_games[idx].name),"%s",title->valuestring);
   const cJSON*short_desc=lp?cJSON_GetObjectItemCaseSensitive(lp,"ShortDescription"):NULL;
   if(cJSON_IsString(short_desc)&&short_desc->valuestring[0])
    snprintf(g_games[idx].description,sizeof(g_games[idx].description),"%s",short_desc->valuestring);
   const cJSON*images=lp?cJSON_GetObjectItemCaseSensitive(lp,"Images"):NULL,*im;int best=99,hero_best=99;const char*uri=NULL,*hero_uri=NULL;int screenshot_count=0;
   cJSON_ArrayForEach(im,images){const cJSON*purpose=cJSON_GetObjectItemCaseSensitive(im,"ImagePurpose"),*u=cJSON_GetObjectItemCaseSensitive(im,"Uri");
    if(!cJSON_IsString(purpose)||!cJSON_IsString(u)||!strstr(u->valuestring,"store-images.s-microsoft.com"))continue;
    int rank=!strcmp(purpose->valuestring,"Poster")?0:!strcmp(purpose->valuestring,"BoxArt")?1:!strcmp(purpose->valuestring,"BrandedKeyArt")?2:99;
    int hrank=!strcmp(purpose->valuestring,"SuperHeroArt")?0:!strcmp(purpose->valuestring,"TitledHeroArt")?1:99;
    if(!strcmp(purpose->valuestring,"Screenshot")&&screenshot_count<3){
     const char *shot=u->valuestring;
     if(shot[0]=='/')snprintf(g_games[idx].screenshot_url[screenshot_count],sizeof(g_games[idx].screenshot_url[screenshot_count]),"https:%s",shot);
     else snprintf(g_games[idx].screenshot_url[screenshot_count],sizeof(g_games[idx].screenshot_url[screenshot_count]),"%s",shot);
     screenshot_count++;
    }
    if(rank<best){best=rank;uri=u->valuestring;}if(hrank<hero_best){hero_best=hrank;hero_uri=u->valuestring;}}
   if(uri){if(uri[0]=='/')snprintf(g_games[idx].cover_url,sizeof(g_games[idx].cover_url),"https:%s",uri);else snprintf(g_games[idx].cover_url,sizeof(g_games[idx].cover_url),"%s",uri);}
   if(hero_uri){if(hero_uri[0]=='/')snprintf(g_games[idx].hero_url,sizeof(g_games[idx].hero_url),"https:%s",hero_uri);else snprintf(g_games[idx].hero_url,sizeof(g_games[idx].hero_url),"%s",hero_uri);}
  }
  /* Classify this batch and publish it immediately. The UI can render these
     titles while the remaining Microsoft catalogue pages are still loading. */
  for(int i=off;i<end;i++){
   int idx=find_game(ids[i]);
   if(idx<0)continue;
   g_games[idx].is_new=id_in(fresh,nn,g_games[idx].product);
   g_games[idx].is_popular=id_in(pop,np,g_games[idx].product);
   if(ncloud>0)g_games[idx].is_cloud=id_in(cloud,ncloud,g_games[idx].product);
   else if(np>0||nn>0)
    g_games[idx].is_cloud=id_in(pop,np,g_games[idx].product)||
                          id_in(fresh,nn,g_games[idx].product);
   g_games[idx].is_console=id_in(console,nconsole,g_games[idx].product);
  }
  pthread_mutex_unlock(&g_lock);
  cJSON_Delete(j);
  atomic_fetch_add_explicit(&g_catalog_generation,1u,memory_order_release);
 }
 return g_n;
}
static void download_covers(void){
 for(int i=0;i<g_n&&!atomic_load(&g_shutdown);i++){
  oc_game_t game;pthread_mutex_lock(&g_lock);if(i>=g_n){pthread_mutex_unlock(&g_lock);break;}game=g_games[i];pthread_mutex_unlock(&g_lock);
  if(i<180&&game.cover_url[0]){
   char file[72];snprintf(file,sizeof(file),"catalog/covers-hq/%s.jpg",game.product);unsigned char test[1];
   if(xc_store_load(file,test,sizeof(test))<0){
    char url[700];snprintf(url,sizeof(url),"%s?w=256&h=384&q=88&mode=crop&format=jpg",game.cover_url);
    char*body=NULL;size_t n=0;if(get_url(url,&body,&n)==0){xc_store_save(file,body,n);free(body);}
   }
  }
  if(i<12&&game.hero_url[0]){char file[64];snprintf(file,sizeof(file),"catalog/heroes/%s.jpg",game.product);unsigned char test[1];if(xc_store_load(file,test,sizeof(test))<0){char url[700];snprintf(url,sizeof(url),"%s?w=1280&h=720&q=82&mode=crop&format=jpg",game.hero_url);char*body=NULL;size_t n=0;if(get_url(url,&body,&n)==0){xc_store_save(file,body,n);free(body);}}}
  if(i<12){
   for(int s=0;s<3;s++)if(game.screenshot_url[s][0]){
    char file[80];snprintf(file,sizeof(file),"catalog/screenshots/%s-%d.jpg",game.product,s);
    unsigned char test[1];if(xc_store_load(file,test,sizeof(test))<0){
     char url[700];snprintf(url,sizeof(url),"%s?w=960&h=540&q=84&mode=crop&format=jpg",game.screenshot_url[s]);
     char*body=NULL;size_t n=0;if(get_url(url,&body,&n)==0){xc_store_save(file,body,n);free(body);}
    }
   }
  }
 }
}
static void*worker(void*unused){
 (void)unused;curl_global_init(CURL_GLOBAL_DEFAULT);set_message("SINCRONIZANDO CATALOGOS CLOUD E CONSOLE...");
 char pop[OC_SIGL_MAX][24],fresh[256][24],cloud[OC_SIGL_MAX][24],console[OC_SIGL_MAX][24];
 int np=fetch_sigl(OC_POPULAR,pop,OC_SIGL_MAX),nn=fetch_sigl(OC_NEW,fresh,256);
 int ncloud=fetch_sigl_v2(OC_ALL_CLOUD,cloud,OC_SIGL_MAX);
 int nconsole=fetch_sigl_v2(OC_ALL_CONSOLE,console,OC_SIGL_MAX);
 char ids[OC_MAX][24];int n=0;
 for(int i=0;i<nn&&i<30;i++)append_id(ids,&n,OC_MAX,fresh[i]);
 /* Put the popular list ahead of the long Cloud catalogue so Store tiles
    become useful after the first few metadata batches. */
 for(int i=0;i<np;i++)append_id(ids,&n,OC_MAX,pop[i]);
 for(int i=0;i<ncloud;i++)append_id(ids,&n,OC_MAX,cloud[i]);
 for(int i=0;i<nconsole;i++)append_id(ids,&n,OC_MAX,console[i]);
 if(n){
  oc_game_t old[OC_MAX];int old_n;
  pthread_mutex_lock(&g_lock);old_n=g_n;memcpy(old,g_games,(size_t)old_n*sizeof(oc_game_t));g_n=0;pthread_mutex_unlock(&g_lock);
  int hydrated=hydrate(ids,n,pop,np,fresh,nn,cloud,ncloud,console,nconsole);
  pthread_mutex_lock(&g_lock);
  if(hydrated==0){g_n=old_n;memcpy(g_games,old,(size_t)old_n*sizeof(oc_game_t));}
  else {
   for(int k=0;k<old_n&&g_n<OC_MAX;k++){int found=0;for(int i=0;i<g_n;i++)if(!strcasecmp(g_games[i].product,old[k].product)){found=1;break;}if(!found)g_games[g_n++]=old[k];}
  }
  if(hydrated>0){
   for(int i=0;i<g_n;i++){
    g_games[i].is_new=id_in(fresh,nn,g_games[i].product);
    g_games[i].is_popular=id_in(pop,np,g_games[i].product);
    if(ncloud>0)g_games[i].is_cloud=id_in(cloud,ncloud,g_games[i].product);
    else if(np>0||nn>0)g_games[i].is_cloud=id_in(pop,np,g_games[i].product)||id_in(fresh,nn,g_games[i].product);
    g_games[i].is_console=id_in(console,nconsole,g_games[i].product);
   }
  }
  pthread_mutex_unlock(&g_lock);
  if(hydrated>0){
   load_flags();
   save_cache();
   /* Let the UI publish game rows before sequential artwork downloads finish. */
   atomic_fetch_add_explicit(&g_catalog_generation,1u,memory_order_release);
   set_message("CATALOGO CLOUD E CONSOLE ATUALIZADO");
   download_covers();
   atomic_fetch_add_explicit(&g_catalog_generation,1u,memory_order_release);
  }
  else set_message("FALHA NOS DETALHES - CACHE MANTIDO");
 }else set_message("SEM REDE - USANDO CACHE");
 curl_global_cleanup();atomic_store(&g_busy,0);return NULL;
}
int oc_init(void){curl_global_init(CURL_GLOBAL_DEFAULT);int n=load_cache();curl_global_cleanup();if(n>0)set_message("CACHE OFFLINE DISPONIVEL");return n>0?n:0;}
unsigned oc_catalog_generation(void){return atomic_load_explicit(&g_catalog_generation,memory_order_acquire);}
int oc_refresh_async(void){int expected=0;if(!atomic_compare_exchange_strong(&g_busy,&expected,1))return -1;g_shutdown=0;
 if(g_thread_valid){pthread_join(g_thread,NULL);g_thread_valid=0;}
 if(pthread_create(&g_thread,NULL,worker,NULL)!=0){atomic_store(&g_busy,0);return -1;}g_thread_valid=1;return 0;}
void oc_poll(void){}
int oc_busy(void){return atomic_load(&g_busy);}
int oc_count(void){pthread_mutex_lock(&g_lock);int n=g_n;pthread_mutex_unlock(&g_lock);return n;}
int oc_get(int i,oc_game_t*out){if(!out)return 0;pthread_mutex_lock(&g_lock);int ok=i>=0&&i<g_n;if(ok)*out=g_games[i];pthread_mutex_unlock(&g_lock);return ok;}
int oc_count_new(void){pthread_mutex_lock(&g_lock);int n=0;for(int i=0;i<g_n;i++)n+=g_games[i].is_new;pthread_mutex_unlock(&g_lock);return n;}
int oc_get_new(int i,oc_game_t*out){if(!out||i<0)return 0;pthread_mutex_lock(&g_lock);int n=0,ok=0;for(int k=0;k<g_n;k++)if(g_games[k].is_new){if(n++==i){*out=g_games[k];ok=1;break;}}pthread_mutex_unlock(&g_lock);return ok;}
int oc_count_popular(void){pthread_mutex_lock(&g_lock);int n=0;for(int i=0;i<g_n;i++)n+=g_games[i].is_popular;pthread_mutex_unlock(&g_lock);return n;}
int oc_get_popular(int i,oc_game_t*out){if(!out||i<0)return 0;pthread_mutex_lock(&g_lock);int n=0,ok=0;for(int k=0;k<g_n;k++)if(g_games[k].is_popular){if(n++==i){*out=g_games[k];ok=1;break;}}pthread_mutex_unlock(&g_lock);return ok;}
static int name_matches(const char*name,const char*q){
 if(!q||!*q)return 1;size_t n=strlen(q);if(n>127)return 0;
 for(const char*p=name;*p;p++)if(strncasecmp(p,q,n)==0)return 1;return 0;
}
int oc_search_count(const char*q){pthread_mutex_lock(&g_lock);int n=0;for(int i=0;i<g_n;i++)if(name_matches(g_games[i].name,q))n++;pthread_mutex_unlock(&g_lock);return n;}
int oc_search_get(const char*q,int index,oc_game_t*out){if(!out||index<0)return 0;pthread_mutex_lock(&g_lock);int n=0,ok=0;for(int i=0;i<g_n;i++)if(name_matches(g_games[i].name,q)){if(n++==index){*out=g_games[i];ok=1;break;}}pthread_mutex_unlock(&g_lock);return ok;}
int oc_count_favorites(void){pthread_mutex_lock(&g_lock);int n=0;for(int i=0;i<g_n;i++)n+=g_games[i].favorite;pthread_mutex_unlock(&g_lock);return n;}
int oc_get_favorite(int i,oc_game_t*out){if(!out)return 0;pthread_mutex_lock(&g_lock);int n=0,ok=0;for(int k=0;k<g_n;k++)if(g_games[k].favorite){if(n++==i){*out=g_games[k];ok=1;break;}}pthread_mutex_unlock(&g_lock);return ok;}
int oc_count_recent(void){pthread_mutex_lock(&g_lock);int n=0;for(int i=0;i<g_n;i++)n+=g_games[i].recent;pthread_mutex_unlock(&g_lock);return n;}
int oc_get_recent(int rank,oc_game_t*out){if(!out||rank<0||rank>=12)return 0;pthread_mutex_lock(&g_lock);int ok=0;for(int k=0;k<g_n;k++)if(g_games[k].recent&&g_games[k].recent_rank==rank){*out=g_games[k];ok=1;break;}pthread_mutex_unlock(&g_lock);return ok;}
int oc_toggle_favorite(const char*p){pthread_mutex_lock(&g_lock);int i=find_game(p);if(i<0){pthread_mutex_unlock(&g_lock);return -1;}g_games[i].favorite=!g_games[i].favorite;save_flags(OC_FAV,0);pthread_mutex_unlock(&g_lock);return g_games[i].favorite;}
int oc_touch_recent(const char*p){pthread_mutex_lock(&g_lock);int i=find_game(p);if(i<0){pthread_mutex_unlock(&g_lock);return -1;}for(int k=0;k<g_n;k++)if(g_games[k].recent)g_games[k].recent_rank++;g_games[i].recent=1;g_games[i].recent_rank=0;for(int k=0;k<g_n;k++)if(g_games[k].recent&&g_games[k].recent_rank>=12){g_games[k].recent=0;g_games[k].recent_rank=0;}save_flags(OC_RECENT,1);pthread_mutex_unlock(&g_lock);return 0;}
int oc_cover_read(const char*p,unsigned char**data,size_t*size){
 if(!p||!data||!size)return -1;
 /* Prefer compact 256x384 covers; retain UHQ only as a legacy fallback. */
 const char *dirs[]={"catalog/covers-hq","catalog/covers-uhq"};
 size_t cap=2u*1024u*1024u;unsigned char*b=malloc(cap);if(!b)return -1;
 int n=-1;char path[80];
 for(int i=0;i<2&&n<=0;i++){snprintf(path,sizeof(path),"%s/%s.jpg",dirs[i],p);n=xc_store_load(path,b,cap);}
 if(n<=0){free(b);return -1;}*data=b;*size=(size_t)n;return 0;
}
int oc_hero_read(const char*p,unsigned char**data,size_t*size){if(!p||!data||!size)return -1;char path[64];snprintf(path,sizeof(path),"catalog/heroes/%s.jpg",p);size_t cap=2u*1024u*1024u;unsigned char*b=malloc(cap);if(!b)return -1;int n=xc_store_load(path,b,cap);if(n<=0){free(b);return -1;}*data=b;*size=(size_t)n;return 0;}
int oc_screenshot_read(const char*p,int index,unsigned char**data,size_t*size){
 if(!p||!data||!size||index<0||index>=3)return -1;
 char path[80];snprintf(path,sizeof(path),"catalog/screenshots/%s-%d.jpg",p,index);
 size_t cap=2u*1024u*1024u;unsigned char*b=malloc(cap);if(!b)return -1;
 int n=xc_store_load(path,b,cap);if(n<=0){free(b);return -1;}
 *data=b;*size=(size_t)n;return 0;
}
const char*oc_message(void){static _Thread_local char copy[128];pthread_mutex_lock(&g_lock);snprintf(copy,sizeof(copy),"%s",g_message);pthread_mutex_unlock(&g_lock);return copy;}
void oc_shutdown(void){atomic_store(&g_shutdown,1);if(g_thread_valid){pthread_join(g_thread,NULL);g_thread_valid=0;}}
