#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "dhcpserver/dhcpserver.h"  // dhcps_offer_t / OFFER_DNS: make the setup network hand out our DNS
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "lwip/sockets.h"
// CHANGED 2026-12-15 (ShackBoard): removed adsb.h, cal_dav_esp.h, map.h, pois.h, ui.h, wxmap.h, the flight
// radar and family calendar modules, which are not part of this firmware. Backup: backups/net-20261215.c
#include "settings.h"
#include "version.h"
#include "feeds.h"   // ADDED 2026-12-15: /status reports what the board last fetched
#include "grey.h"    // ADDED 2026-12-15: the settings page shows the grid worked out from the location

// Sent with every request. PSK Reporter and NWS both ask for contact details here.
// CHANGED 2026-12-16 (public release): built from this board's own callsign, so every board identifies
// its own operator (it used to send the author's contact details from every board). Settings changes restart the board.
static char s_ua[64];
static const char *net_user_agent(void) {
  if (!s_ua[0]) {
    if (g_cfg.callsign[0]) snprintf(s_ua, sizeof s_ua, "ShackBoard/" SHACKBOARD_VERSION " (%s)", g_cfg.callsign);
    else snprintf(s_ua, sizeof s_ua, "ShackBoard/" SHACKBOARD_VERSION " (callsign not set)");
  }
  return s_ua;
}
#define NET_USER_AGENT net_user_agent()

static const char *TAG = "net";

// The setup network's own address. ESP-IDF's default (192.168.4.1) is also a common home
// router address; if they match, the board mistakes the router for itself while both
// networks are up. 172.30.x.x is essentially never used by home routers.
static const uint8_t AP_IP[4] = {172, 30, 0, 1};

// Wi-Fi supervision. Reacting to events alone left a dead end: joined to the router but
// never given an address (DHCP stuck) produces no "disconnected" event, so nothing ever
// opened the setup network. A supervisor now checks the actual state every second.
#define NO_IP_REJOIN_MS (30 * 1000)          // joined but no address this long: rejoin fresh
#define SETUP_AFTER_MS (45 * 1000)           // offline this long, for any reason: open the setup network
#define OFFLINE_RESTART_MS (15 * 60 * 1000)  // offline this long, nobody on the setup network: restart

enum { ACT_START_AP = 1, ACT_REJOIN = 2, ACT_RESTART = 4 };
typedef struct {
  bool online;          // have an IP address
  bool joined;          // associated with the router
  bool ap;              // setup network running
  int ap_clients;       // phones/laptops on the setup network
  int64_t offline_ms;   // when we last went offline (or booted)
  int64_t joined_ms;    // when we last associated
  int64_t rejoin_ms;    // when we last forced a rejoin
} wifi_state_t;

// Pure decision logic (tested on the host): what to do now, given the state.
static int wifi_decide(const wifi_state_t *st, int64_t now) {
  if (st->online) return 0;
  int act = 0;
  if (st->joined && now - st->joined_ms > NO_IP_REJOIN_MS && now - st->rejoin_ms > NO_IP_REJOIN_MS) act |= ACT_REJOIN;
  if (!st->ap && now - st->offline_ms > SETUP_AFTER_MS) act |= ACT_START_AP;
  if (st->ap_clients == 0 && now - st->offline_ms > OFFLINE_RESTART_MS) act |= ACT_RESTART;
  return act;
}

static wifi_state_t s_ws;

static volatile bool s_online, s_ap, s_reconnect_due;
static char s_ip[16] = "", s_ap_name[24];
static esp_netif_t *s_sta_if;

// ---------------------------------------------------------------- Wi-Fi

