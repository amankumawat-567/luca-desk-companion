#include "time/wifi_time.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "link/link.h"
#include "link/wifi.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "sound/music.h"

static const char *TAG = "luca-wifi";

#define SETUP_TIMEOUT_MS (5 * 60 * 1000)
#define CHECK_EVERY_MS (24 * 60 * 60 * 1000)
#define RETRY_EVERY_MS (60 * 60 * 1000)
// pdMS_TO_TICKS overflows after 71 minutes: a day came out as 8 minutes.
#define LONG_MS_TO_TICKS(ms) ((TickType_t)((uint64_t)(ms) * configTICK_RATE_HZ / 1000))
#define TIME_TIMEOUT_MS 20000
#define MAX_NETWORKS 16
#define FORM_MAX 1024
#define LOST_WAIT_MAX_MS 30000

typedef struct {
  char ssid[33], pass[64], tz[64];
} network_t;

typedef enum { CMD_SETUP, CMD_STOP, CMD_SAVED, CMD_LOOK } cmd_t;  // look: something changed, see what to do

extern const char setup_html_start[] asm("_binary_setup_html_start");
extern const char setup_html_end[] asm("_binary_setup_html_end");
extern const uint8_t places_start[] asm("_binary_places_bin_start");

static QueueHandle_t s_cmds;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static wifi_time_status_t s_status;
static network_t s_net;      // the one in use
static network_t s_entered;  // just typed in on the phone
static char s_networks[MAX_NETWORKS][33];
static int s_network_count;
static volatile bool s_stay;  // the helper needs the network

wifi_time_status_t wifi_time_status(void) {
  portENTER_CRITICAL(&s_lock);
  wifi_time_status_t s = s_status;
  portEXIT_CRITICAL(&s_lock);
  return s;
}

static void set_state(wifi_time_state_t state, const char *ssid, const char *problem) {
  portENTER_CRITICAL(&s_lock);
  s_status.state = state;
  s_status.problem = problem;
  if (ssid) strlcpy(s_status.ssid, ssid, sizeof(s_status.ssid));
  portEXIT_CRITICAL(&s_lock);
}

// ---------------------------------------------------------------------------
// Saved network and time zone
// ---------------------------------------------------------------------------
static void load_network(void) {
  nvs_handle_t h;
  if (nvs_open("luca-wifi", NVS_READONLY, &h) != ESP_OK) return;
  size_t a = sizeof(s_net.ssid), b = sizeof(s_net.pass), c = sizeof(s_net.tz);
  if (nvs_get_str(h, "ssid", s_net.ssid, &a) != ESP_OK || nvs_get_str(h, "pass", s_net.pass, &b) != ESP_OK ||
      nvs_get_str(h, "tz", s_net.tz, &c) != ESP_OK) {
    memset(&s_net, 0, sizeof(s_net));
  }
  nvs_close(h);
}

static void load_town(void) {
  nvs_handle_t h;
  if (nvs_open("luca-wifi", NVS_READONLY, &h) != ESP_OK) return;
  size_t size = sizeof(s_status.town);
  if (nvs_get_str(h, "town", s_status.town, &size) != ESP_OK) s_status.town[0] = 0;
  nvs_close(h);
}

static void save_town(const char *town) {
  portENTER_CRITICAL(&s_lock);
  strlcpy(s_status.town, town, sizeof(s_status.town));
  portEXIT_CRITICAL(&s_lock);
  nvs_handle_t h;
  if (nvs_open("luca-wifi", NVS_READWRITE, &h) != ESP_OK) return;
  if (nvs_set_str(h, "town", town) != ESP_OK || nvs_commit(h) != ESP_OK) ESP_LOGW(TAG, "couldn't save the town");
  nvs_close(h);
}

static void save_network(const network_t *n) {
  nvs_handle_t h;
  if (nvs_open("luca-wifi", NVS_READWRITE, &h) != ESP_OK) return;
  esp_err_t err = nvs_set_str(h, "ssid", n->ssid);
  if (err == ESP_OK) err = nvs_set_str(h, "pass", n->pass);
  if (err == ESP_OK) err = nvs_set_str(h, "tz", n->tz);
  if (err == ESP_OK) err = nvs_commit(h);
  nvs_close(h);
  if (err != ESP_OK) ESP_LOGW(TAG, "couldn't save the network: %s", esp_err_to_name(err));
}

