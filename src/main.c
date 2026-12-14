#define _POSIX_C_SOURCE 200809L
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "auth/msa_auth.h"
#include "audio_output.h"
#include "h264_decoder.h"
#include "session/cloud_stream.h"
#include "v4l2_h264.h"
#include "catalog/catalog.h"
#include "xbox/xbox_services.h"
#include "orbita_core.h"
#include "r36s_hw.h"
#include "r36s_input.h"
#include "runtime_log.h"
#include "ui/orbita_xui.h"
#include "https.h"
#include "xc_port.h"

#define MAX_CONTROLLERS 8

static SDL_GameController *controllers[MAX_CONTROLLERS];
static int controller_count;
static orbita_h264_decoder *video_decoder;
static orbita_cloud_stream *cloud_stream;
static uint8_t video_y[ORBITA_VIDEO_Y_SIZE];
static uint8_t video_u[ORBITA_VIDEO_C_SIZE];
static uint8_t video_v[ORBITA_VIDEO_C_SIZE];
static uint64_t video_sequence;
static void on_cloud_video(void *user,const uint8_t *au,size_t size,const xcw_au_info_t *info) {
    (void)user;
    if(video_decoder)orbita_h264_decoder_push(video_decoder,au,size,info?info->idr:0);
}
static void on_cloud_state(void *user,xcw_state_t state) {
    (void)user;orbita_log("CLOUD","WebRTC state=%d",(int)state);
}
static void on_cloud_log(void *user,const char *line) {
    (void)user;orbita_log("WEBRTC","%s",line?line:"");
}
static void play_selected(void *user,const char *title_id) {
    (void)user;
    if(!cloud_stream){orbita_log("CLOUD","stream coordinator unavailable");return;}
    unsigned char profile=1;
    (void)xc_store_load("stream/bitrate.dat",&profile,sizeof(profile));
    if(profile>2)profile=1;
    static const int widths[]={480,640,854};
    static const int heights[]={270,360,480};
    static const int bitrates[]={600,900,1300};
    static const char *aliases[]={"270","360","480"};
    (void)orbita_cloud_stream_set_video_profile(cloud_stream,widths[profile],
        heights[profile],30,bitrates[profile],aliases[profile]);
    orbita_log("PROFILE","selected R36S profile=%dx%d@30 bitrate=%dkbps",
        widths[profile],heights[profile],bitrates[profile]);
    if(orbita_cloud_stream_start(cloud_stream,title_id)==0)
        orbita_log("CLOUD","starting title=%s",title_id);
    else {
        orbita_stream_status st;orbita_cloud_stream_get_status(cloud_stream,&st);
        orbita_log("CLOUD","start failed: %s",st.message);
    }
}
static void stop_selected(void *user) {
    (void)user;if(cloud_stream)orbita_cloud_stream_stop(cloud_stream);
    orbita_xui_video_stop();orbita_log("CLOUD","stop requested");
}

/* Durante uma sessão ativa, os botões pertencem ao jogo, não ao XUI.
   No R36S o B físico é mapeado para A do Xbox; antes, o XUI recebia o
   mesmo evento e interpretava B como "encerrar sessão". */
static int read_sysfs_integer(const char *path) {
    FILE *file=fopen(path,"r");
    if(!file)return -1;
    int value=-1;
    if(fscanf(file,"%d",&value)!=1)value=-1;
    fclose(file);
    return value;
}

static int cloud_input_active(void) {
    if(!cloud_stream)return 0;
    orbita_stream_status st;
    orbita_cloud_stream_get_status(cloud_stream,&st);
    return st.phase==ORBITA_STREAM_STARTING ||
           st.phase==ORBITA_STREAM_QUEUE ||
           st.phase==ORBITA_STREAM_SIGNALING ||
           st.phase==ORBITA_STREAM_CONNECTING ||
           st.phase==ORBITA_STREAMING;
}

static float axis_normalized(Sint16 value) {
    return orbita_r36s_sdl_axis_to_gamepad((int16_t)value);
}
static float trigger_normalized(Sint16 value) {
    if(value<=0)return 0.0f;
    return (float)value/32767.0f;
}
/* Envia o controle fisico do R36S ao canal input do Xbox Cloud.
   B fisico (posicao A do R36S) vira A Xbox; A fisico vira B Xbox. */