static void start_ap(void) {
  if (s_ap) return;
  wifi_config_t ap = {.ap = {.channel = 1, .max_connection = 4, .authmode = WIFI_AUTH_OPEN}};
  strcpy((char *)ap.ap.ssid, s_ap_name);
  ap.ap.ssid_len = strlen(s_ap_name);
  esp_wifi_set_mode(g_cfg.ssid[0] ? WIFI_MODE_APSTA : WIFI_MODE_AP);
  esp_wifi_set_config(WIFI_IF_AP, &ap);
  s_ap = s_ws.ap = true;
  ESP_LOGI(TAG, "setup hotspot '%s' at " NET_SETUP_IP, s_ap_name);
}

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
    s_ws.joined = true;
    s_ws.joined_ms = now_ms();
    ESP_LOGI(TAG, "joined %s, waiting for an address", g_cfg.ssid);
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    wifi_event_sta_disconnected_t *e = data;
    if (s_online || s_ws.joined) s_ws.offline_ms = now_ms();
    s_online = s_ws.online = s_ws.joined = false;
    ESP_LOGW(TAG, "Wi-Fi disconnected, reason %d", e ? e->reason : -1);
    s_reconnect_due = true;  // the supervisor reconnects, so this event loop never blocks
  } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
    s_online = s_ws.online = false;  // still joined, but the address is gone (e.g. lease not renewed)
    s_ws.offline_ms = now_ms();
    ESP_LOGW(TAG, "lost the IP address");
  } else if (base == WIFI_EVENT && (id == WIFI_EVENT_AP_STACONNECTED || id == WIFI_EVENT_AP_STADISCONNECTED)) {
    wifi_sta_list_t l;
    s_ws.ap_clients = esp_wifi_ap_get_sta_list(&l) == ESP_OK ? l.num : 0;
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *e = data;
    snprintf(s_ip, sizeof s_ip, IPSTR, IP2STR(&e->ip_info.ip));
    s_online = s_ws.online = true;
    if (s_ap) {  // home network works again; close the hotspot
      esp_wifi_set_mode(WIFI_MODE_STA);
      s_ap = s_ws.ap = false;
      s_ws.ap_clients = 0;
    }
    ESP_LOGI(TAG, "online at %s", s_ip);
  }
}

// Checks the real state once a second and acts: rejoin, open the setup network, or restart.
static void supervisor_task(void *arg) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (!settings_configured()) continue;  // first-time setup: the setup network is already up
    int64_t now = now_ms();
    if (s_reconnect_due) {
      s_reconnect_due = false;
      esp_wifi_connect();
    }
    s_ws.ap = s_ap;
    int act = wifi_decide(&s_ws, now);
    if (act & ACT_REJOIN) {
      ESP_LOGW(TAG, "joined but no address after %d s: rejoining", NO_IP_REJOIN_MS / 1000);
      s_ws.rejoin_ms = now;
      esp_wifi_disconnect();  // the disconnect event then triggers a fresh connect
    }
    if (act & ACT_START_AP) {
      ESP_LOGW(TAG, "offline for %d s: opening the setup network", SETUP_AFTER_MS / 1000);
      start_ap();
    }
    if (act & ACT_RESTART) {
      ESP_LOGE(TAG, "offline for %d minutes: restarting", OFFLINE_RESTART_MS / 60000);
      vTaskDelay(pdMS_TO_TICKS(200));
      esp_restart();
    }
  }
}

// Captive portal: answer every DNS query with our own address, so phones and
// laptops that join the hotspot pop up the settings page by themselves.
// Turns the query in buf (n bytes, room for 16 more) into a reply; returns its length or -1.
static int dns_answer(uint8_t *buf, int n) {
  if (n < 12) return -1;
  // Keep only the header and the question: modern clients append an EDNS
  // record, and echoing it back would misalign our answer.
  int q = 12;
  while (q < n && buf[q]) q += buf[q] + 1;  // skip the name's labels
  q += 5;                                   // zero byte, type, class
  if (q > n) return -1;
  buf[2] = 0x81;  // response, recursion desired
  buf[3] = 0x80;  // recursion available, no error
  buf[4] = 0, buf[5] = 1;  // one question
  buf[6] = 0, buf[7] = 1;  // one answer
  buf[8] = buf[9] = buf[10] = buf[11] = 0;
  static const uint8_t ans[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4};
  memcpy(buf + q, ans, sizeof ans);
  memcpy(buf + q + sizeof ans, AP_IP, 4);  // every name resolves to us
  return q + sizeof ans + 4;
}

