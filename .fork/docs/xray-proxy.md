# Embedded Xray proxy

## Independent auto-start — 19 October 2026

The former Subscriptions entry and page title are now Xray settings. Manual
stop and external proxy changes no longer write the automatic preference;
only the Auto-start Xray switch changes it. Stop still cancels the active core
or pending launch, then re-evaluates connection state using the existing delay.
After building, verify manual disable, Disabled/System, native proxy selection,
recovery before the delay and persistence after restart with auto-start on and
off. This change is source-checked only; client runtime acceptance is pending.
Related implementation: [Android](../../../nx-android/.fork/docs/xray-proxy.md).

Settings → Advanced → Connection Type (also available through the Unigram proxy
shortcut). Xray nodes extend Telegram's existing proxy list using its native
ProxyRow, radio selection, status, latency and row menu. Add Proxy offers the
native editor or Xray links/subscription. Xray settings, available below the
list and in its menu, uses standard Telegram buttons/checkboxes for source
management, refresh, testing, auto-start/delay and the common WebView switch.
Node menus edit/test/reset local overrides. There is no separate Unigram Xray
dashboard or per-node switch. Native and Xray choices share the connection
mode; Disabled/System releases Xray and preserves auto-start. Display-only radio
updates never invoke the user action callback. Event-driven row updates keep
the current scroll position and do not run Xray latency tests automatically.

Test Xray proxies in the list menu checks every saved source; individual node
menus check only that node. With Xray active, confirmation closes immediately
when Test is pressed and the check runs while delays update in the node rows.
Cancel closes the confirmation without starting a check.

Add Proxy and Xray settings also offer Add from QR code. Choose a PNG, JPEG,
WebP or BMP file, or explicitly read a clipboard image. Decoding runs locally
in an application worker using the existing quirc reader; no camera helper or
new process is launched. Images are limited to 16 MiB, 16 megapixels and 16384
pixels per dimension and sampled to a 2048-pixel longest side before QR reading.
Multiple codes open a native chooser. The decoded text prefills the source
form for review; only Save performs import/network work, never scanning itself.
Failed imports retain their text. Cancelling closes the result owner, so a late
decode cannot open a form; a bounded in-flight decode may finish in the worker.

The official libXray v26.10.10/API3
library runs in the Telegram application's process through CGoInvoke/CGoFree.
It has one Go runtime in that process. No Xray executable, subprocess, service,
TUN, administrator prompt, system route or system proxy change is used.
Worker threads belong to the same application PID. Other applications and any
existing VPN remain under OS network policy.

Xray binds authenticated loopback SOCKS and HTTP ports. Telegram accounts,
media and proxy-aware Unigram HTTP transports use the existing application proxy.
External browsers, local AI endpoints and transports that do not honor the
app proxy remain outside this route. Calls retain the native
Telegram SOCKS behavior; this is not a guarantee of tunneling every UDP call.

Manual activation persists locally. Opt-in automatic activation waits a
configurable 1..300 seconds (default 15) while no production Telegram account is connected, then starts the
selected node. Connection recovery cancels the pending timer. Startup failure
backs off for five minutes. The core remains active until disabled. Explicit
disable or selection of another proxy preserves automatic activation, which
is controlled only by its own switch. After a manual stop, the connection state
is evaluated again: a pending connection can restart Xray after the configured
delay, while a working connection cancels the timer. There is no repeated direct
connect probe or idle connection poll. Shutdown closes the managed core before
native application storage is destroyed; the library itself remains loaded
because an embedded Go runtime must not be unloaded while its threads exist.

Up to eight HTTPS subscription/pasted-link sources are local to this device.
Each response and projected node list is bounded to 2 MiB/256 nodes, with an
8 MiB limit on saved state. Names are bounded; node identity
ignores display names/order; duplicate entries remain visible with distinct
occurrence suffixes. libXray handles Base64 subscriptions,
modern Xray share links and JSON outbounds. Its pinned converter does not
support legacy VMess Base64(JSON) or Clash/Mihomo documents. Only proxy
outbounds are projected into an app-owned configuration. Remote inbounds,
routing, environment, reverse/TUN/interface options, file certificates and
disabled TLS verification cannot enter the core configuration. No geodata,
statistics listener, public listener or automatic core updater is configured.
Safe XHTTP downloadSettings and Hysteria2 Salamander/UDPHop transport masks are
retained. Active TCP masks and nested interface/file options remain rejected.
Each source displays accepted/input counts. The native converter and sandbox
can each reject entries; a count does not diagnose a particular skipped node.
The source URL editor validates and fetches the new HTTPS URL before atomically
replacing the old source. Failure preserves the previous URL and nodes.

Manual refresh or opt-in interval checks run while Unigram is open. The interval is
1..168 hours, default 12. Due sources are batched; HTTPS verification is kept,
redirects are rejected and ETag/304 avoids repeated conversion. An old projection
revision forces one full reload after importer upgrades, so HTTP 304 cannot keep
a previously filtered list. Later refreshes resume conditional revalidation. Failure/empty
responses keep the last-good nodes; retries back off from 15 minutes to six
hours, including updates rejected by the storage limit. A removed selected
node falls back to the first remaining node and an
active core restarts. Removing the last active source stops it. Cancellation
aborts HTTP and discards stale conversions. A native conversion already in
progress finishes before a queued stop; it is bounded by the input limit.

