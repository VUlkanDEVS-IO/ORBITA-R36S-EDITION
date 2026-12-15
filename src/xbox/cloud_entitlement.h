#ifndef ORBITA_CLOUD_ENTITLEMENT_H
#define ORBITA_CLOUD_ENTITLEMENT_H
/* Missing catalogue data is UNKNOWN, never proof of non-ownership. Only a
 * trusted, authorized provider may emit NOT_OWNED for an exact product. */
typedef enum {
    ORBITA_CLOUD_ENTITLEMENT_UNKNOWN = 0,
    ORBITA_CLOUD_ENTITLEMENT_AVAILABLE = 1,
    ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED = 2
} orbita_cloud_entitlement_t;
static inline int orbita_cloud_entitlement_may_show_store_qr(orbita_cloud_entitlement_t state) {
    return state == ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED;
}
static inline int orbita_cloud_entitlement_may_try_cloud(orbita_cloud_entitlement_t state) {
    return state != ORBITA_CLOUD_ENTITLEMENT_NOT_OWNED;
}
#endif