static void dns_task(void *arg) {
  int sock = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
  bind(sock, (struct sockaddr *)&addr, sizeof addr);
  uint8_t buf[512];
  for (;;) {
    struct sockaddr_in from;
    socklen_t fl = sizeof from;
    int n = recvfrom(sock, buf, sizeof buf - 16, 0, (struct sockaddr *)&from, &fl);
    if (!s_ap) continue;
    n = dns_answer(buf, n);
    if (n > 0) sendto(sock, buf, n, 0, (struct sockaddr *)&from, fl);
  }
}

// ---------------------------------------------------------------- settings page

static void html_esc(char *dst, size_t n, const char *s) {
  size_t o = 0;
  for (; *s && o + 7 < n; s++) {
    if (*s == '"') o += sprintf(dst + o, "&quot;");
    else if (*s == '<') o += sprintf(dst + o, "&lt;");
    else if (*s == '&') o += sprintf(dst + o, "&amp;");
    else dst[o++] = *s;
  }
  dst[o] = 0;
}

// REMOVED 2026-12-15 (ShackBoard): the flight radar's settings page, which was already switched off
// (PLANE_RADAR_BUILD). It is in backups/net-20261215.c.

static void url_decode(char *s) {
  char *o = s;
  for (; *s; s++) {
    if (*s == '+') *o++ = ' ';
    else if (*s == '%' && s[1] && s[2]) {
      char h[3] = {s[1], s[2], 0};
      *o++ = (char)strtol(h, NULL, 16);
      s += 2;
    } else *o++ = *s;
  }
  *o = 0;
}

static bool field(const char *body, const char *key, char *out, size_t n) {
  if (httpd_query_key_value(body, key, out, n) != ESP_OK) return false;
  url_decode(out);
  return true;
}

static void restart_task(void *arg) {
  vTaskDelay(pdMS_TO_TICKS(1500));
  esp_restart();
}

// CHANGED 2026-12-15 (ShackBoard): was the Family Board page with its calendar box. Same fields, calendar gone.
// Callsign and grid arrive with the Round 5 settings step.
static esp_err_t page_get(httpd_req_t *req) {
  char *p = heap_caps_malloc(5000, MALLOC_CAP_SPIRAM);
  if (!p) return ESP_FAIL;
  char ssid[100], tz[100], place[100];
  html_esc(ssid, sizeof ssid, g_cfg.ssid);
  html_esc(tz, sizeof tz, g_cfg.tz);
  html_esc(place, sizeof place, g_cfg.place);
  char call[40], grid[40], auto_grid[8] = "?";   // ADDED 2026-12-15
  html_esc(call, sizeof call, g_cfg.callsign);
  html_esc(grid, sizeof grid, g_cfg.grid);
  grey_locator(g_cfg.lat, g_cfg.lon, auto_grid);
  int n = snprintf(p, 5000,
      "<!doctype html><html><head><meta name=viewport content='width=device-width'><title>ShackBoard</title>"
      "<style>body{font:16px sans-serif;background:#10161c;color:#e6edf3;max-width:560px;margin:auto;padding:12px}"
      "label{display:block;margin-top:12px}input,select{width:100%%;box-sizing:border-box;padding:8px;"
      "background:#1c2530;color:#e6edf3;border:1px solid #3a4756;border-radius:6px}"
      "input[type=checkbox]{width:auto}button{margin-top:16px;padding:10px 18px;font-size:16px}"
      "small{color:#8b98a5}h2{margin-top:28px}a{color:#7fb6ff}</style></head><body>"
      "<h1>ShackBoard</h1><small>Firmware " SHACKBOARD_VERSION "</small>"
      "<form method=post action=/save>"
      // ADDED 2026-12-15 (Round 5 step 2): the station
      "<h2>Station</h2><label>Callsign<input name=call value=\"%s\" maxlength=11 placeholder=\"Your callsign\"></label>"
      "<label>Grid <small>(4 or 6 characters; leave blank to work it out from the location: %s)</small>"
      "<input name=grid value=\"%s\" maxlength=6 placeholder=\"%s\"></label>"
      "<small>PSK Reporter is always asked about the first 4 characters.</small>"
      "<h2>Wi-Fi</h2><label>Network name<input name=ssid value=\"%s\" required></label>"
      "<label>Password <small>(leave blank to keep the current one)</small><input name=pass type=password></label>"
      "<h2>Location</h2><label>Latitude<input name=lat value=\"%.5f\"></label>"
      "<label>Longitude<input name=lon value=\"%.5f\"></label>"
      "<small>Used for the weather, NWS alerts and the greyline.</small>"
      "<label>Place name <small>(shown in the header)</small><input name=place value=\"%s\"></label>"
      "<label>Time zone <small>(POSIX format, for the board's own clock)</small><input name=tz list=tzs value=\"%s\"></label><datalist id=tzs>"
      "<option value='PST8PDT,M3.2.0,M11.1.0'>US Pacific<option value='MST7MDT,M3.2.0,M11.1.0'>US Mountain"
      "<option value='CST6CDT,M3.2.0,M11.1.0'>US Central<option value='EST5EDT,M3.2.0,M11.1.0'>US Eastern"
      "<option value='UTC0'>UTC</datalist>"
      "<h2>Display</h2><label>Brightness (5-100)<input name=bright type=number min=5 max=100 value=%d></label>"
      "<label><input type=checkbox name=daily%s> Restart every day at 4 AM <small>(keeps an always-on display fresh)</small></label>"
      "<button>Save and restart</button></form>"
      "<h2>Firmware update</h2><input type=file id=fw accept=.bin><button onclick=up()>Upload</button>"
      "<p id=st></p><script>function up(){var f=document.getElementById('fw').files[0];if(!f)return;"
      "var s=document.getElementById('st');s.textContent='Uploading...';fetch('/ota',{method:'POST',body:f})"
      ".then(r=>r.text()).then(t=>s.textContent=t).catch(e=>s.textContent='Failed: '+e)}</script>"
      "</body></html>",
      call, auto_grid, grid, auto_grid,   // ADDED 2026-12-15
      ssid, g_cfg.lat, g_cfg.lon, place, tz, g_cfg.brightness, g_cfg.daily_restart ? " checked" : "");
  httpd_resp_set_type(req, "text/html");
  httpd_resp_send(req, p, n);
  free(p);
  return ESP_OK;
}

