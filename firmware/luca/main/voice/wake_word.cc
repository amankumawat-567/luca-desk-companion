#include "voice/wake_word.h"

#include <stdlib.h>
#include <string.h>
#include <new>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "frontend.h"
#include "frontend_util.h"
#include "tensorflow/lite/micro/micro_allocator.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_resource_variable.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

static const char *TAG = "luca-wake";

extern "C" const uint8_t wake_word_model[];

#define SAMPLE_RATE 16000
#define SLICE_MS 10  // of sound per slice of features
#define SLICE_SIZE 40
#define ARENA_BYTES (28 * 1024)
#define VARIABLES_BYTES 1024
#define SETTLE_MS 1000  // after starting, or after hearing the phrase

using Ops = tflite::MicroMutableOpResolver<20>;

static FrontendState s_frontend;
static uint8_t *s_arena, *s_variables;
static tflite::MicroInterpreter *s_interpreter;
static int s_slices;  // waiting in the input
static uint8_t s_recent[WAKE_WORD_WINDOW];
static int s_recent_at;
static int s_ignore_slices;
static uint8_t s_best;

static const Ops *ops(void) {
  static Ops o;
  static bool ready;
  if (!ready) {
    ready = o.AddCallOnce() == kTfLiteOk && o.AddVarHandle() == kTfLiteOk && o.AddReshape() == kTfLiteOk &&
            o.AddReadVariable() == kTfLiteOk && o.AddStridedSlice() == kTfLiteOk && o.AddConcatenation() == kTfLiteOk &&
            o.AddAssignVariable() == kTfLiteOk && o.AddConv2D() == kTfLiteOk && o.AddMul() == kTfLiteOk &&
            o.AddAdd() == kTfLiteOk && o.AddMean() == kTfLiteOk && o.AddFullyConnected() == kTfLiteOk &&
            o.AddLogistic() == kTfLiteOk && o.AddQuantize() == kTfLiteOk && o.AddDepthwiseConv2D() == kTfLiteOk &&
            o.AddAveragePool2D() == kTfLiteOk && o.AddMaxPool2D() == kTfLiteOk && o.AddPad() == kTfLiteOk &&
            o.AddPack() == kTfLiteOk && o.AddSplitV() == kTfLiteOk;
  }
  return ready ? &o : nullptr;
}

// These have to match what every microWakeWord model was trained with.
static bool frontend_start(void) {
  FrontendConfig c = {};
  c.window.size_ms = 30;
  c.window.step_size_ms = SLICE_MS;
  c.filterbank.num_channels = SLICE_SIZE;
  c.filterbank.lower_band_limit = 125.0f;
  c.filterbank.upper_band_limit = 7500.0f;
  c.noise_reduction.smoothing_bits = 10;
  c.noise_reduction.even_smoothing = 0.025f;
  c.noise_reduction.odd_smoothing = 0.06f;
  c.noise_reduction.min_signal_remaining = 0.05f;
  c.pcan_gain_control.enable_pcan = 1;
  c.pcan_gain_control.strength = 0.95f;
  c.pcan_gain_control.offset = 80.0f;
  c.pcan_gain_control.gain_bits = 21;
  c.log_scale.enable_log = 1;
  c.log_scale.scale_shift = 6;
  s_frontend = {};
  return FrontendPopulateState(&c, &s_frontend, SAMPLE_RATE);
}

static bool model_start(void) {
  const tflite::Model *model = tflite::GetModel(wake_word_model);
  const Ops *resolver = ops();
  if (!resolver || model->version() != TFLITE_SCHEMA_VERSION) return false;

  // Never in PSRAM: the model runs 33 times a second.
  s_arena = (uint8_t *)heap_caps_aligned_alloc(16, ARENA_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  s_variables = (uint8_t *)heap_caps_aligned_alloc(16, VARIABLES_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!s_arena || !s_variables) return false;
  tflite::MicroAllocator *allocator = tflite::MicroAllocator::Create(s_variables, VARIABLES_BYTES);
  tflite::MicroResourceVariables *variables = tflite::MicroResourceVariables::Create(allocator, 20);
  s_interpreter = new (std::nothrow) tflite::MicroInterpreter(model, *resolver, s_arena, ARENA_BYTES, variables);
  if (!s_interpreter || s_interpreter->AllocateTensors() != kTfLiteOk) return false;

  const TfLiteTensor *in = s_interpreter->input(0), *out = s_interpreter->output(0);
  return in->type == kTfLiteInt8 && in->dims->size == 3 && in->dims->data[2] == SLICE_SIZE && out->type == kTfLiteUInt8;
}

void wake_word_ignore(uint32_t ms) {
  const int slices = (int)(ms / SLICE_MS);
  if (slices > s_ignore_slices) s_ignore_slices = slices;
  memset(s_recent, 0, sizeof(s_recent));
}

bool wake_word_start(void) {
  s_slices = s_recent_at = s_ignore_slices = 0;
  s_best = 0;
  wake_word_ignore(SETTLE_MS);
  if (frontend_start() && model_start()) {
    ESP_LOGI(TAG, "listening for \"%s\", %u of %u bytes used", WAKE_WORD_PHRASE,
             (unsigned)s_interpreter->arena_used_bytes(), ARENA_BYTES);
    return true;
  }
  ESP_LOGE(TAG, "could not start");
  wake_word_stop();
  return false;
}

void wake_word_stop(void) {
  delete s_interpreter;
  s_interpreter = nullptr;
  heap_caps_free(s_arena);
  heap_caps_free(s_variables);
  s_arena = s_variables = nullptr;
  FrontendFreeStateContents(&s_frontend);
  s_frontend = {};
}

// One more slice for the model, which answers once it has a few. True when
// the answers so far say it was the phrase.
static bool slice_heard(const FrontendOutput &slice) {
  TfLiteTensor *in = s_interpreter->input(0);
  int8_t *to = in->data.int8 + SLICE_SIZE * s_slices;
  for (size_t i = 0; i < slice.size && i < SLICE_SIZE; i++) {
    const int v = (slice.values[i] * 256 + 333) / 666 - 128;  // 0..666 to int8, as in training
    to[i] = (int8_t)(v > 127 ? 127 : v);
  }
  if (s_ignore_slices > 0) s_ignore_slices--;
  if (++s_slices < in->dims->data[1]) return false;
  s_slices = 0;
  if (s_interpreter->Invoke() != kTfLiteOk) return false;
  if (s_ignore_slices > 0) return false;

  s_recent[s_recent_at] = s_interpreter->output(0)->data.uint8[0];
  s_recent_at = (s_recent_at + 1) % WAKE_WORD_WINDOW;
  int sum = 0;
  for (uint8_t p : s_recent) sum += p;
  const uint8_t average = (uint8_t)(sum / WAKE_WORD_WINDOW);
  if (average > s_best) s_best = average;
  if (average < (uint8_t)(WAKE_WORD_CUTOFF * 255.0f)) return false;
  wake_word_ignore(SETTLE_MS);  // so it counts once
  return true;
}

bool wake_word_hear(const int16_t *samples, size_t count) {
  bool heard = false;
  while (count > 0) {
    size_t used = 0;
    const FrontendOutput slice = FrontendProcessSamples(&s_frontend, samples, count, &used);
    if (used == 0) break;
    samples += used;
    count -= used;
    if (slice.size > 0) heard |= slice_heard(slice);
  }
  return heard;
}

float wake_word_take_best(void) {
  const float best = s_best / 255.0f;
  s_best = 0;
  return best;
}