Node actions open a standard Telegram form with name, endpoint, protocol
credentials, transport, TLS/Reality and multiplexing controls. gRPC exposes
serviceName/authority/multiMode and XHTTP exposes host/path/mode. Save and Save
and connect are separate actions; JSON remains under Advanced. Flat and legacy
nested endpoint shapes are retained, and replacing only changed fields preserves
other users, endpoints, XHTTP download settings and Hysteria masks. Exactly one
projected outbound must pass sandbox/native builder validation. Edits are keyed
by the original node ID, survive refresh while it remains and are pruned when
the original disappears. Editing the active selected node restarts the core.
Validation failure retains editor text. UI refresh preserves the list scroll.

Manual single/all-node tests display the HTTPS HEAD delay through each outbound
to https://cp.cloudflare.com/, including connection setup, not an ICMP RTT.
Results are memory-only. Native pingBatch cannot overlap the managed instance:
the UI asks before briefly pausing an active proxy. Its local app route stays
installed; the worker restores the identical configuration/ports afterward.
Requests may fail/reconnect during that pause. The native API creates a temporary
probe instance in the same app process while the managed core is stopped.
Groups contain at most five nodes with a three-second request timeout; the
worker admits no new group after 60 seconds. Native build/close/restore can
take longer; this is not a total-operation deadline. A queued cancelled test
does not pause the core. Cancellation discards late results and waits for
serialized cleanup; disabling/selecting a node invalidates the old restoration.

## Mini Apps and browser on Windows

One opt-in setting configures new app WebView2 windows to use the core's
authenticated HTTP listener. The HTTP endpoint/credentials stay stable across
ordinary node restarts during this process; SOCKS credentials remain separate.
Only the matching proxy challenge receives these HTTP credentials. WebView2's
process tree is the existing browser engine; the Xray core stays in Telegram's
own PID. No Xray executable is launched. A proxied window cannot fall back to
the legacy EdgeHTML backend without proxy support.

Reopen Mini Apps/browser pages after changing the setting; existing windows
keep their environment. Proxied profiles use a separate unigram-xray subdirectory
so WebView2 does not reuse a direct environment. Ordinary HTTP(S) page traffic,
subresources and fetches follow the proxy. QUIC and nonproxied WebRTC UDP are
disabled for these windows. External browsers and separate native download/
metadata paths keep their existing transports. This WebView setting is currently
available on Windows; Linux/macOS WebView backends are not adapted here.

The selected proxy/call/rotation settings are journaled before installing the
loopback route and recovered on stop/restart. External manual proxy changes
stop Xray without replacing the new selection. URLs, keys and the journal are
local Core settings under the existing profile encryption policy and outside
the transfer catalogs. User-facing errors omit core error strings, URLs,
subscription text and credentials.

## Build and distribution

`Telegram/cmake/unigram_xray.cmake` requires a verified official runtime for Windows
x64/ARM64 and Linux x64/ARM64. It downloads only at build time, checks the
published release SHA256 and copies the shared library/notices to `unigram-xray/`
beside Telegram. The standalone executable included upstream is not extracted
or launched. Package that directory with the app; installer, portable, update,
AppX and CI artifact collectors retain it. Do not ship Telegram.exe alone.

For offline provisioning, before the application build:

```powershell
python .fork/tools/fetch_xray.py windows-x64 out-qt6/unigram-xray/libXray.dll --archive PATH_TO_OFFICIAL_ZIP
```

`UNIGRAM_XRAY_LIBRARY` can point at an explicitly provisioned matching shared
library. The standard pinned path is preferred. Platforms without a bundled
compatible shared library (macOS and Windows32 by default) retain their normal
build and omit this feature's entry; a matching shared library is needed to
enable it there. No extra process is used in either supported path.

On Windows, unigram_xray_webview.cmake creates a build-only lib_webview overlay using
the checked-in .fork/patches/xray-webview-proxy.patch and
.fork/tools/prepare_xray_webview.py. Five pinned interface/backend files are
patched under the build directory and substituted in lib_webview's sources.
The source submodule and gitlink stay untouched. Patch drift fails configure
instead of silently omitting browser routing; regeneration is idempotent.

The notices contain MIT/MPL2 licenses and the corresponding unmodified
libXray/Xray-core source URLs. No core source changes or server deployment are
part of this integration.

## Verification

Run Python artifact and WebView-overlay tests and build/CTest `.fork/tests/xray` with the installed
Qt6 Core and static ZLIB. Check the final real core for import/refresh/304,
failed/empty/oversize responses, TLS, port conflicts, unauthorized local
clients, stable node selection, deletion, startup/stop cancellation, restart
journal recovery, seven XHTTP/gRPC/Hysteria2 configs, duplicate rows, local
editing/refresh/reset, source URL changes, scroll retention, manual HTTPS
delay/cancel/pause/resume and configurable activation across accounts. Check
Windows Mini Apps/browser proxy auth, HTTP(S) resources/fetch, direct/proxy
profile separation, toggles/reopening and unavailable WebView2 fallback. Confirm
the Xray core uses the app PID and works with an existing VPN. Compile-only API stubs or cached
object checks do not establish a working packaged native core.