static esp_err_t page_save(httpd_req_t *req) {
  int len = req->content_len;
  if (len <= 0 || len > 2048) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad form");
  char *body = calloc(1, len + 1), v[200];
  for (int got = 0; got < len;) {
    int r = httpd_req_recv(req, body + got, len - got);
    if (r <= 0) { free(body); return ESP_FAIL; }
    got += r;
  }
  if (field(body, "ssid", v, sizeof v)) strlcpy(g_cfg.ssid, v, sizeof g_cfg.ssid);
  if (field(body, "pass", v, sizeof v) && v[0]) strlcpy(g_cfg.pass, v, sizeof g_cfg.pass);
  if (field(body, "lat", v, sizeof v)) g_cfg.lat = strtof(v, NULL);
  if (field(body, "lon", v, sizeof v)) g_cfg.lon = strtof(v, NULL);
  if (field(body, "tz", v, sizeof v) && v[0]) strlcpy(g_cfg.tz, v, sizeof g_cfg.tz);
  if (field(body, "zoom", v, sizeof v)) g_cfg.zoom = atoi(v);
  if (field(body, "style", v, sizeof v)) g_cfg.style = atoi(v);
  if (field(body, "wx", v, sizeof v)) g_cfg.wx = atoi(v);
  if (field(body, "bright", v, sizeof v)) g_cfg.brightness = atoi(v);
  if (field(body, "stadia", v, sizeof v)) strlcpy(g_cfg.stadia, v, sizeof g_cfg.stadia);
  if (field(body, "gov", v, sizeof v)) strlcpy(g_cfg.gov, v, sizeof g_cfg.gov);
  if (field(body, "place", v, sizeof v)) strlcpy(g_cfg.place, v, sizeof g_cfg.place);
  // ADDED 2026-12-15: callsign and grid, tidied. Something that is not a callsign or a locator is ignored
  // and the saved one kept; a blank grid means "work it out from the location".
  if (field(body, "call", v, sizeof v)) {
    char c[sizeof g_cfg.callsign];
    if (settings_clean_callsign(v, c, sizeof c)) strlcpy(g_cfg.callsign, c, sizeof g_cfg.callsign);
  }
  if (field(body, "grid", v, sizeof v)) {
    char g[sizeof g_cfg.grid];
    if (!v[0]) g_cfg.grid[0] = 0;
    else if (settings_clean_grid(v, g, sizeof g)) strlcpy(g_cfg.grid, g, sizeof g_cfg.grid);
  }
  if (field(body, "trails", v, sizeof v)) {
    int t = atoi(v);
    g_cfg.crumbs = t >= 1;      // gold path on the tapped aircraft
    g_cfg.trails_all = t == 2;  // plus dots behind everything
  }
  g_cfg.ground = field(body, "ground", v, sizeof v);
  g_cfg.daily_restart = field(body, "daily", v, sizeof v);
  free(body);
  settings_save();
  httpd_resp_sendstr(req, "<html><body style='font:18px sans-serif'>Saved. ShackBoard is restarting; "
                          "its new address will show on the screen.</body></html>");
  xTaskCreate(restart_task, "rst", 2048, NULL, 5, NULL);
  return ESP_OK;
}