static void use_time_zone(const char *tz) {
  setenv("TZ", tz[0] ? tz : "UTC0", 1);
  tzset();
}

// Everything that uses the network has to let go of it first.
static void radio_off(void) {
  if (!wifi_is_on()) return;
  wifi_leave();
  if (music_active()) music_stop();
  while (!link_idle() || music_active()) vTaskDelay(pdMS_TO_TICKS(50));
  vTaskDelay(pdMS_TO_TICKS(200));  // the player says so a little early
  wifi_off();
}

// Joins if need be, and sets the clock.
static bool check_time(const network_t *net, bool is_new) {
  set_state(WIFI_TIME_JOINING, net->ssid, NULL);
  const char *problem = wifi_joined() && !is_new ? NULL : wifi_join(net->ssid, net->pass);
  if (!problem) {
    if (is_new) save_network(net);
    use_time_zone(net->tz);
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);
    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(TIME_TIMEOUT_MS)) != ESP_OK) problem = "No internet";
    esp_netif_sntp_deinit();
  }
  ESP_LOGI(TAG, "%s (%d bytes free)", problem ? problem : "clock set",
           (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  if (problem) {
    set_state(WIFI_TIME_FAILED, NULL, problem);
    return false;
  }
  portENTER_CRITICAL(&s_lock);
  s_status.checked_at = time(NULL);
  portEXIT_CRITICAL(&s_lock);
  set_state(WIFI_TIME_OK, NULL, NULL);
  return true;
}

// ---------------------------------------------------------------------------
// Setup page
// ---------------------------------------------------------------------------
static esp_err_t get_page(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, setup_html_start, setup_html_end - setup_html_start - 1);
}

// As JSON: at most 6 bytes for each, and 3 more.
static int quoted(char *out, const char *in) {
  int n = 0;
  out[n++] = '"';
  for (const char *c = in; *c; c++) {
    if (*c == '"' || *c == '\\' || (unsigned char)*c < 0x20) n += sprintf(out + n, "\\u%04x", (unsigned char)*c);
    else out[n++] = *c;
  }
  out[n++] = '"';
  out[n] = 0;
  return n;
}

// What Luca already has, except for secrets.
static esp_err_t get_now(httpd_req_t *req) {
  const wifi_time_status_t s = wifi_time_status();
  char out[(sizeof(s_net.ssid) + TOWN_MAX) * 6 + 32];
  int n = sprintf(out, "{\"ssid\":");
  n += quoted(out + n, s_net.ssid);
  n += sprintf(out + n, ",\"town\":");
  n += quoted(out + n, s.town);
  strcpy(out + n, "}");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_sendstr(req, out);
}

// The towns to choose from: /places?c=IN. See tools/places.py for the file.
static esp_err_t get_places(httpd_req_t *req) {
  char query[16], c[3];
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK && httpd_query_key_value(query, "c", c, sizeof(c)) == ESP_OK) {
    const uint8_t *p = places_start + 2;
    for (int left = places_start[0] | places_start[1] << 8; left > 0; left--, p += 10) {
      if (memcmp(p, c, 2)) continue;
      uint32_t at, size;
      memcpy(&at, p + 2, sizeof(at));
      memcpy(&size, p + 6, sizeof(size));
      httpd_resp_set_type(req, "application/json");
      httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
      return httpd_resp_send(req, (const char *)places_start + at, (ssize_t)size);
    }
  }
  return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "No such list");
}

// The nearby networks as a JSON list of names.
static esp_err_t get_networks(httpd_req_t *req) {
  httpd_resp_set_type(req, "application/json");
  httpd_resp_sendstr_chunk(req, "[");
  for (int i = 0; i < s_network_count; i++) {
    char out[33 * 6 + 4];
    if (i) out[0] = ',';
    quoted(out + (i > 0), s_networks[i]);
    httpd_resp_sendstr_chunk(req, out);
  }
  httpd_resp_sendstr_chunk(req, "]");
  return httpd_resp_sendstr_chunk(req, NULL);
}