static void sync_cloud_gamepad(void) {
    if(!cloud_stream)return;
    SDL_GameController *gc=NULL;
    for(int i=0;i<MAX_CONTROLLERS;i++)if(controllers[i]){gc=controllers[i];break;}
    /* Always publish a complete state. With no connected controller this sends
       a neutral frame, preventing buttons from sticking after disconnect. */
    xcp_gamepad_t pad={0};
    pad.index=0;
    if(gc) {
        pad.a=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_B);
        pad.b=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_A);
        pad.x=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_X);
        pad.y=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_Y);
        SDL_Joystick *raw_joystick=SDL_GameControllerGetJoystick(gc);
        int fn_pressed=raw_joystick &&
            SDL_JoystickNumButtons(raw_joystick)>ORBITA_R36S_FN_JOYSTICK_BUTTON &&
            SDL_JoystickGetButton(raw_joystick,ORBITA_R36S_FN_JOYSTICK_BUTTON);
        pad.nexus=(uint8_t)orbita_r36s_is_nexus_pressed(
            SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_GUIDE),fn_pressed);
        pad.menu=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_START);
        pad.view=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_BACK);
        pad.dpad_up=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_DPAD_UP);
        pad.dpad_down=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        pad.dpad_left=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        pad.dpad_right=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        pad.left_shoulder=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        pad.right_shoulder=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        pad.left_thumb=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_LEFTSTICK);
        pad.right_thumb=SDL_GameControllerGetButton(gc,SDL_CONTROLLER_BUTTON_RIGHTSTICK);
        pad.left_x=axis_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_LEFTX));
        /* SDL GameController reports Y < 0 when the stick is pushed up.
           Keep that native sign here: xcp_gamepad_packet() performs the
           single Xbox-wire Y inversion. Pre-inverting here caused a double
           inversion and made up/down controls run backwards on the R36S. */
        pad.left_y=axis_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_LEFTY));
        pad.right_x=axis_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_RIGHTX));
        pad.right_y=axis_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_RIGHTY));
        pad.left_trigger=trigger_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_TRIGGERLEFT));
        pad.right_trigger=trigger_normalized(SDL_GameControllerGetAxis(gc,SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
    }
    orbita_cloud_stream_set_gamepad(cloud_stream,&pad);
}