// REMOVED 2026-12-15 (ShackBoard): the calendar settings page (/calendar). It is in backups/net-20261215.c.

static esp_err_t page_ota(httpd_req_t *req) {
  const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
  esp_ota_handle_t ota;
  if (!part || esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no update partition");
  char *buf = heap_caps_malloc(4096, MALLOC_CAP_INTERNAL);
  int left = req->content_len;
  esp_err_t err = buf ? ESP_OK : ESP_ERR_NO_MEM;
  while (left > 0 && err == ESP_OK) {
    int r = httpd_req_recv(req, buf, left < 4096 ? left : 4096);
    if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (r <= 0) { err = ESP_FAIL; break; }
    err = esp_ota_write(ota, buf, r);
    left -= r;
  }
  free(buf);
  if (err == ESP_OK) err = esp_ota_end(ota);
  else esp_ota_abort(ota);
  if (err == ESP_OK) err = esp_ota_set_boot_partition(part);
  if (err != ESP_OK) return httpd_resp_sendstr(req, "Update failed. The current firmware is still installed.");
  httpd_resp_sendstr(req, "Update installed. Restarting...");
  xTaskCreate(restart_task, "rst", 2048, NULL, 5, NULL);
  return ESP_OK;
}

static esp_err_t page_status(httpd_req_t *req) {
  const size_t CAP = 3072;   // CHANGED 2026-12-15: was char b[900] on the stack; now room for the feeds, in PSRAM
  char *b = heap_caps_malloc(CAP, MALLOC_CAP_SPIRAM);
  if (!b) return ESP_FAIL;
  int n = snprintf(b, CAP,
                   "{\"uptime_s\":%lld,\"internal_free\":%u,\"internal_min_free\":%u,\"internal_largest\":%u,"
                   "\"psram_free\":%u,\"psram_min_free\":%u,\"online\":%d,",
                   (long long)(esp_timer_get_time() / 1000000), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                   (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                   (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                   (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                   (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM), s_online);
  n += snprintf(b + n, CAP - n, "\"version\":\"" SHACKBOARD_VERSION "\",");   // CHANGED 2026-12-15: was calendar/aircraft stats
  feeds_status_json(b + n, CAP - n);   // ADDED 2026-12-15: what the board last fetched, ending with the closing brace
  httpd_resp_set_type(req, "application/json");
  esp_err_t r = httpd_resp_sendstr(req, b);
  free(b);
  return r;
}

// Unknown URLs (including OS captive-portal probes) go to the settings page.
static esp_err_t redirect(httpd_req_t *req, httpd_err_code_t e) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "/");
  return httpd_resp_send(req, NULL, 0);
}

static void start_web(void) {
  httpd_handle_t h;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 6144;
  c.lru_purge_enable = true;
  if (httpd_start(&h, &c) != ESP_OK) return;
  httpd_uri_t u[] = {
      {.uri = "/", .method = HTTP_GET, .handler = page_get},
      {.uri = "/save", .method = HTTP_POST, .handler = page_save},
      {.uri = "/ota", .method = HTTP_POST, .handler = page_ota},
      {.uri = "/status", .method = HTTP_GET, .handler = page_status},
  };
  for (size_t i = 0; i < sizeof u / sizeof u[0]; i++) httpd_register_uri_handler(h, &u[i]);
  httpd_register_err_handler(h, HTTPD_404_NOT_FOUND, redirect);
}

// ---------------------------------------------------------------- public

void net_start(void) {
  setenv("TZ", g_cfg.tz, 1);
  tzset();
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  snprintf(s_ap_name, sizeof s_ap_name, "ShackBoard-%02X%02X", mac[4], mac[5]);   // CHANGED 2026-12-15

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  s_sta_if = esp_netif_create_default_wifi_sta();
  esp_netif_t *ap_if = esp_netif_create_default_wifi_ap();
  esp_netif_dhcps_stop(ap_if);  // give the setup network its own address, and make it the phones' DNS
  esp_netif_ip_info_t ipi = {0};
  IP4_ADDR(&ipi.ip, AP_IP[0], AP_IP[1], AP_IP[2], AP_IP[3]);
  IP4_ADDR(&ipi.gw, AP_IP[0], AP_IP[1], AP_IP[2], AP_IP[3]);
  IP4_ADDR(&ipi.netmask, 255, 255, 255, 0);
  esp_netif_set_ip_info(ap_if, &ipi);
  esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4};
  dns.ip.u_addr.ip4.addr = ipi.ip.addr;
  esp_netif_set_dns_info(ap_if, ESP_NETIF_DNS_MAIN, &dns);
  dhcps_offer_t offer_dns = OFFER_DNS;
  esp_netif_dhcps_option(ap_if, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer_dns, sizeof offer_dns);
  esp_netif_dhcps_start(ap_if);
  wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&wc));
  esp_wifi_set_storage(WIFI_STORAGE_RAM);  // credentials live in our own settings blob
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, on_event, NULL);
  s_ws.offline_ms = now_ms();  // we start out offline

  if (settings_configured()) {
    wifi_config_t sta = {0};
    strlcpy((char *)sta.sta.ssid, g_cfg.ssid, sizeof sta.sta.ssid);
    strlcpy((char *)sta.sta.password, g_cfg.pass, sizeof sta.sta.password);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sta);
  } else {
    start_ap();
  }
  ESP_ERROR_CHECK(esp_wifi_start());
  xTaskCreate(dns_task, "dns", 3072, NULL, 3, NULL);
  xTaskCreate(supervisor_task, "wifisup", 3072, NULL, 4, NULL);
  start_web();

  esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
  esp_netif_sntp_init(&sc);
}