static int hex(char c) { return isdigit((unsigned char)c) ? c - '0' : (tolower((unsigned char)c) - 'a' + 10); }

// One value out of a form body, decoded. False if missing or too long.
static bool form_value(const char *body, const char *key, char *out, size_t size) {
  size_t klen = strlen(key);
  for (const char *p = body; p; p = strchr(p, '&') ? strchr(p, '&') + 1 : NULL) {
    if (strncmp(p, key, klen) != 0 || p[klen] != '=') continue;
    size_t n = 0;
    for (p += klen + 1; *p && *p != '&'; p++) {
      char c = *p;
      if (c == '+') {
        c = ' ';
      } else if (c == '%') {
        if (!isxdigit((unsigned char)p[1]) || !isxdigit((unsigned char)p[2])) return false;
        c = (char)(hex(p[1]) << 4 | hex(p[2]));
        p += 2;
      }
      if (c == 0 || n + 1 >= size) return false;
      out[n++] = c;
    }
    out[n] = 0;
    return true;
  }
  return false;
}

static esp_err_t refuse(httpd_req_t *req, const char *why) {
  return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
}

// What is wrong with the form, for the phone to show; NULL if nothing is.
static const char *read_form(const char *body, network_t *n) {
  if (!form_value(body, "ssid", n->ssid, sizeof(n->ssid)) || !form_value(body, "pass", n->pass, sizeof(n->pass)) ||
      !form_value(body, "tz", n->tz, sizeof(n->tz)) || !n->ssid[0] || !n->tz[0] ||
      strspn(n->tz, "0123456789+-<>,.:/JM") != strlen(n->tz)) {
    return "Something is missing. Load this page again.";
  }
  // No password for the network it already knows: that one hasn't changed.
  if (!n->pass[0] && !strcmp(n->ssid, s_net.ssid)) strcpy(n->pass, s_net.pass);
  if (n->pass[0] && strlen(n->pass) < 8) return "Wi-Fi passwords have at least 8 characters.";
  return NULL;
}

static esp_err_t post_save(httpd_req_t *req) {
  if (req->content_len >= FORM_MAX) return refuse(req, "That is too long.");
  char *body = calloc(1, FORM_MAX);
  if (!body) return ESP_FAIL;
  size_t got = 0;
  while (got < req->content_len) {
    int n = httpd_req_recv(req, body + got, req->content_len - got);
    if (n <= 0) {
      free(body);
      return ESP_FAIL;
    }
    got += (size_t)n;
  }
  static network_t n;
  memset(&n, 0, sizeof(n));
  const char *problem = read_form(body, &n);
  char town[TOWN_MAX];
  const bool has_town = form_value(body, "town", town, sizeof(town));
  if (!problem && !has_town && strstr(body, "&town=")) problem = "That town's name is too long.";
  memset(body, 0, FORM_MAX);
  free(body);
  if (problem) return refuse(req, problem);
  if (has_town) save_town(town);
  s_entered = n;
  memset(&n, 0, sizeof(n));
  httpd_resp_sendstr(req, "ok");
  cmd_t cmd = CMD_SAVED;
  xQueueSend(s_cmds, &cmd, 0);
  return ESP_OK;
}

// Phones look for a known page after joining. Sending them to ours instead is
// what makes it pop up by itself.
static esp_err_t send_to_page(httpd_req_t *req, httpd_err_code_t err) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
  return httpd_resp_sendstr(req, "Luca setup");
}

