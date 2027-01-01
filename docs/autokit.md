# AutoKit

AutoKit brings (optionally wireless) Android Auto and CarPlay to SYNC 2.
The app is an augmentation of a 2022 WinCE 6 AutoKit build. As with the original, a a CarlinKit CCPA dongle is required.

The modification adds hardware acceleration and a multitude of patches to make the app performant enough to be usable.
It also completely reimplements audio, adds support for the car's physical buttons, integrates reverse camera and standby support, and fixes many bugs.

## Config files

AutoKit is configured by **presence** of marker files or one-line
text files, each dropped into `\Sync2Hacks\AutoKit\`.

It is not recommended to change any of these unless actively debugging or developing.

Create or delete them on the car with Total Commander and reboot. Reinstalling
wipes the folder, so files you added are gone and AutoKit's settings reset.

### Base

| File             | Kind   | Effect                                                                                 |
| ---------------- | ------ | -------------------------------------------------------------------------------------- |
| `screenconfig`   | text   | `W,H,FPS` of the requested stream. Shipped as `800,480,30`; default 800x480 at 15 fps. |
| `lang`           | text   | AutoKit UI language code.                                                              |
| `carkit.ver`     | marker | Open message box version 2 instead of 17.                                              |
| `HaveBackCarBug` | marker | Repurposed to toggle [adapter logging](#adapter-log).                                  |

### akboost.dll

| File         | Kind   | Effect                                                                                                                                                                                          |
| ------------ | ------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `noboost`    | marker | Disables the whole boost thread.                                                                                                                                                                |
| `boostlist`  | text   | One Windows process name per line. akboost drops the listed processes a priority step while AutoKit is in front, so they stop fighting the video decoder for the CPU. Default list is built in. |
| `noclock`    | marker | No header clock.                                                                                                                                                                                |
| `clock24`    | marker | 24-hour clock.                                                                                                                                                                                  |
| `nokeys`     | marker | Disables car buttons.                                                                                                                                                                           |
| `keymap`     | text   | Overrides the default button map. One `<EVM id>=<command>` line per key, decimal. `0`=nothing, `-1`=exit, `-2`=select, `-3`=voice. msgids are in `akdebug.log`.                                 |
| `nokeyblock` | marker | Don't load `akbtn.dll` kernel driver; car buttons aren't hooked.                                                                                                                                |
| `nohmiidle`  | marker | Don't force the HMI into idle while AutoKit is in front.                                                                                                                                        |
| `norvc`      | marker | Disables reverse-camera handling.                                                                                                                                                               |
| `wavedev`    | text   | One decimal integer, wave output device index for phone audio. Default 7 (A/V device).                                                                                                          |

### libBoxUSB.dll

| File          | Kind   | Effect                                                                                                                |
| ------------- | ------ | --------------------------------------------------------------------------------------------------------------------- |
| `audiobt`     | marker | Phone audio over the dongle's Bluetooth link instead of USB (sends Command 22 instead of 23 after the dongle's Open). |
| `noroute`     | marker | Don't request SYNC's media audio route for phone media (phone audio stays on the text-to-speech line).                |
| `boxmic`      | marker | Uses the CarlinKit dongle's mic instead of the car's.                                                                 |
| `micdev`      | text   | One decimal integer, pin the car mic to this wave input line.                                                         |
| `noautoconn`  | marker | Don't auto-connect to the last paired phone.                                                                          |
| `nofocus`     | marker | Don't take SYNC audio focus; leaves routing to Ford.                                                                  |
| `nopower`     | marker | Don't run the power-watcher thread.                                                                                   |
| `nopowerexit` | marker | Don't exit AutoKit on the car's power-down signal.                                                                    |
| `dashboardinfo` | text | Set the adapter's `DashboardInfo` bitmask (`0`–`7`) after the USB Open handshake. See [CarPlay cluster diagnostics](#carplay-cluster-diagnostics). |
| `cluster_nav` | marker | Enable the CarPlay cluster publisher. Installed by the `cluster_nav` unit. Requests `DashboardInfo=5` unless overridden by `dashboardinfo`. |
| `cluster_nav_imperial` | marker | Use the factory imperial distance encoding for phone navigation. Default is metric. |
| `cluster_nav_extra` | marker | Use Ford's alternate near-distance table in imperial mode. |
| `cluster_nav_progress` | marker | Use Ford's progress-view distance flags for phone navigation. Default is normal view. |

### CarPlay cluster guidance (experimental)

The `cluster_nav` unit uses the factory navigation repeater to show CarPlay
turns in the instrument cluster. It is off by default and requires the **Car
Auto** unit. The target is a 2016 Ford Focus that already shows Ford navigation
turns in its cluster, with a CarlinKit CPC200-CCPA that sends `NaviJSON`.
The European 3.8 build 15128 and 3.10 build 16180 were checked offline.
Leave the working vehicle configuration as it is.

#### Experimental cluster installation

From the repository root, with the [normal build requirements](../README.md#build-requirements):

```sh
bash build.sh
python sync2hacks.py build --skip-installer
```

This makes an update stick for a head unit with sync2hacks already installed.
The package contains the updated `libBoxUSB.dll` under
`stick/sync2hacks/payload/autokit/Sync2Hacks/AutoKit/` and `S2HNavTrial.dll` under
`stick/sync2hacks/payload/cluster_nav/`. It does not need a copy of Ford's
firmware DLLs.

Keep the CarlinKit unplugged while installing. Copy the contents of `stick/`
to a FAT32 USB stick, then open
**Apps → Install Applications / Updates** on SYNC. Select **CarPlay directions
in the cluster (experimental)**, keep the units you already use selected,
and apply. Back up any custom AutoKit files first if the update will reinstall
AutoKit; that unit replaces its own folder. After SYNC finishes rebooting,
first check that the normal home screen and Ford navigation work. Then plug
in the adapter, open Car Auto, and connect the iPhone. With the vehicle parked:

1. Start a short Apple Maps route with a simple left or right turn. Compare the
   cluster arrow and distance to the main CarPlay display.
2. Cancel the route and check that the cluster clears. Start another route,
   disconnect the phone, and check that it clears again.
3. While a phone instruction is displayed, start factory guidance. Ford
   guidance should take over. End it to check that phone guidance resumes if
   a complete instruction is still fresh.
4. Repeat with Google Maps on CarPlay. Its route data on this adapter is still
   unconfirmed.
5. On a route that includes a roundabout, check that the previous arrow gives
   way to `Roundabout - Exit 2` (or the matching exit number) and a distance
   countdown. Check that the normal arrow returns for the next turn.

#### Trial and recovery

The trial waits for the SYNC desktop and a fresh, complete phone instruction.
It then disables its own startup entry and flushes the registry before
redirecting any imports in memory. If it cannot commit that change, it leaves
factory navigation alone. Once the trial runs, the next boot uses the stock
repeater. To arm another trial, apply the update with the cluster unit
unticked, then select and apply it again. Unticking also removes its AutoKit
marker. Use this build in place of older, always-loaded `S2HNav.dll` builds.

For recovery without the SYNC menus, prepare a separate FAT32 stick with an
empty file named `sync2hacks/cluster-nav-off` (no extension). After this
update's `sync2hacks_svc.exe` is installed, that service handles the file
without waiting for the desktop: it disables both cluster plugin startup
entries, renames the marker to `cluster-nav-off.done`, and requests a reboot.
Unplug the CarlinKit and insert that recovery stick if the desktop fails to
come up. This recovery requires the head unit to boot far enough to run the
service and mount the USB stick. It does not restore unrelated services.

The adapter can retain its `DashboardInfo` setting; use the
[procedure below](#carplay-cluster-diagnostics) to restore the previous bitmask.

#### CarPlay cluster diagnostics

1. Use AutoKit built from this source with **Debug logging ON** enabled. The
   cluster unit requests `DashboardInfo=5` by default (now-playing and route
   metadata). To run a metadata-only check with the cluster unit off, put `5`
   in `\Sync2Hacks\AutoKit\dashboardinfo` as plain text. Disconnect the iPhone
   and power-cycle the adapter so AutoKit can send the setting after Open,
   before the next phone session. Restarting AutoKit alone can leave a
   wireless phone session open on the adapter.
2. With the vehicle parked, start and cancel a short route in Apple Maps on
   CarPlay. Repeat in Google Maps in a separate adapter session so each run has
   its own first-message entry. Results depend on the app and adapter firmware.
3. Use `akdebug.log` to find where guidance stops. USB `MediaData(42)` lines
   starting with `c8 00 00 00` contain a preview of the navigation JSON,
   which can include road and destination names.

| Log entry | What it establishes |
| --- | --- |
| `usb rx SoftwareVersion(204)` | Identifies the adapter firmware for compatibility reports. |
| `requested DashboardInfo=5` | AutoKit sent the request; this alone does not establish that the adapter supports it. |
| `first NaviJSON (MediaData subtype 200)` | The adapter sent navigation JSON. It may still be missing a supported maneuver or its matching distance. |
| `first complete phone instruction published` | AutoKit put a supported maneuver and matching distance in the shared mailbox. |
| `repeater arbiter responding` | The trial worker has read the mailbox. This can happen before the first instruction and does not establish that the hooks are active. |
| `repeater arbiter ready for this boot` | The trial disabled its next startup and installed the in-memory redirects. Vehicle output and cluster rendering still need a separate check. |

The adapter can retain this setting. To restore it, put its previous bitmask
in `dashboardinfo` (`1` is the documented stock default), reopen the adapter
with AutoKit to send the value, then remove the file.

See the [CarlinKit navigation metadata reference](https://github.com/lvalen91/CPC200-CCPA_resources/blob/main/documentation/02_Protocol_Reference/usb_protocol.md#media-metadata).
`DashboardInfo=5` results vary by firmware.

| CPC200-CCPA firmware | Public evidence |
| --- | --- |
| A15W `2025.10.15.1127` | [Apple Maps `NaviJSON` captures and protocol notes](https://github.com/lvalen91/CPC200-CCPA_resources/blob/main/documentation/02_Protocol_Reference/usb_protocol.md#media-metadata). This is the best-documented candidate for basic guidance, but SYNC 2 AutoKit compatibility with this exact adapter build has not been verified here. |
| `2024.01.19.1541CAY` | [One A15W reported no `MediaData`](https://github.com/elwinchia/tesla-pi/blob/main/docs/carlink-protocol-notes.md#result-on-our-firmware-2026-12-12-no-mediadata-at-all), including during Apple Maps guidance. |
| `2026.07.31.1733` | [One A15W reported no `NaviJSON`](https://github.com/lvalen91/CPC200-CCPA_resources/issues/3) despite receiving now-playing metadata. A [SYNC 2 Mondeo running `2026.07.31.1733CHYW`](https://github.com/Theralley/ford-sync-2-carplay/blob/main/docs/WIRELESS.md) confirmed main-screen CarPlay, without testing cluster metadata. |

Both Apple Maps and Google Maps have delivered semantic directions in a
[separate SYNC 3.4 integration](https://github.com/eliant-code/sync3-carplay-cluster#tested-on-real-vehicles-not-bench-units).
Apple Maps is the first test for the CPC200-CCPA because the adapter's public
USB captures used it. Those captures show partial updates: a new distance can
arrive before its maneuver. Stock firmware also omits exact roundabout exit
angles.
[Apple distinguishes this metadata path
from cluster video](https://developer.apple.com/videos/play/wwdc2019/252/),
and [Ford says AppLink does not support MyFord Touch](https://www.ford.com/support/how-tos/sync/applink/).

#### Factory repeater interface

**Source for the cluster communication:** the stock Ford SYNC 2 navigation
code, inspected offline in two European firmware images:

- [Ford's official 3.8 EU Langpack 1 update](https://ivsu.binaries.ford.com/swparts/Gen2v38build15128updatepackageEULangpack1Rev2.zip),
  `EA5T-14D544-AD`, build 15128. The inspected core was
  `synciimax.syncii.Retail_Product.sec` (SHA-256
  `1897610722b4fca22f7b0ebd2f4b532e17bf1146f7bb0b22dff009bc45faee7c`).
- [The 3.10 EU Langpack 2 candidate identified in this firmware analysis](https://github.com/Theralley/ford-sync-2-carplay/blob/main/docs/CLOCK-FIRMWARE-ANALYSIS-2026-11-16.md#identity-and-integrity),
  `EA5T-14D544-BA`, build 16180. The inspected core was
  `EA5T-14D544-BA.sec` (SHA-256
  `e7603abf483036a7836901c8f9656ab28e716bc39162e6b10542be71a2e6faff`).
  The linked report identifies the image; the repeater findings came from
  inspecting and emulating its DLLs locally.

`NavPlugin.dll` is the source for the factory call order, maneuver pairs,
distance formatting, and idle clear. `VNISending.dll` provides the
`Navigation_Repeater_Interface` exports and serializes their arguments.
The [repeater import list](../sources/autokit-turbo/vni_proxy/repeater.inc)
records the inspected export names and `NavPlugin` import slots. The bridge
calls Ford's original exports on the head unit. The CarlinKit protocol
reference documents the phone-to-AutoKit input only.

The addresses below are relative to the module image base and match in both
samples.

| Factory output | Observed in the firmware |
| --- | --- |
| Route state | `RouteActive_St` (`VNISending.dll` `0x7C00`) writes internal signal `0x02000174`. The stock caller sends `1` for active and `0` for inactive. |
| Turn arrow and distance to the turn | `NavigationSymbolInfo_St` (`0x8200`) builds a DisplayTP payload starting with `0x22`. It packs the flags, a 16-bit display distance in the configured repeater byte order, another scalar byte, and a count followed by direction/symbol byte pairs. The regular-turn branches in `NavPlugin.dll` (`0x7F4AC` and `0x7F68C`) produce pairs `40 03` for left and `C0 03` for right. |
| Distance to destination | `DistanceToDestination_St` (`0xD044`) writes internal signal `0x02000178` and unit signal `0x02000177`. This is separate from the distance to the turn. |
| Next street | `StreetName_St` (`0x8090`, wide-string overload) sends a DisplayTP payload starting with `0x20`. The caller also has separate current-street and destination exports. |

The stock DisplayTP path is `VNISending.dll` → `VNILib.dll`'s
`VNI_SendDisplayTP` → the VNI General service. `0xC0` is the endpoint passed
to that API. The bridge relies on the stock transport and does not send CAN
frames itself. No 2016 Focus cluster bus capture was used, so the final
on-wire framing and cluster behavior remain unverified. The
[`0x2EE` report for a SYNC 3 Focus RS](https://www.focusrs.org/threads/how-to-display-navi-guidance-from-waze-on-ipc.128362/post-2370799)
was background only and did not supply the maneuver format.

The stock ARM distance formatter and repeater serializer were exercised
offline with the OS calls and vehicle output stubbed. Both builds agreed on
104 route scenarios per build across metric/imperial settings, both byte
orders, range transitions, left/right turns and route start/clear. For example,
the metric code changes from flag `5` at an input of 949 m to flag `1` at
950 m in the normal view. Stock direction/shape generation also produced the
same U-turn, fork, ramp, roundabout and destination pairs on both builds.

The stock `NavPlugin.dll` worker waits up to 3,000 ms per iteration
(`0x82BAC`) and sends `RouteActive_St(0)` when idle (`0x82B30`); repeated idle
clears were reproduced offline on both builds. An independent one-shot
`RouteActive_St(1)` call from AutoKit can therefore be overwritten even when
Ford navigation has no route. The exported `TuxHandleNavStateUpdate` is a
return-only stub; the real cluster update is driven by the internal stock
navigation state handler. A production bridge needs one owner for repeater
output during phone guidance, must give Ford navigation priority, and must
clear the phone state on cancellation, disconnect, or stale data.

#### Repeater ownership

Ford's `VNISending.dll` is a ROM module also used by other Ford features. The
installer registers `S2HNavTrial.dll` as an opt-in FlashExtensions plugin.
After disarming its startup entry, it checks all ten repeater import slots
in the loaded `NavPlugin.dll` against the real stock targets before
redirecting them to the arbiter in the same process. If restoring the
original page protection fails, the trial rolls back the redirects. The
installer does not need a repacked ROM module or a copy of Ford's DLL.

[`libBoxUSB.dll`](../sources/autokit-turbo/boxusb_proxy/nav_bridge.c) reads
USB `MediaData` (`0x2A`, subtype 200) and publishes complete instructions to a
versioned, mutex-protected mailbox. [`S2HNavTrial.dll`](../sources/autokit-turbo/vni_proxy/vni_proxy.c)
reads the mailbox in the `NavPlugin` process and serializes phone redraws
with factory calls through the same stock exports.

The arbiter allows phone output only after observing factory idle, passes
factory activation immediately at the next serialized call, and suppresses
factory idle clears while a valid phone instruction owns the display. It
resends that instruction every second and clears it after cancellation,
disconnect, or 2.5 seconds without guidance updates.

AutoKit accepts a distance and maneuver in the same packet or the observed
CarPlay split order. It holds a distance-only packet for 200 ms in case a
maneuver follows. If none arrives, a plausible countdown updates the distance
and keeps the current arrow or roundabout label. The distance may stay the
same or decrease by up to 60 m/s plus 20 m of tolerance, based on the time
since the previous accepted distance and capped at a 2.5-second interval.
An increase or a larger drop clears the old instruction after the grace
period unless a matching maneuver arrives. Distance-only packets carry no
maneuver ID, so a late or lost maneuver can still leave the previous
instruction paired with a plausible distance.

An accepted countdown renews the instruction. Without a matched pair or
accepted countdown for 15 seconds, it expires even if route-status packets
continue. Generic ramps without a direction and Android Auto guidance are
omitted.

For roundabouts, the stock adapter gives an exit number without usable geometry.
The bridge sends `Roundabout - Exit N` through the next-street text field and
keeps the normal distance countdown. It takes the number from
`NaviRoundaboutExit` or the numbered CarPlay maneuver type; a generic
roundabout with no usable number shows `Roundabout`. The symbol message
contains zero arrow pairs. Whether the Focus cluster clears the old arrow
and displays the text and distance together still needs an in-car check.
Update both `libBoxUSB.dll` and `S2HNavTrial.dll` via the installer so the
publisher and reader use the same mailbox version.

#### Offline verification

| Check | Result |
| --- | --- |
| Native formatter and serializer | Stock ARM routines agreed on 104 scenarios per image, including range boundaries, metric/imperial modes, both repeater byte orders, and route start/clear. Both images also serialized `Roundabout - Exit 19` in the street field and a changing turn distance with zero arrow pairs, then restored a regular arrow for the next turn. |
| Publisher and instruction handling | Host tests covered fragmented USB packets past the diagnostic preview, same-packet and split instructions, countdown timing and plausibility, roundabout label selection, rejection of unmatched/unsupported turns, cancellation, disconnect, and freshness. |
| Startup and WinCE extension | In both firmware images, emulation checked the Desktop loader's disabled flag and its handling of a missing DLL, missing export, and null UI object. The trial left the imports untouched before the desktop and fresh guidance were ready or if registry persistence failed. It redirected ten matched imports, rolled them back on a page-protection failure, and passed factory takeover, redraw, and release checks. OS calls and vehicle output were stubbed. |
| Installer and recovery | The manifest leaves the trial off by default, disables legacy startup, and has revert actions for both builds of the plugin. Packaged binaries matched the ARM builds. Host checks covered the recovery action with active or missing entries, denied registry writes, failed flushes, and a read-only USB stick. |
| Head unit and cluster | No in-car test yet. Plugin loading, display transport, cluster rendering, and Google Maps route metadata still need confirmation. |

The host and ARM emulation results are from local probes. The WinCE builds
and installer layout can be reproduced with the repository scripts.
The [countdown regression test](../sources/autokit-turbo/common/tests/cluster_nav_countdown.c)
can be compiled on a host with `common/cluster_nav.c` and `common/cluster_nav_json.c`.

To rebuild just the two WinCE DLLs with CEGCC on `PATH`:

```sh
bash sources/autokit-turbo/boxusb_proxy/build.sh
bash sources/autokit-turbo/vni_proxy/build.sh --extension
```

The standalone [`vni_proxy`](../sources/autokit-turbo/vni_proxy) generator
still builds the 231-export proxy for offline comparison using
`bash sources/autokit-turbo/vni_proxy/build.sh /path/to/stock/VNISending.dll`.
The installed extension is built with `--extension` and needs no stock DLL at
build time.

### Adapter log

**Car Auto Settings > Adapter log to USB stick** (off by default).

While it is on, libBoxUSB turns on the dongle's own file log (`/etc/log_file` on the dongle). That takes effect from the dongle's next boot. 30 s after the first video, libBoxUSB fetches the log and saves it as `akdongle-<date>-<time>-<n>.log` at the root of the stick (`boxusb_proxy/dongle.c`).

### akpre.exe

| File          | Kind   | Effect                              |
| ------------- | ------ | ----------------------------------- |
| `noprelaunch` | marker | Don't start AutoKit hidden at boot. |

### avcodec-56.dll

| File    | Kind   | Effect                                                                   |
| ------- | ------ | ------------------------------------------------------------------------ |
| `nocsc` | marker | Leaves the video overlay's black level as Ford's display driver sets it. |

### pixel.dll

| File          | Kind   | Effect                                                                                                                                                                                                                                         |
| ------------- | ------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `akdebug.cfg` | text   | Written by the `debug_logging` unit: `auto` (UTF-16), i.e. the log goes to the root of the stick in any port (the one with a `sync2hacks` folder first), and moves there if one is plugged in after AutoKit started; a folder path also works. |
| `ddhook`      | marker | akdiag also wraps DirectDraw surfaces for per-blit stats. Heavy; off by default.                                                                                                                                                               |

## Crash recovery

`akbtn_loading` is written just before loading the kernel driver, deleted after. It only survives if the load took SYNC down, so on the next boot akboost sees it and refuses to retry.
Simply delete it or reinstall to re-arm the mechanism.
