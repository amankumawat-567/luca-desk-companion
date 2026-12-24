#include "link/wifi.h"

#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "luca-wifi";

#define JOIN_TIMEOUT_MS 20000
#define JOIN_TRIES 3
#define GOT_IP BIT0
#define GAVE_UP BIT1

static EventGroupHandle_t s_events;
static esp_netif_t *s_sta, *s_ap;
static volatile bool s_on, s_joining, s_joined, s_quick;
static volatile int s_tries, s_reason;
static void (*s_lost)(void);
static wifi_config_t s_net;
static wifi_ap_record_t s_last;  // the router it last joined; asking for that one saves 2s of looking
static volatile bool s_know_last;

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    if (!s_joining) return;
    s_joining = false;
    s_joined = true;
    xEventGroupSetBits(s_events, GOT_IP);
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    s_reason = ((wifi_event_sta_disconnected_t *)data)->reason;
    if (s_joining) {
      if (s_net.sta.bssid_set) {  // it moved; look everywhere
        s_net.sta.bssid_set = false;
        s_net.sta.channel = 0;
        esp_wifi_set_config(WIFI_IF_STA, &s_net);
        esp_wifi_connect();
      } else if (++s_tries < JOIN_TRIES) esp_wifi_connect();
      else xEventGroupSetBits(s_events, GAVE_UP);
    } else if (s_joined) {
      s_joined = false;
      ESP_LOGW(TAG, "lost the network (reason %d)", s_reason);
      if (s_lost) s_lost();
    }
  }
}

void wifi_init(void) {
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
  esp_log_level_set("wifi", ESP_LOG_WARN);  // it logs the network's name otherwise
  s_events = xEventGroupCreate();
}

void wifi_on_lost(void (*call)(void)) { s_lost = call; }
bool wifi_is_on(void) { return s_on; }
bool wifi_joined(void) { return s_joined; }

esp_err_t wifi_on(void) {
  if (s_on) return ESP_OK;
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_err_t err = esp_wifi_init(&cfg);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "radio failed to start: %s", esp_err_to_name(err));
    return err;
  }
  s_on = true;
  s_sta = esp_netif_create_default_wifi_sta();
  s_ap = esp_netif_create_default_wifi_ap();
  esp_wifi_set_storage(WIFI_STORAGE_RAM);  // we keep the password ourselves
  esp_wifi_set_mode(WIFI_MODE_STA);
  err = esp_wifi_start();
  if (err != ESP_OK) wifi_off();
  return err;
}

void wifi_leave(void) { s_joining = s_joined = false; }

void wifi_off(void) {
  if (!s_on) return;
  s_joining = s_joined = false;
  esp_wifi_stop();
  esp_wifi_deinit();
  if (s_sta) esp_netif_destroy_default_wifi(s_sta);
  if (s_ap) esp_netif_destroy_default_wifi(s_ap);
  s_sta = s_ap = NULL;
  s_on = false;
}

static const char *why_not_joined(void) {
  switch (s_reason) {
    case WIFI_REASON_NO_AP_FOUND: return "Can't find it";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT: return "Wrong password?";
    default: return "Couldn't join";
  }
}

#if LUCA_SELFTEST == 12
static volatile bool s_broken;
void wifi_break(bool on) {  // as if the router lost its power
  s_broken = on;
  if (on) esp_wifi_disconnect();
}
#endif

const char *wifi_join(const char *ssid, const char *password) {
#if LUCA_SELFTEST == 12
  if (s_broken) ssid = "no such network";
#endif
  if (wifi_on() != ESP_OK) return "Wi-Fi problem";
  s_joining = s_joined = false;
  esp_wifi_disconnect();
  memset(&s_net, 0, sizeof(s_net));
  memcpy(s_net.sta.ssid, ssid, strnlen(ssid, 32));
  memcpy(s_net.sta.password, password, strnlen(password, 64));
  if (s_know_last && !strncmp((const char *)s_last.ssid, ssid, 32)) {
    memcpy(s_net.sta.bssid, s_last.bssid, sizeof(s_last.bssid));
    s_net.sta.bssid_set = true;
    s_net.sta.channel = s_last.primary;
  }
  esp_wifi_set_config(WIFI_IF_STA, &s_net);
  xEventGroupClearBits(s_events, GOT_IP | GAVE_UP);
  s_tries = s_reason = 0;
  s_joining = true;
  esp_wifi_connect();
  const EventBits_t got =
      xEventGroupWaitBits(s_events, GOT_IP | GAVE_UP, pdFALSE, pdFALSE, pdMS_TO_TICKS(JOIN_TIMEOUT_MS));
  if (got & GOT_IP) {
    s_know_last = esp_wifi_sta_get_ap_info(&s_last) == ESP_OK;
    esp_wifi_set_ps(s_quick ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
    return NULL;
  }
  s_joining = false;
  ESP_LOGW(TAG, "not joined (reason %d)", s_reason);
  return why_not_joined();
}

void wifi_quick(bool on) {
  if (on == s_quick) return;
  s_quick = on;
  if (s_joined) esp_wifi_set_ps(on ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
}