static void open_controller(int device_index) {
    if (!SDL_IsGameController(device_index)) return;
    for (int i=0;i<MAX_CONTROLLERS;i++) {
        if (!controllers[i]) {
            SDL_GameController *gc=SDL_GameControllerOpen(device_index);
            if (gc) {
                controllers[i]=gc;
                controller_count++;
                orbita_log("INPUT","controller connected name=%s index=%d",
                           SDL_GameControllerName(gc)?SDL_GameControllerName(gc):"unknown",
                           device_index);
            }
            return;
        }
    }
}
static void close_controller(SDL_JoystickID instance_id) {
    for (int i=0;i<MAX_CONTROLLERS;i++) {
        if (controllers[i] &&
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controllers[i]))==instance_id) {
            orbita_log("INPUT","controller disconnected instance=%d",(int)instance_id);
            SDL_GameControllerClose(controllers[i]);
            controllers[i]=NULL;
            if (controller_count>0)controller_count--;
            return;
        }
    }
}
static SDL_GameControllerButton map_r36s_menu_button(SDL_GameControllerButton button) {
    /* R36S face-button layout: physical B confirms, physical A goes back.
       Keep sync_cloud_gamepad() unchanged so Xbox receives the correct buttons. */
    if(button==SDL_CONTROLLER_BUTTON_A)return SDL_CONTROLLER_BUTTON_B;
    if(button==SDL_CONTROLLER_BUTTON_B)return SDL_CONTROLLER_BUTTON_A;
    return button;
}
static void handle_event(const SDL_Event *e,int *running) {
    if (!e || !running) return;
    switch(e->type) {
        case SDL_QUIT:
            *running=0;
            break;
        case SDL_KEYDOWN:
            if (e->key.repeat) break;
            if (e->key.keysym.sym==SDLK_q) *running=0;
            else orbita_xui_key(e->key.keysym.sym);
            break;
        case SDL_TEXTINPUT:
            orbita_xui_text(e->text.text);
            break;
        case SDL_CONTROLLERBUTTONDOWN: {
            const char *name=SDL_GameControllerGetStringForButton(
                (SDL_GameControllerButton)e->cbutton.button);
            orbita_log("INPUT","logical button=%s index=%u device=%d",
                       name?name:"UNKNOWN",(unsigned)e->cbutton.button,e->cbutton.which);
            if(cloud_input_active()) {
                /* Guide/FN is the Xbox Nexus button during Cloud gameplay.
                   sync_cloud_gamepad() maps it to pad.nexus; never consume it
                   locally or tear down the streaming session. */
                if(e->cbutton.button==SDL_CONTROLLER_BUTTON_GUIDE)
                    orbita_log("INPUT","Guide/Nexus forwarded to Xbox Cloud");
                sync_cloud_gamepad();
            } else {
                orbita_xui_button(map_r36s_menu_button((SDL_GameControllerButton)e->cbutton.button));
                sync_cloud_gamepad();
            }
            break;
        }
        case SDL_CONTROLLERBUTTONUP:
            sync_cloud_gamepad();
            break;
        case SDL_CONTROLLERAXISMOTION:
            /* Axis motion is high-frequency (often hundreds of events/s).
               Never synchronously fflush the SD-card runtime log here:
               that stalls the same thread that pumps WebRTC and presents video. */
            sync_cloud_gamepad();
            break;
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP:
            if(e->jbutton.button==ORBITA_R36S_FN_JOYSTICK_BUTTON) {
                orbita_log("INPUT_RAW","R36S FN raw joystick button=%u state=%s device=%d",
                           (unsigned)e->jbutton.button,
                           e->type==SDL_JOYBUTTONDOWN?"down":"up",e->jbutton.which);
                if(cloud_input_active())sync_cloud_gamepad();
            } else if(e->type==SDL_JOYBUTTONDOWN) {
                orbita_log("INPUT_RAW","joystick button=%u device=%d",
                           (unsigned)e->jbutton.button,e->jbutton.which);
            }
            break;
        case SDL_JOYHATMOTION:
            orbita_log("INPUT_RAW","joystick hat=%u value=%u device=%d",
                       (unsigned)e->jhat.hat,(unsigned)e->jhat.value,e->jhat.which);
            break;
        case SDL_CONTROLLERDEVICEADDED:
            open_controller(e->cdevice.which);
            sync_cloud_gamepad();
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            close_controller(e->cdevice.which);
            sync_cloud_gamepad();
            break;
        default:
            break;
    }
}

