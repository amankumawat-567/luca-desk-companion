#include "link/link.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "link/wifi.h"
#include "nvs.h"

static const char *TAG = "luca-link";

#define MOST_BYTES 16384  // in one message
#define OUT_COUNT 64
#define IN_COUNT 32
#define SEND_MS 3000
#define WAIT_MAX_MS 30000
#define WRONG_TOKEN 4003

typedef struct {
  uint8_t *data;
  uint16_t size;
  bool text;
} out_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static char s_address[ADDRESS_MAX], s_token[LINK_TOKEN_MAX];  // under s_lock
static volatile bool s_set, s_want, s_changed, s_hurry;
static volatile link_state_t s_state = LINK_NOT_SET;
static volatile uint32_t s_count;
static volatile bool s_up, s_closed, s_busy;
static volatile int s_close_code;
static QueueHandle_t s_out, s_in;
static TaskHandle_t s_task;
static void (*s_on_sound)(const uint8_t *, size_t);

static void *outside(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }

// ---------------------------------------------------------------------------
// From the helper. Runs in the library's task.
// ---------------------------------------------------------------------------
static void whole(uint8_t *data, size_t size, bool text) {
  if (!text) {
    s_on_sound(data, size);
    return;
  }
  char *copy = outside(size + 1);
  if (!copy) return;
  memcpy(copy, data, size);
  copy[size] = 0;
  if (xQueueSend(s_in, &copy, pdMS_TO_TICKS(500)) != pdTRUE) {
    ESP_LOGW(TAG, "dropped a message");
    free(copy);
  }
}

static void on_data(const esp_websocket_event_data_t *e) {
  static uint8_t *buf;
  static size_t have;    // of the whole message, which may come in several frames...
  static size_t before;  // ...this many bytes of it in earlier ones
  static bool text, too_long;
  if (e->op_code == 0x08) {
    s_close_code = e->close_status_code;
    return;
  }
  if (e->op_code > 0x02) return;  // ping, pong
  if (!buf && !(buf = outside(MOST_BYTES))) return;
  if (e->op_code && !e->payload_offset) {
    have = before = 0;
    text = e->op_code == 0x01;
    too_long = false;
  } else if (!e->payload_offset) {
    before = have;
  }
  const size_t at = before + (size_t)e->payload_offset;
  if (at + (size_t)e->data_len > MOST_BYTES) too_long = true;
  if (!too_long && e->data_len > 0) memcpy(buf + at, e->data_ptr, (size_t)e->data_len);
  have = at + (size_t)e->data_len;
  if (e->payload_offset + e->data_len < e->payload_len || !e->fin) return;
  if (too_long) ESP_LOGW(TAG, "a message was too long");
  else if (have) whole(buf, have, text);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
  if (id == WEBSOCKET_EVENT_CONNECTED) s_up = true;
  else if (id == WEBSOCKET_EVENT_DATA) on_data(data);
  else if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_CLOSED || id == WEBSOCKET_EVENT_ERROR ||
           id == WEBSOCKET_EVENT_FINISH) {
    s_closed = true;
  } else {
    return;
  }
  if (id != WEBSOCKET_EVENT_DATA) xTaskNotifyGive(s_task);
}

// ---------------------------------------------------------------------------
// The task that keeps it open. Its stack is in PSRAM: it must not touch flash.
// ---------------------------------------------------------------------------
static bool wanted(void) { return s_want && s_set && !s_changed && wifi_joined(); }

static void empty_queues(void) {
  out_t o;
  while (xQueueReceive(s_out, &o, 0) == pdTRUE) free(o.data);
  char *text;
  while (xQueueReceive(s_in, &text, 0) == pdTRUE) free(text);
}

