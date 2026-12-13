# WAP610N Modern WebUI Source

Modular source tree for the single-page WebUI embedded at `rootfs-star/root/mtlk/web/index.html`.

## Layout

- `template.html` — HTML shell with `/*__WEBUI_CSS__*/` and `/*__WEBUI_JS__*/` placeholders
- `style.css` — Inline stylesheet
- `js/01-core.js` — Global state, HTTP/API helpers, validators, modal/busy loop, live sync
- `js/02-status-quick.js` — Status dashboard & Quick Setup wizard
- `js/03-network.js` — Bridge IP setup & DHCP server / static leases
- `js/04-wireless.js` — Radio/security, advanced Wi-Fi, RF tuning, MAC ACL, WPS, WMM & Site Survey
- `js/05-routing-firewall.js` — Static routes, 802.1Q VLANs, tc QoS, DDNS, Router/WAN mode & SPI Firewall
- `js/06-system.js` — Diagnostics, syslog, admin/remote/SSH-J, clock/TZ/guards, watchdog, backup & firmware flash
- `js/07-app.js` — Tab router, navigation, dirty-state tracking & polling bootstrap

## Edit & Rebuild Workflow

Edit files under `webui/` (do not hand-edit `rootfs-star/root/mtlk/web/index.html`), then rebuild and verify:

```sh
./devscripts/build-webui.sh          # Assemble rootfs-star/root/mtlk/web/index.html
./devscripts/build-webui.sh --check  # Verify bundle is in sync with webui/ (CI / pre-commit)
```