bool net_online(void) { return s_online; }
bool net_setup_mode(void) { return s_ap; }
const char *net_ip(void) { return s_ap && !s_online ? NET_SETUP_IP : s_ip; }
const char *net_ap_name(void) { return s_ap_name; }

// Send the request on h (connecting if needed) and read the whole body into a PSRAM
// buffer. Returns length, -status for an HTTP error, or -1 if the connection failed.
// *complete: the body was read to its end (only then can the connection be reused).
static int fetch_on(esp_http_client_handle_t h, char **out, size_t max, bool *complete) {
  *out = NULL;
  *complete = false;
  if (esp_http_client_open(h, 0) != ESP_OK) return -1;
  int64_t cl = esp_http_client_fetch_headers(h);
  if (cl < 0) return -1;
  int status = esp_http_client_get_status_code(h);
  size_t cap = (status == 200 && cl > 0 && (size_t)cl < max) ? (size_t)cl + 1 : 32 * 1024;
  char *buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  size_t used = 0;
  while (buf) {
    if (used + 1 >= cap) {
      if (cap >= max) break;
      size_t ncap = cap * 2 > max ? max : cap * 2;
      char *nb = heap_caps_realloc(buf, ncap, MALLOC_CAP_SPIRAM);
      if (!nb) break;
      buf = nb;
      cap = ncap;
    }
    int r = esp_http_client_read(h, buf + used, cap - 1 - used);
    if (r <= 0) break;
    used += r;
  }
  *complete = esp_http_client_is_complete_data_received(h);
  if (!buf) return -1;
  buf[used] = 0;
  if (status != 200) {  // error bodies are read (to keep the connection usable) but not returned
    free(buf);
    return -status;
  }
  *out = buf;
  return (int)used;
}

