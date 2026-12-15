#ifndef ORBITA_XBOX_SERVICES_H
#define ORBITA_XBOX_SERVICES_H
#include <stddef.h>
#include "cloud_entitlement.h"
#define XBS_FRIEND_LIMIT 8
#define XBS_ACHIEVEMENT_LIMIT 8
#define XBS_CLOUD_GAME_LIMIT 512
#define XBS_GAME_CLOUD    0x01u
#define XBS_GAME_OWNED    0x02u
#define XBS_GAME_GAMEPASS 0x04u
#define XBS_GAME_F2P      0x08u
typedef enum { XBS_IDLE=0, XBS_LOADING, XBS_READY, XBS_FAILED } xbs_state_t;
typedef struct { char gamertag[64],modern_gamertag[64],display_name[96],gamerscore[24],account_tier[32],bio[128],location[64],avatar_url[512]; char presence_state[24],current_game[96],rich_presence[128]; } xbs_profile_t;
typedef struct {
 char xuid[24],gamertag[64],display_name[96],gamerscore[24],avatar_url[384];
 char presence_state[24],current_game[96],rich_presence[128];
} xbs_friend_t;
typedef struct { char product[24],title_id[48],name[96]; unsigned flags; } xbs_cloud_game_t;
typedef struct { char name[96],description[128],progress_state[24],gamerscore[16]; } xbs_achievement_t;
typedef struct {
 xbs_state_t state; unsigned generation; int profile_ok,friends_ok,presence_ok,self_presence_ok,achievements_ok;
 int cloud_library_ok,cloud_game_count; char error[160];
 xbs_profile_t profile; int friends_count,friends_shown; xbs_friend_t friends[XBS_FRIEND_LIMIT];
 int achievements_unlocked,achievements_shown; xbs_achievement_t achievements[XBS_ACHIEVEMENT_LIMIT];
} xbs_status_t;
int xbox_services_refresh_async(void);
void xbox_services_get_status(xbs_status_t *out);
void xbox_services_shutdown(void);
int xbox_services_read_avatar(const char *key,unsigned char **data,size_t *size);
int xbox_services_cloud_game_count(void);
int xbox_services_cloud_game_get(int index,xbs_cloud_game_t *out);
int xbox_services_cloud_game_find(const char *product,xbs_cloud_game_t *out);
orbita_cloud_entitlement_t xbox_services_cloud_entitlement(const char *product,xbs_cloud_game_t *out);
#endif