// Opens the socket and carries what is sent until it closes. True if it opened.
static bool run_socket(void) {
  static char uri[ADDRESS_MAX + 32], header[LINK_TOKEN_MAX + 32], address[ADDRESS_MAX], token[LINK_TOKEN_MAX];
  portENTER_CRITICAL(&s_lock);
  memcpy(address, s_address, sizeof(address));
  memcpy(token, s_token, sizeof(token));
  portEXIT_CRITICAL(&s_lock);
  if (!address_to_uri(address, uri, sizeof(uri))) return false;
  snprintf(header, sizeof(header), "Authorization: Bearer %s\r\n", token);

  const esp_websocket_client_config_t cfg = {
      .uri = uri,
      .headers = header,
      .disable_auto_reconnect = true,
      .task_name = "socket",
      .task_prio = 4,
      .task_stack = 8192,
      .buffer_size = 4096,
      .crt_bundle_attach = strncmp(uri, "wss://", 6) ? NULL : esp_crt_bundle_attach,
      .network_timeout_ms = 5000,
      .ping_interval_sec = 15,
      .pingpong_timeout_sec = 40,
  };
  s_up = s_closed = false;
  s_close_code = 0;
  esp_websocket_client_handle_t client = esp_websocket_client_init(&cfg);
  memset(header, 0, sizeof(header));
  memset(token, 0, sizeof(token));
  if (!client) return false;
  esp_websocket_register_events(client, WEBSOCKET_EVENT_ANY, on_event, NULL);
  bool opened = false;
  if (esp_websocket_client_start(client) == ESP_OK) {
    while (!s_up && !s_closed && wanted()) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
    if (s_up && !s_closed) {
      opened = true;
      empty_queues();
      s_state = LINK_OPEN;
      s_count++;
      ESP_LOGI(TAG, "open");
    }
    while (opened && !s_closed && wanted()) {
      out_t o;
      if (xQueueReceive(s_out, &o, pdMS_TO_TICKS(100)) != pdTRUE) continue;
      const int sent = o.text ? esp_websocket_client_send_text(client, (char *)o.data, o.size, pdMS_TO_TICKS(SEND_MS))
                              : esp_websocket_client_send_bin(client, (char *)o.data, o.size, pdMS_TO_TICKS(SEND_MS));
      free(o.data);
      if (sent < 0) break;
    }
    if (opened && !s_closed) esp_websocket_client_close(client, pdMS_TO_TICKS(1000));
  }
  s_state = LINK_REACHING;  // before anything else can be queued
  esp_websocket_client_destroy(client);
  empty_queues();
  if (opened) ESP_LOGI(TAG, "closed (%d)", s_close_code);
  return opened;
}

static void link_task(void *arg) {
  uint32_t wait_ms = 0;
  while (1) {
    if (!wanted()) {
      s_changed = false;
      if (!s_want || !s_set) wait_ms = 0;
      if (s_state != LINK_WRONG_TOKEN || !s_want) s_state = !s_set ? LINK_NOT_SET : (s_want ? LINK_REACHING : LINK_OFF);
      ulTaskNotifyTake(pdTRUE, s_want && s_set ? pdMS_TO_TICKS(100) : portMAX_DELAY);
      continue;
    }
    if (s_state != LINK_WRONG_TOKEN) s_state = LINK_REACHING;
    const TickType_t began = xTaskGetTickCount();
    s_hurry = false;
    s_busy = true;
    const bool opened = wanted() && run_socket();  // looked at again, now that it shows as busy
    s_busy = false;
    const bool wrong = s_close_code == WRONG_TOKEN;
    if (wrong) {
      ESP_LOGW(TAG, "the helper says the token is wrong");
      s_state = LINK_WRONG_TOKEN;
      wait_ms = WAIT_MAX_MS;
    } else if (opened && xTaskGetTickCount() - began > pdMS_TO_TICKS(30000)) {
      wait_ms = 1000;  // it worked for a while
    } else {
      wait_ms = !wait_ms ? 1000 : (wait_ms >= 8000 ? WAIT_MAX_MS : wait_ms * 2);
    }
    const TickType_t until = xTaskGetTickCount() + pdMS_TO_TICKS(wait_ms);
    while (wanted() && !s_hurry && (int32_t)(until - xTaskGetTickCount()) > 0) {
      ulTaskNotifyTake(pdTRUE, until - xTaskGetTickCount());
    }
    if (s_hurry) wait_ms = 0;
  }
}

