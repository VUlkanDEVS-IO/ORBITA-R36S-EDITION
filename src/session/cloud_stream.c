#define _POSIX_C_SOURCE 200809L
#include "cloud_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct orbita_cloud_stream {
    orbita_cloud_session *session;
    orbita_webrtc_runtime *rtc;
    orbita_audio_output *audio;
    orbita_webrtc_callbacks app_callbacks;
    orbita_stream_status status;
    uint64_t next_state_poll_ms;
    uint64_t next_ice_poll_ms;
    uint64_t next_keepalive_ms;
    char *answer;
    int local_ice_sent;
    int answer_applied;
    int remote_candidate_count;
    uint64_t answer_received_ms;
};
static uint64_t now_ms(void) {
    struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000u+(uint64_t)ts.tv_nsec/1000000u;
}
static void set_message(orbita_cloud_stream *s,orbita_stream_phase phase,const char *msg) {
    s->status.phase=phase;snprintf(s->status.message,sizeof(s->status.message),"%s",msg?msg:"");
}
static void stream_video(void *user,const uint8_t *au,size_t n,const xcw_au_info_t *info) {
    orbita_cloud_stream *s=user;
    if(s->app_callbacks.on_video_au)s->app_callbacks.on_video_au(s->app_callbacks.user,au,n,info);
}
static void stream_state(void *user,xcw_state_t state) {
    orbita_cloud_stream *s=user;s->status.webrtc=state;
    if(s->app_callbacks.on_state)s->app_callbacks.on_state(s->app_callbacks.user,state);
    if(state==XCW_FAILED||state==XCW_CLOSED) set_message(s,ORBITA_STREAM_FAILED,"WebRTC transport failed");
    else if(state==XCW_STREAMING) set_message(s,ORBITA_STREAMING,"Cloud stream active");
    else if(state>=XCW_CHECKING) set_message(s,ORBITA_STREAM_CONNECTING,xcw_state_name(state));
}
static void stream_log(void *user,const char *line) {
    orbita_cloud_stream *s=user;
    if(s->app_callbacks.on_log)s->app_callbacks.on_log(s->app_callbacks.user,line);
}
orbita_cloud_stream *orbita_cloud_stream_create(orbita_audio_output *audio,const orbita_webrtc_callbacks *callbacks) {
    orbita_cloud_stream *s=calloc(1,sizeof(*s));if(!s)return NULL;
    s->audio=audio;if(callbacks)s->app_callbacks=*callbacks;
    s->status.phase=ORBITA_STREAM_IDLE;s->status.webrtc=XCW_NEW;
    return s;
}
int orbita_cloud_stream_start(orbita_cloud_stream *s,const char *title_id) {
    if(!s||!title_id||s->status.phase==ORBITA_STREAM_STARTING||s->status.phase==ORBITA_STREAM_QUEUE||
       s->status.phase==ORBITA_STREAM_SIGNALING||s->status.phase==ORBITA_STREAM_CONNECTING||
       s->status.phase==ORBITA_STREAMING)return -1;
    if(s->session||s->rtc)orbita_cloud_stream_stop(s);
    s->next_keepalive_ms=0;s->next_ice_poll_ms=0;s->remote_candidate_count=0;
    s->session=orbita_cloud_session_open();
    if(!s->session){set_message(s,ORBITA_STREAM_FAILED,"No signed-in xCloud account credentials");return -1;}
    if(orbita_cloud_session_play(s->session,title_id)!=0){
        orbita_cloud_session_close(s->session);s->session=NULL;
        set_message(s,ORBITA_STREAM_FAILED,"xCloud rejected session start");return -1;
    }
    set_message(s,ORBITA_STREAM_STARTING,"Starting cloud session...");
    s->next_state_poll_ms=now_ms();
    s->local_ice_sent=0;s->answer_applied=0;s->remote_candidate_count=0;s->answer_received_ms=0;
    free(s->answer);s->answer=NULL;
    return 0;
}
void orbita_cloud_stream_step(orbita_cloud_stream *s) {
    if(!s||!s->session||s->status.phase==ORBITA_STREAM_FAILED||s->status.phase==ORBITA_STREAM_STOPPED)return;
    uint64_t now=now_ms();
    if(s->status.phase==ORBITA_STREAM_STARTING||s->status.phase==ORBITA_STREAM_QUEUE){
        if(now<s->next_state_poll_ms)return;
        int rc=orbita_cloud_session_state(s->session,&s->status.cloud);
        s->next_state_poll_ms=now+1000;
        if(rc!=0){set_message(s,ORBITA_STREAM_FAILED,"Could not read xCloud session state");return;}
        if(s->status.cloud.state==ORBITA_CLOUD_FAILED){
            set_message(s,ORBITA_STREAM_FAILED,s->status.cloud.error[0]?s->status.cloud.error:"xCloud session failed");return;
        }
        if(s->status.cloud.state==ORBITA_CLOUD_WAITING){
            set_message(s,ORBITA_STREAM_QUEUE,"Waiting in Xbox Cloud Gaming queue...");return;
        }
        if(s->status.cloud.state==ORBITA_CLOUD_READY||s->status.cloud.state==ORBITA_CLOUD_PROVISIONED){
            if(orbita_cloud_session_connect(s->session)!=0){set_message(s,ORBITA_STREAM_FAILED,"xCloud connect authorization failed");return;}
            orbita_webrtc_callbacks cb={stream_video,stream_state,stream_log,s};
            s->rtc=orbita_webrtc_open(s->audio,&cb,2500);
            if(!s->rtc){set_message(s,ORBITA_STREAM_FAILED,"Could not initialize ARM64 WebRTC receiver");return;}
            const char *offer=orbita_webrtc_create_offer(s->rtc);
            if(!offer||orbita_cloud_session_send_offer(s->session,offer)!=0){
                set_message(s,ORBITA_STREAM_FAILED,"SDP offer exchange failed");return;
            }
            int n=orbita_webrtc_local_candidate_count(s->rtc);
            const char *items[16];if(n>16)n=16;
            for(int i=0;i<n;i++)items[i]=orbita_webrtc_local_candidate(s->rtc,i);
            if(orbita_cloud_session_send_ice(s->session,items,n,orbita_webrtc_local_ufrag(s->rtc))!=0){
                set_message(s,ORBITA_STREAM_FAILED,"Local ICE candidate exchange failed");return;
            }
            s->local_ice_sent=1;s->next_ice_poll_ms=now;
            set_message(s,ORBITA_STREAM_SIGNALING,"Negotiating WebRTC with Xbox Cloud...");
        }
        return;
    }
    if(s->status.phase==ORBITA_STREAM_SIGNALING||s->status.phase==ORBITA_STREAM_CONNECTING||s->status.phase==ORBITA_STREAMING){
        if(now>=s->next_ice_poll_ms){
            char candidates[16][256];int n=orbita_cloud_session_poll_ice(s->session,candidates,16);
            if(n<0){set_message(s,ORBITA_STREAM_FAILED,"Remote ICE exchange failed");return;}
            for(int i=0;i<n;i++)if(orbita_webrtc_add_remote_candidate(s->rtc,candidates[i])!=0){
                set_message(s,ORBITA_STREAM_FAILED,"Invalid remote ICE candidate");return;
            }
            s->remote_candidate_count+=n;
            s->next_ice_poll_ms=now+200;
        }
        if(!s->answer_applied){
            char *answer=NULL;int rc=orbita_cloud_session_poll_answer(s->session,&answer);
            if(rc==0){
                s->answer=answer;
                s->answer_received_ms=now;
            } else if(rc<0){set_message(s,ORBITA_STREAM_FAILED,"Could not retrieve xCloud SDP answer");return;}
        }
        /* xCloud's signaling bridge expects remote ICE candidates before SRD.
           Wait for the first candidate, with the upstream 8-second fallback. */
        if(!s->answer_applied && s->answer &&
           (s->remote_candidate_count>0 || now-s->answer_received_ms>=8000)){
            if(orbita_webrtc_set_answer(s->rtc,s->answer)!=0){
                set_message(s,ORBITA_STREAM_FAILED,"WebRTC rejected xCloud SDP answer");return;
            }
            free(s->answer);s->answer=NULL;s->answer_applied=1;
            set_message(s,ORBITA_STREAM_CONNECTING,"Waiting for ICE and DTLS...");
        }
        orbita_webrtc_poll(s->rtc);
        if(now>=s->next_keepalive_ms){
            if(orbita_cloud_session_keepalive(s->session)!=0){
                set_message(s,ORBITA_STREAM_FAILED,"xCloud keepalive failed");return;
            }
            s->next_keepalive_ms=now+5000;
        }
    }
}
void orbita_cloud_stream_set_gamepad(orbita_cloud_stream *s,const xcp_gamepad_t *pad) {
    if(s&&s->rtc&&pad)orbita_webrtc_set_gamepad(s->rtc,pad);
}
void orbita_cloud_stream_get_status(orbita_cloud_stream *s,orbita_stream_status *out) {
    if(s&&out)*out=s->status;
}
void orbita_cloud_stream_stop(orbita_cloud_stream *s) {
    if(!s)return;
    if(s->rtc){orbita_webrtc_close(s->rtc);s->rtc=NULL;}
    if(s->session){orbita_cloud_session_stop(s->session);orbita_cloud_session_close(s->session);s->session=NULL;}
    free(s->answer);s->answer=NULL;
    set_message(s,ORBITA_STREAM_STOPPED,"Cloud session stopped");
}
void orbita_cloud_stream_destroy(orbita_cloud_stream *s) {
    if(!s)return;orbita_cloud_stream_stop(s);free(s);
}
