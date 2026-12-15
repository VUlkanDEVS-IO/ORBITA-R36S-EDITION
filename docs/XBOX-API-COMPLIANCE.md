# Xbox API safety policy for ORBITA 2.3

## Authentication

ORBITA 2.3 signs in through Microsoft's OAuth 2.0 device authorization flow over HTTPS. The user enters the one-time code on Microsoft's sign-in page; ORBITA never asks for the account password. Xbox Live identity uses an XSTS token for the standard Xbox Live relying party. Tokens are secrets and must not appear in logs, screenshots, issue reports, or telemetry.

## Ownership and Game Pass

Entitlement state is tri-state:

- AVAILABLE: a trusted provider positively returned the game's Cloud entitlement.
- NOT_OWNED: a trusted, authorized provider explicitly and successfully returned a negative result for this exact product.
- UNKNOWN: everything else, including a missing row, incomplete catalogue, cache miss, timeout, denied request, region mismatch, unsupported product, or a console-only catalogue label.

Only NOT_OWNED may open the Microsoft Store QR. This build has no publisher-authorized account-wide negative-entitlement provider, so absence from a list remains UNKNOWN. This prevents a false Store QR for a game the user already owns or can access through subscription, sharing, or a free-to-play grant.

## Supported Microsoft integration boundary

Microsoft documents Xbox Services APIs for registered title/service contexts. The Store Collections publisherQuery API is a service-to-service publisher API; it needs a publisher service configured in Partner Center. Game Pass tier status requires authorization for the tiers being checked. Publisher credentials and private keys must remain on that service and must never be embedded in the R36S client.

Microsoft does not publish a general-purpose third-party native Xbox Cloud Gaming launch API for a standalone ArkOS launcher. The old ORBITA code path used GSSV xgpuweb / xgpuwebf2p, /v2/titles, /v2/login/user, and /v5/sessions/cloud/play with an XboxComBrowser client header. Those are private browser/service interfaces, not a supported public API contract. ORBITA 2.3 no longer requests GSSV credentials or calls those interfaces for account-library enumeration or native launch.

Until Microsoft authorizes a suitable integration, the build keeps OAuth/Xbox Live identity separate from Cloud entitlement and streaming. It does not guess ownership and does not display a purchase QR when the answer is unknown.

## Required path for a future authorized provider

1. Register/authorize the relevant Xbox title/service through Microsoft Partner Center and the applicable developer agreement.
2. Run entitlement queries from a publisher-controlled HTTPS service using the documented Collections publisherQuery flow.
3. Request Game Pass tier authorization from the Developer Partner Manager/Microsoft contact if the service needs to distinguish those tiers.
4. Return a signed, minimal result to ORBITA containing product ID, AVAILABLE or explicit NOT_OWNED, expiry, and a correlation ID. Never return OAuth refresh tokens or publisher secrets to the handheld.
5. Treat timeouts, HTTP errors, malformed responses, unknown products, and stale cache entries as UNKNOWN.

References:
- https://learn.microsoft.com/en-us/xbox/gdk/docs/services/fundamentals/xbox-services-api/live-introduction-to-xbox-live-apis?view=gdk-2604
- https://learn.microsoft.com/en-us/gaming/gdk/docs/store/commerce/service-to-service/xstore-query-user-entitlements?view=gdk-2604
- https://learn.microsoft.com/en-us/gaming/gdk/docs/store/commerce/service-to-service/xstore-detecting-game-pass?view=gdk-2510
- https://learn.microsoft.com/en-us/gaming/gdk/docs/services/fundamentals/s2s-auth-calls/service-authentication/live-title-service-authentication?view=gdk-2510


## ORBITA 2.3 client registration boundary

The previous R36S client embedded the Microsoft Xbox.com application ID `1f907974-e22b-4810-a9de-d9647380c97e` and used a device-code flow. ORBITA 2.3 no longer falls back to that ID. It is not an ORBITA-owned application registration and must not be impersonated.

Microsoft's documented Xbox-services website sign-in path requires the website/app to be registered with Microsoft Entra in the publisher's tenant for personal Microsoft accounts. The documented exchange uses the `xboxlive.signin` and optional `xboxlive.offline_access` scopes, then obtains an Xbox User Token and XSTS token. A client secret is used for the authorization-code token exchange and must remain on the publisher's server; it must never be embedded in the R36S application.

Because ORBITA does not yet have its own approved registration and server-side OAuth callback, 2.3 disables Xbox account sign-in and profile/social/presence requests. It does not read, overwrite, or delete the user's existing refresh-token file. Future enablement must be backed by an ORBITA-controlled HTTPS service and Microsoft's approval for the relevant Xbox services.

Relevant Microsoft docs:
- Xbox services sign-in for title websites: https://learn.microsoft.com/en-us/gaming/gdk/docs/services/fundamentals/s2s-auth-calls/service-authentication/live-website-authentication?view=gdk-2604
- Xbox profile REST API platform scope: https://learn.microsoft.com/en-us/gaming/gdk/docs/reference/live/rest/uri/profilev2/atoc-reference-profiles?view=gdk-2610
- Xbox presence REST API platform scope: https://learn.microsoft.com/en-us/gaming/gdk/docs/reference/live/rest/uri/presence/atoc-reference-presence?view=gdk-2610
