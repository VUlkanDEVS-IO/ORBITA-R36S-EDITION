#ifndef ORBITA_MSA_AUTH_H
#define ORBITA_MSA_AUTH_H
#include <stddef.h>
typedef enum {
    MSA_IDLE=0, MSA_REQUESTING, MSA_WAITING, MSA_XBOX_USER, MSA_XSTS,
    MSA_AUTHENTICATED, MSA_FAILED, MSA_CANCELLED
} msa_state_t;
typedef struct {
    msa_state_t state;
    char verification_uri[160];
    char user_code[40];
    char message[160];
    char error[160];
    char user_hash[64];
    int expires_in;
} msa_status_t;
int msa_auth_start(void);
void msa_auth_get_status(msa_status_t *out);
void msa_auth_cancel(void);
void msa_auth_shutdown(void);
/* Returns heap copies of the signed-in cloud GSSV token and refresh token.
 * Caller must securely clear/free both strings. Never log either value. */
int msa_auth_copy_cloud_credentials(char **gssv_token, char **refresh_token,
                                    char *region_host, size_t host_capacity);
/* Returns a heap copy of the GSSV-relying-party XSTS token. Never log it. */
int msa_auth_copy_gssv_xsts(char **xsts_token);
/* Synchronously renew the cloud Xbox credentials after a GSSV HTTP 401.
 * Keeps the existing refresh token unless Microsoft returns and we persist a rotated one. */
int msa_auth_refresh_cloud_credentials(void);
/* Returns a heap copy of the XSTS token for Xbox Live REST services.
 * The XUID and user hash are identity claims, not secrets. */
int msa_auth_copy_xbox_credentials(char **xsts_token,
                                   char *user_hash, size_t hash_capacity,
                                   char *xuid, size_t xuid_capacity);
void msa_auth_secure_free(char **secret);
#endif