// Answers every name lookup with Luca's own address, for the same reason.
static volatile bool s_dns_run;
static TaskHandle_t s_dns_waiter;
static void dns_task(void *arg) {
  int sock = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
  struct timeval wait = {.tv_usec = 300000};
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
  bind(sock, (struct sockaddr *)&at, sizeof(at));
  while (s_dns_run) {
    uint8_t p[512];
    struct sockaddr_in from;
    socklen_t flen = sizeof(from);
    int n = recvfrom(sock, p, sizeof(p) - 16, 0, (struct sockaddr *)&from, &flen);
    if (n < 17 || (p[2] & 0x80) || p[4] != 0 || p[5] != 1) continue;  // one plain question
    int q = 12;
    while (q < n && p[q]) q += p[q] + 1;
    q += 5;  // the final zero, then type and class
    if (q > n) continue;
    bool is_a = p[q - 4] == 0 && p[q - 3] == 1;
    p[2] = 0x84;
    p[3] = 0;
    p[7] = is_a;
    p[9] = p[11] = 0;
    if (is_a) {
      static const uint8_t ANSWER[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 5, 0, 4, 192, 168, 4, 1};
      memcpy(p + q, ANSWER, sizeof(ANSWER));
      q += sizeof(ANSWER);
    }
    sendto(sock, p, (size_t)q, 0, (struct sockaddr *)&from, flen);
  }
  close(sock);
  xTaskNotifyGive(s_dns_waiter);
  vTaskDelete(NULL);
}

static void scan(void) {
  s_network_count = 0;
  if (esp_wifi_scan_start(NULL, true) != ESP_OK) return;
  uint16_t n = MAX_NETWORKS * 2;
  wifi_ap_record_t *found = calloc(n, sizeof(*found));
  if (!found) {
    esp_wifi_clear_ap_list();
    return;
  }
  if (esp_wifi_scan_get_ap_records(&n, found) != ESP_OK) n = 0;
  for (int i = 0; i < n && s_network_count < MAX_NETWORKS; i++) {  // strongest first
    const char *name = (const char *)found[i].ssid;
    bool skip = !name[0];
    for (int k = 0; k < s_network_count; k++) skip |= strcmp(s_networks[k], name) == 0;
    if (!skip) strlcpy(s_networks[s_network_count++], name, sizeof(s_networks[0]));
  }
  free(found);
}

// True if a network was entered on the phone.
static bool run_setup(void) {
  char password[9];
  for (int i = 0; i < 8; i++) password[i] = (char)('0' + esp_random() % 10);
  password[8] = 0;
  portENTER_CRITICAL(&s_lock);
  memcpy(s_status.setup_password, password, sizeof(password));
  portEXIT_CRITICAL(&s_lock);
  set_state(WIFI_TIME_SETUP, NULL, NULL);

  radio_off();  // starts afresh
  if (wifi_on() != ESP_OK) return false;
  scan();
  esp_wifi_stop();
  wifi_config_t cfg = {.ap = {.ssid = WIFI_SETUP_SSID, .ssid_len = strlen(WIFI_SETUP_SSID), .channel = 1,
                              .authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 2}};
  memcpy(cfg.ap.password, password, sizeof(password));
  esp_wifi_set_mode(WIFI_MODE_AP);
  esp_wifi_set_config(WIFI_IF_AP, &cfg);
  esp_wifi_start();

  httpd_handle_t server = NULL;
  httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
  hc.lru_purge_enable = true;
  if (httpd_start(&server, &hc) == ESP_OK) {
    const httpd_uri_t page = {.uri = "/", .method = HTTP_GET, .handler = get_page};
    const httpd_uri_t list = {.uri = "/networks", .method = HTTP_GET, .handler = get_networks};
    const httpd_uri_t places = {.uri = "/places", .method = HTTP_GET, .handler = get_places};
    const httpd_uri_t now = {.uri = "/now", .method = HTTP_GET, .handler = get_now};
    const httpd_uri_t save = {.uri = "/save", .method = HTTP_POST, .handler = post_save};
    httpd_register_uri_handler(server, &page);
    httpd_register_uri_handler(server, &list);
    httpd_register_uri_handler(server, &save);
    httpd_register_uri_handler(server, &now);
    httpd_register_uri_handler(server, &places);
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, send_to_page);
  }
  s_dns_run = true;
  s_dns_waiter = xTaskGetCurrentTaskHandle();
  bool dns = xTaskCreate(dns_task, "dns", 3072, NULL, 3, NULL) == pdPASS;
  ESP_LOGI(TAG, "setup network up, %d networks nearby, %d bytes free", s_network_count,
           (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

  bool saved = false;
  cmd_t cmd;
  while (xQueueReceive(s_cmds, &cmd, pdMS_TO_TICKS(SETUP_TIMEOUT_MS)) == pdTRUE) {
    if (cmd == CMD_SETUP || cmd == CMD_LOOK) continue;
    saved = cmd == CMD_SAVED;
    break;
  }
  if (saved) vTaskDelay(pdMS_TO_TICKS(1000));  // let the phone hear back
  s_dns_run = false;
  if (dns) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2000));
  if (server) httpd_stop(server);
  radio_off();
  ESP_LOGI(TAG, "setup network off");
  return saved;
}