static esp_http_client_handle_t new_client(const char *url, bool keep) {
  esp_http_client_config_t c = {
      .url = url,
      .crt_bundle_attach = esp_crt_bundle_attach,
      // A kept-open connection can be silently dropped by a router along the way; don't wait
      // long on it before reconnecting (a long wait looks like planes lagging on screen).
      .timeout_ms = keep ? 6000 : 15000,
      .buffer_size = 2048,
      .buffer_size_tx = 1024,
      .keep_alive_enable = keep,
      .user_agent = NET_USER_AGENT,   // CHANGED 2026-12-15
  };
  return esp_http_client_init(&c);
}

int net_get(const char *url, char **out, size_t max) {
  *out = NULL;
  esp_http_client_handle_t h = new_client(url, false);
  if (!h) return -1;
  bool complete;
  int n = fetch_on(h, out, max, &complete);
  esp_http_client_close(h);
  esp_http_client_cleanup(h);
  return n;
}

int net_get_keep(net_conn_t *c, const char *url, char **out, size_t max) {
  *out = NULL;
  // One connection per host: a different host means a different connection.
  const char *hs = strstr(url, "://"), *he;
  hs = hs ? hs + 3 : url;
  he = strchr(hs, '/');
  size_t hl = he ? (size_t)(he - hs) : strlen(hs);
  if (c->h && (hl >= sizeof c->host || strncmp(c->host, hs, hl) || c->host[hl])) net_conn_close(c);
  bool fresh = !c->h;
  if (!c->h) {
    c->h = new_client(url, true);
    if (!c->h) return -1;
    snprintf(c->host, sizeof c->host, "%.*s", (int)hl, hs);
  } else {
    esp_http_client_set_url(c->h, url);
  }
  bool complete;
  int n = fetch_on(c->h, out, max, &complete);
  if (n == -1 && !fresh) {  // the server closed our idle connection: one retry on a new one
    esp_http_client_close(c->h);
    n = fetch_on(c->h, out, max, &complete);
  }
  if (n == -1 || !complete) esp_http_client_close(c->h);  // unusable now; reconnect next time
  if (n == -1) net_conn_close(c);
  return n;
}

void net_conn_close(net_conn_t *c) {
  if (!c->h) return;
  esp_http_client_close(c->h);
  esp_http_client_cleanup(c->h);
  c->h = NULL;
  c->host[0] = 0;
}

int net_stream(const char *url, int (*cb)(const char *chunk, int len, void *ctx), void *ctx) {
  esp_http_client_config_t c = {
      .url = url,
      .crt_bundle_attach = esp_crt_bundle_attach,
      .timeout_ms = 20000,
      .buffer_size = 2048,
      .buffer_size_tx = 1024,
      .user_agent = NET_USER_AGENT,   // CHANGED 2026-12-15
  };
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return -1;
  int total = -1;
  char *buf = heap_caps_malloc(2048, MALLOC_CAP_SPIRAM);
  if (buf && esp_http_client_open(h, 0) == ESP_OK) {
    esp_http_client_fetch_headers(h);
    int status = esp_http_client_get_status_code(h);
    if (status == 200) {
      total = 0;
      for (;;) {
        int r = esp_http_client_read(h, buf, 2048);
        if (r < 0) { total = -1; break; }
        if (r == 0) {  // end of body, or the connection dropped: a truncated file must not count
          if (!esp_http_client_is_complete_data_received(h)) total = -1;
          break;
        }
        total += r;
        if (cb(buf, r, ctx)) break;   // CHANGED 2026-12-15: the reader has what it needs, so hang up early
      }
    } else {
      total = -status;
    }
  }
  free(buf);
  esp_http_client_close(h);
  esp_http_client_cleanup(h);
  return total;
}