int main(int argc,char **argv) {
    (void)argc;(void)argv;
    orbita_log_init();
    xc_err_t https_error = {0};
    if (https_init(&https_error) != HTTPS_OK)
        orbita_log("FATAL","libcurl initialization failed: %s", https_error.msg);
    SDL_LogSetAllPriority(SDL_LOG_PRIORITY_INFO);
    orbita_log("BOOT","ORBITA R36S 2.0 DEV - RK3326 video/input performance"); /* CI source revision marker */

    orbita_r36s_hw_info hw;
    orbita_r36s_hw_probe(&hw);
    orbita_log("HW","machine=%s arm64=%d rk3326=%d mali_g31=%d mem_total=%lu KiB",
               hw.machine,hw.arm64,hw.rk3326,hw.mali_g31,hw.mem_total_kb);
    orbita_log("HW","DRM_render_node=%d Panfrost_driver=%d V4L2_decoder_candidate=%d node=%s",
               hw.drm_render_node,hw.panfrost_driver,hw.v4l2_decoder_candidate,
               hw.video_device[0]?hw.video_device:"not detected");
    orbita_v4l2_h264_info v4l2;
    int v4l2_result=orbita_v4l2_h264_probe(&v4l2);
    orbita_log("VIDEO","V4L2 H264 probe=%d device=%s mode=%d detail=%s",
               v4l2_result,v4l2.device[0]?v4l2.device:"none",(int)v4l2.mode,v4l2.detail);

    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0) {
        orbita_log("FATAL","SDL_Init failed: %s",SDL_GetError());
        orbita_log_close();
        return 2;
    }
    SDL_GameControllerEventState(SDL_ENABLE);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");

    SDL_Window *window=SDL_CreateWindow("ORBITA R36S - 2.0 DEV",
        SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,640,480,SDL_WINDOW_FULLSCREEN);
    if (!window) {
        orbita_log("WARN","fullscreen window failed: %s",SDL_GetError());
        window=SDL_CreateWindow("ORBITA R36S - 2.0 DEV",
            SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,640,480,0);
    }
    if (!window) {
        orbita_log("FATAL","window creation failed: %s",SDL_GetError());
        SDL_Quit();orbita_log_close();return 3;
    }

    /* WebRTC must be polled on a 1 ms cadence while streaming. Avoid a
       blocking PRESENTVSYNC call here; the main loop applies an explicit
       16 ms frame deadline during gameplay and 33 ms while idle. */
    SDL_Renderer *renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        orbita_log("WARN","accelerated renderer failed: %s",SDL_GetError());
    }
    if (!renderer) {
        orbita_log("WARN","accelerated renderer failed: %s",SDL_GetError());
        renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
    }
    if (!renderer) {
        orbita_log("FATAL","all SDL renderers failed: %s",SDL_GetError());
        SDL_DestroyWindow(window);SDL_Quit();orbita_log_close();return 4;
    }
    orbita_log_sdl_renderer(window,renderer);

    for (int i=0;i<SDL_NumJoysticks();i++) open_controller(i);
    orbita_log("INPUT","controllers connected=%d",controller_count);

    int core=orbita_core_probe();
    orbita_log("CORE","portable runtime probe=%s",core==0?"PASS":"FAIL");
    int cached=oc_init();
    orbita_log("CATALOG","local catalog entries=%d",cached);
    if (oc_refresh_async()!=0)
        orbita_log("CATALOG","background refresh was not started");

    if (orbita_xui_init(renderer)!=0) {
        orbita_log("FATAL","could not initialize original XUI: %s",SDL_GetError());
        oc_shutdown();msa_auth_shutdown();
        for(int i=0;i<MAX_CONTROLLERS;i++)if(controllers[i])SDL_GameControllerClose(controllers[i]);
        SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();orbita_log_close();
        return 5;
    }

    int audio_subsystem_ok = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    orbita_audio_output *audio = audio_subsystem_ok ? orbita_audio_open() : NULL;
    if(audio) orbita_log("AUDIO","SDL 48kHz stereo + Opus decoder ready");
    else orbita_log("AUDIO","SDL/Opus output unavailable: %s; UI continues",SDL_GetError());
    orbita_xui_set_audio_output(audio);

    video_decoder=orbita_h264_decoder_create();
    orbita_h264_status decoder_status;
    memset(&decoder_status,0,sizeof(decoder_status));
    if(video_decoder){
        orbita_h264_decoder_get_status(video_decoder,&decoder_status);
        orbita_log("VIDEO","H264 decoder ready hardware=%d: %s",
                   decoder_status.hardware,decoder_status.detail);
    }else orbita_log("VIDEO","H264 decoder initialization failed; stream video unavailable");

    orbita_webrtc_callbacks stream_callbacks={on_cloud_video,on_cloud_state,on_cloud_log,NULL};
    cloud_stream=orbita_cloud_stream_create(audio,&stream_callbacks);
    if(cloud_stream) {
        /* R36S baseline: do not trust device-node/MPP initialization as proof
           of sustained real-time decode. Start at 640x360@30 and only raise
           quality after measured device-side decode/render headroom exists. */
        const int width=640, height=360, fps=30, bitrate=900;
        if(orbita_cloud_stream_set_video_profile(cloud_stream,width,height,fps,bitrate,"360")==0)
            orbita_log("PROFILE","R36S-safe request=%dx%d@%dfps start_bitrate=%dkbps; adaptive upgrade disabled pending validation",
                       width,height,fps,bitrate);
        else
            orbita_log("PROFILE","safe 640x360@30 profile rejected; coordinator defaults retained");
    }
    orbita_xui_set_stream_callbacks(play_selected,stop_selected,NULL);
    if(!cloud_stream)orbita_log("CLOUD","could not initialize cloud stream coordinator");

    /* A autenticação começa no boot. O XUI mostra o QR real assim que o
       endpoint de device-code da Microsoft devolver verification_uri/code. */
    if(msa_auth_start()!=0)
        orbita_log("AUTH","could not start Microsoft sign-in worker");

    Uint32 perf_last_log=SDL_GetTicks();
    Uint32 next_draw=0;
    uint64_t perf_prev_frames_out=0;
    uint64_t perf_prev_frames_dropped=0;
    uint64_t perf_prev_frames_in=0;
    uint64_t video_uploads=0;
    uint64_t perf_prev_uploads=0;
    uint64_t draw_count=0;
    uint64_t perf_prev_draws=0;
    uint64_t perf_prev_rtp_bytes=0;
    uint64_t perf_prev_au_bytes=0;
    unsigned audio_underruns_prev=0, audio_dropped_prev=0;
    int running=1;
    while(running) {
        SDL_Event event;
        /* xcw_poll mirrors a 1 ms upstream network loop. While a Cloud
           session is active, wake frequently for RTP/ICE/input; in menus,
           30 Hz is enough and saves needless CPU wakeups. */
        int stream_active=cloud_input_active();
        int wait_ms=stream_active?1:33;
        if(SDL_WaitEventTimeout(&event,wait_ms)) {
            handle_event(&event,&running);
            while(running && SDL_PollEvent(&event)) handle_event(&event,&running);
        }
        oc_poll();
        if(cloud_stream){
            orbita_cloud_stream_step(cloud_stream);
            if(video_decoder && orbita_h264_decoder_take_keyframe_request(video_decoder))
                orbita_cloud_stream_request_keyframe(cloud_stream);
            orbita_stream_status ss;orbita_cloud_stream_get_status(cloud_stream,&ss);
            orbita_xui_stream_status(ss.message,(int)ss.phase);
            if(ss.phase==ORBITA_STREAM_FAILED || ss.phase==ORBITA_STREAM_STOPPED)
                orbita_xui_video_stop();
        }
        if(video_decoder && orbita_h264_decoder_copy_latest(video_decoder,
            video_y,sizeof(video_y),video_u,sizeof(video_u),video_v,sizeof(video_v),&video_sequence)>0) {
            orbita_xui_video_frame(video_y,video_u,video_v);
            video_uploads++;
        }
        Uint32 now=SDL_GetTicks();
        if((Uint32)(now-perf_last_log)>=10000u) {
            orbita_h264_status vs;
            memset(&vs,0,sizeof(vs));
            if(video_decoder)orbita_h264_decoder_get_status(video_decoder,&vs);
            orbita_stream_status ss;
            memset(&ss,0,sizeof(ss));
            if(cloud_stream)orbita_cloud_stream_get_status(cloud_stream,&ss);
            Uint32 elapsed_ms=(Uint32)(now-perf_last_log);
            double scale=elapsed_ms?1000.0/(double)elapsed_ms:0.0;
            double decoded_fps=(double)(vs.frames_out-perf_prev_frames_out)*scale;
            double au_fps=(double)(vs.frames_in-perf_prev_frames_in)*scale;
            double upload_fps=(double)(video_uploads-perf_prev_uploads)*scale;
            double draw_fps=(double)(draw_count-perf_prev_draws)*scale;
            int cpu_temp_mc=read_sysfs_integer("/sys/class/thermal/thermal_zone0/temp");
            int battery_pct=read_sysfs_integer("/sys/class/power_supply/battery/capacity");
            unsigned audio_underruns=0, audio_dropped=0;
            if(audio)orbita_audio_get_stats(audio,&audio_underruns,&audio_dropped);
            uint64_t rtp_bytes_delta=ss.media.rtp_bytes>=perf_prev_rtp_bytes
                ? ss.media.rtp_bytes-perf_prev_rtp_bytes : ss.media.rtp_bytes;
            uint64_t au_bytes_delta=ss.media.video_bytes>=perf_prev_au_bytes
                ? ss.media.video_bytes-perf_prev_au_bytes : ss.media.video_bytes;
            double rtp_kbps=elapsed_ms?(double)rtp_bytes_delta*8.0/(double)elapsed_ms:0.0;
            double au_kbps=elapsed_ms?(double)au_bytes_delta*8.0/(double)elapsed_ms:0.0;
            orbita_log("PERF","phase=%d webrtc=%d hw_decode_validated=%d profile=640x360@30 rtp_kbps=%.0f au_kbps=%.0f rtp_packets=%u video_aus=%u idr=%u lost=%u/%u jitter_drop=%u jitter_resync=%u jitter_late=%u pool_full=%u nacks=%u wait_idr=%u adaptive_kbps=%u au_fps=%.1f decoded_fps=%.1f upload_fps=%.1f draw_fps=%.1f queue=%u/%u queue_bytes=%llu queue_overflows=%u stale_queued_dropped=%llu hw_frames=%llu sw_frames=%llu native_copy_frames=%llu scaled_frames=%llu recoveries=%u decode_last_ms=%.2f decode_max_ms=%.2f dropped_10s=%llu audio_underruns=%u audio_dropped=%u temp_mc=%d battery_pct=%d",
                       (int)ss.phase,(int)ss.webrtc,vs.hardware,rtp_kbps,au_kbps,
                       ss.media.rtp_packets,ss.media.aus,ss.media.idrs,
                       ss.media.rtp_lost,ss.media.rtp_expected,
                       ss.media.jit_dropped,ss.media.jit_resyncs,ss.media.jit_late,
                       ss.media.jit_pool_full,ss.media.nacks_sent,ss.media.waiting_keyframe,
                       ss.media.adaptive_video_kbps,au_fps,decoded_fps,upload_fps,draw_fps,
                       vs.queue_depth,vs.queue_high_water,(unsigned long long)vs.queue_bytes,
                       vs.queue_overflows,(unsigned long long)vs.stale_queued_dropped,
                       (unsigned long long)vs.hardware_frames_out,
                       (unsigned long long)vs.software_frames_out,
                       (unsigned long long)vs.native_copy_frames,
                       (unsigned long long)vs.scaled_frames,vs.recoveries,
                       (double)vs.decode_last_us/1000.0,
                       (double)vs.decode_max_us/1000.0,
                       (unsigned long long)(vs.frames_dropped-perf_prev_frames_dropped),
                       audio_underruns-audio_underruns_prev,audio_dropped-audio_dropped_prev,
                       cpu_temp_mc,battery_pct);
            perf_prev_frames_in=vs.frames_in;
            perf_prev_frames_out=vs.frames_out;
            perf_prev_frames_dropped=vs.frames_dropped;
            perf_prev_uploads=video_uploads;
            perf_prev_draws=draw_count;
            perf_prev_rtp_bytes=ss.media.rtp_bytes;
            perf_prev_au_bytes=ss.media.video_bytes;
            audio_underruns_prev=audio_underruns;
            audio_dropped_prev=audio_dropped;
            perf_last_log=now;
        }
        /* Cloud profile is 30 fps. Present at 30 Hz to avoid spending RK3326 CPU/GPU
           time on duplicate frames; input/WebRTC are still pumped every 1 ms. */
        Uint32 draw_interval=33u;
        if((Uint32)(now-next_draw)>=draw_interval) {
            orbita_xui_draw(now);
            draw_count++;
            next_draw=now;
        }
    }

    orbita_log("SHUTDOWN","begin clean shutdown");
    if(cloud_stream){orbita_cloud_stream_destroy(cloud_stream);cloud_stream=NULL;}
    if(video_decoder){orbita_h264_decoder_destroy(video_decoder);video_decoder=NULL;}
    orbita_xui_video_stop();
    orbita_xui_shutdown();
    orbita_audio_close(audio);
    xbox_services_shutdown();
    msa_auth_shutdown();
    oc_shutdown();
    for(int i=0;i<MAX_CONTROLLERS;i++) {
        if(controllers[i])SDL_GameControllerClose(controllers[i]);
        controllers[i]=NULL;
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    curl_global_cleanup();
    orbita_log("SHUTDOWN","clean exit");
    orbita_log_close();
    return 0;
}