static void wifi_task(void *arg) {
  TickType_t check_at = xTaskGetTickCount();  // straight away
  TickType_t join_at = check_at;              // when to try the network again
  uint32_t join_wait_ms = 0;
  while (1) {
    const TickType_t now = xTaskGetTickCount();
    const bool known = s_net.ssid[0];
    const bool check = known && (int32_t)(now - check_at) >= 0;
    const bool rejoin = known && s_stay && !wifi_joined() && (int32_t)(now - join_at) >= 0;
    if (check) {
      const bool ok = check_time(&s_net, false);
      check_at = xTaskGetTickCount() + LONG_MS_TO_TICKS(ok ? CHECK_EVERY_MS : RETRY_EVERY_MS);
    } else if (rejoin) {
      wifi_join(s_net.ssid, s_net.pass);
    }
    if (check || rejoin) {
      // 1, 2, 4, 8 and then every 30s.
      join_wait_ms = wifi_joined() ? 0 : (join_wait_ms >= 8000 ? LOST_WAIT_MAX_MS : (join_wait_ms ? join_wait_ms * 2 : 1000));
      join_at = xTaskGetTickCount() + pdMS_TO_TICKS(join_wait_ms);
      continue;
    }
    if (!s_stay) radio_off();

    TickType_t wait = portMAX_DELAY;
    if (known) wait = check_at - now;
    if (known && s_stay && !wifi_joined() && join_at - now < wait) wait = join_at - now;
    cmd_t cmd;
    if (xQueueReceive(s_cmds, &cmd, wait) != pdTRUE) continue;
    if (cmd == CMD_LOOK) {
      join_wait_ms = 0;
      join_at = xTaskGetTickCount();
    }
    if (cmd != CMD_SETUP) continue;
    wifi_time_status_t before = wifi_time_status();
    if (run_setup()) {
      const bool ok = check_time(&s_entered, true);
      if (ok) s_net = s_entered;
      else load_network();  // joined but no internet: it was saved; otherwise the old one stands
      memset(&s_entered, 0, sizeof(s_entered));
      check_at = xTaskGetTickCount() + LONG_MS_TO_TICKS(ok ? CHECK_EVERY_MS : RETRY_EVERY_MS);
    } else {
      set_state(before.state, before.ssid, before.problem);
    }
    join_at = xTaskGetTickCount();
  }
}

static void send_cmd(cmd_t cmd) { xQueueSend(s_cmds, &cmd, 0); }

static void lost(void) { send_cmd(CMD_LOOK); }

void wifi_time_stay_on(bool on) {
  if (on == s_stay) return;
  s_stay = on;
  send_cmd(CMD_LOOK);
}

void wifi_time_init(void) {
  load_network();
  load_town();
  use_time_zone(s_net.tz);
  if (s_net.ssid[0]) set_state(WIFI_TIME_JOINING, s_net.ssid, NULL);

  wifi_init();
  s_cmds = xQueueCreate(4, sizeof(cmd_t));
  wifi_on_lost(lost);
  xTaskCreate(wifi_task, "wifi_time", 5120, NULL, 2, NULL);
}

void wifi_time_start_setup(void) { send_cmd(CMD_SETUP); }
void wifi_time_stop_setup(void) {
  if (wifi_time_status().state == WIFI_TIME_SETUP) send_cmd(CMD_STOP);
}