// ---------------------------------------------------------------------------
static void wake(void) {
  if (s_task) xTaskNotifyGive(s_task);
}

void link_init(void (*on_sound)(const uint8_t *, size_t)) {
  s_on_sound = on_sound;
  nvs_handle_t h;
  if (nvs_open("luca-link", NVS_READONLY, &h) == ESP_OK) {
    size_t a = sizeof(s_address), t = sizeof(s_token);
    s_set = nvs_get_str(h, "address", s_address, &a) == ESP_OK && nvs_get_str(h, "token", s_token, &t) == ESP_OK;
    nvs_close(h);
  }
  s_state = s_set ? LINK_OFF : LINK_NOT_SET;
  s_out = xQueueCreateWithCaps(OUT_COUNT, sizeof(out_t), MALLOC_CAP_SPIRAM);
  s_in = xQueueCreateWithCaps(IN_COUNT, sizeof(char *), MALLOC_CAP_SPIRAM);
  if (!s_out || !s_in || xTaskCreateWithCaps(link_task, "link", 4096, NULL, 3, &s_task, MALLOC_CAP_SPIRAM) != pdPASS) {
    ESP_LOGE(TAG, "no memory");
  }
#if defined(LUCA_HELPER_URL) && !defined(LUCA_SELFTEST)
  if (!s_set || strcmp(s_address, LUCA_HELPER_URL) || strcmp(s_token, LUCA_HELPER_TOKEN)) link_save(LUCA_HELPER_URL, LUCA_HELPER_TOKEN);
#endif
}

void link_save(const char *address, const char *token) {
  nvs_handle_t h;
  if (nvs_open("luca-link", NVS_READWRITE, &h) != ESP_OK) return;
  esp_err_t err = nvs_set_str(h, "address", address);
  if (err == ESP_OK) err = nvs_set_str(h, "token", token);
  if (err == ESP_OK) err = nvs_commit(h);
  nvs_close(h);
  if (err != ESP_OK) ESP_LOGW(TAG, "couldn't save the helper: %s", esp_err_to_name(err));
  portENTER_CRITICAL(&s_lock);
  strlcpy(s_address, address, sizeof(s_address));
  strlcpy(s_token, token, sizeof(s_token));
  portEXIT_CRITICAL(&s_lock);
  s_set = s_changed = true;
  if (s_state == LINK_NOT_SET || s_state == LINK_WRONG_TOKEN) s_state = LINK_OFF;
  wake();
}

void link_want(bool on) {
  if (on == s_want) return;
  s_want = on;
  wake();
}

void link_hurry(void) {
  s_hurry = true;
  wake();
}

bool link_idle(void) { return !s_busy; }
link_state_t link_state(void) { return s_state; }
uint32_t link_count(void) { return s_count; }
int link_room(void) { return s_state == LINK_OPEN ? (int)uxQueueSpacesAvailable(s_out) : 0; }

static bool put(const uint8_t *header, const void *body, size_t size, bool text) {
  const size_t head = header ? 4 : 0;
  if (s_state != LINK_OPEN || head + size > UINT16_MAX) return false;
  out_t o = {.data = outside(head + size), .size = (uint16_t)(head + size), .text = text};
  if (!o.data) return false;
  if (header) memcpy(o.data, header, head);
  memcpy(o.data + head, body, size);
  if (xQueueSend(s_out, &o, 0) == pdTRUE) return true;
  free(o.data);
  ESP_LOGW(TAG, "too much is waiting to be sent");
  return false;
}

bool link_send_text(const char *json) { return put(NULL, json, strlen(json), true); }
bool link_send_frame(const uint8_t header[4], const void *sound, size_t size) { return put(header, sound, size, false); }

char *link_take(void) {
  char *text = NULL;
  return s_in && xQueueReceive(s_in, &text, 0) == pdTRUE ? text : NULL;
}
