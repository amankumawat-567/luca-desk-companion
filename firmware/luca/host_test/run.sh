#!/bin/sh
# Builds and runs every test on this computer; no board or ESP-IDF needed.
cd "$(dirname "$0")" || exit 1
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
failed=0

# run <test> <sources it needs, from main/>
run() {
  name=$1
  shift
  srcs=""
  for s in "$@"; do srcs="$srcs ../main/$s"; done
  if cc -std=gnu11 -O2 -Wall -I../main -o "$out/$name" "$name.c" $srcs -lm && "$out/$name" > "$out/log"; then
    echo "ok    $name"
  else
    echo "FAIL  $name"
    cat "$out/log"
    failed=1
  fi
}

run clock_test time/clock.c
run focus_timer_test time/focus_timer.c
run alarm_test time/alarm.c
run stopwatch_test time/stopwatch.c
run gesture_test input/gesture.c
run power_button_test
run low_battery_test
run shake_detector_test input/shake_detector.c
run mood_model_test face/mood_model.c
run mood_scheduler_test face/mood_scheduler.c
run mood_player_test face/mood_player.c face/more_faces.c face/mood_scheduler.c face/mood_model.c face/anim_timeline.c
run sound_synth_test sound/sound_synth.c
run resample_test sound/resample.c
run beat_test sound/beat.c
run song_parts_test sound/song_parts.c
run mixer_test sound/mixer.c sound/resample.c
run address_test link/address.c
run conversation_test voice/conversation.c
run talk_over_test voice/talk_over.c

if ! command -v node > /dev/null; then
  echo "skip  timezone_test (needs node)"
elif python3 timezone_test.py > "$out/log"; then
  echo "ok    timezone_test"
else
  echo "FAIL  timezone_test"
  cat "$out/log"
  failed=1
fi
exit $failed
