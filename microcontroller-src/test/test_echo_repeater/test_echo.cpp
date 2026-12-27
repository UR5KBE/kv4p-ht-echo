#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>
#include "globals.h"
#include "esp_partition.h"
#include "echoFrequency.h"

using std::min;
static uint32_t clockUs = 10000;
static uint32_t fakeMillis() { return clockUs / 1000; }
static uint32_t fakeMicros() { return clockUs; }
#define millis fakeMillis
#define micros fakeMicros
#define _LOGE(...) ((void)0)

static bool ready = true;
static bool writeFails = false;
static int framesPlayed = 0;
static int beeps = 0;
static size_t bytesWritten = 0;
static constexpr char RADIO_MODULE_FOUND = 'f';
static char radioModuleStatus = RADIO_MODULE_FOUND;
bool radioConfigReady() { return ready; }
void setMode(Mode next) { mode = next; }
void processTxAudio(uint8_t *, size_t) { ++framesPlayed; }
void playEchoRogerBeep() { ++beeps; }

static esp_partition_t partition = {0x90000};
static std::vector<uint8_t> storage(partition.size);
const esp_partition_t *esp_partition_find_first(int, int, const char *) { return &partition; }
int esp_partition_erase_range(const esp_partition_t *, size_t, size_t) {
  std::fill(storage.begin(), storage.end(), 0xff);
  return ESP_OK;
}
int esp_partition_write(const esp_partition_t *, size_t offset, const void *data, size_t len) {
  if (writeFails) return -1;
  std::memcpy(storage.data() + offset, data, len);
  bytesWritten += len;
  return ESP_OK;
}
int esp_partition_read(const esp_partition_t *, size_t offset, void *data, size_t len) {
  std::memcpy(data, storage.data() + offset, len);
  return ESP_OK;
}

#include "echoRepeater.h"

int main() {
  float frequency = 0;
  assert(parseEchoFrequency("145.5000", frequency));
  assert(frequency == 145.5f);
  assert(!parseEchoFrequency("", frequency));
  assert(!parseEchoFrequency("145.5junk", frequency));
  assert(!parseEchoFrequency("nan", frequency));
  assert(!parseEchoFrequency("inf", frequency));

  SimplexEchoRepeater echo;
  assert(echo.begin());
  mode = MODE_RX;
  squelched = false;
  ready = false;
  echo.loop();
  assert(echo.state() == SimplexEchoRepeater::IDLE);
  ready = true;
  echo.loop();
  assert(echo.state() == SimplexEchoRepeater::RECORDING);

  uint8_t frames[AUDIO_FRAME_BYTES * 2] = {};
  echo.capture(frames, sizeof(frames));
  squelched = true;
  echo.loop();
  clockUs += 500000;
  echo.loop();
  assert(mode == MODE_TX);
  squelched = false;
  echo.loop();
  assert(framesPlayed == 1);
  clockUs += 15562;
  echo.loop();
  assert(framesPlayed == 2);
  clockUs += 15562;
  echo.loop();
  assert(beeps == 1);
  assert(mode == MODE_RX);
  assert(echo.state() == SimplexEchoRepeater::WAIT_FOR_CLEAR);
  echo.loop();
  assert(echo.state() == SimplexEchoRepeater::WAIT_FOR_CLEAR);
  squelched = true;
  echo.loop();
  assert(echo.state() == SimplexEchoRepeater::IDLE);

  squelched = false;
  echo.loop();
  writeFails = true;
  echo.capture(frames, sizeof(frames));
  assert(echo.state() == SimplexEchoRepeater::WAIT_FOR_CLEAR);

  writeFails = false;
  squelched = true;
  echo.loop();
  squelched = false;
  echo.loop();
  bytesWritten = 0;
  for (int i = 0; i < 2500; ++i) echo.capture(frames, sizeof(frames));
  assert(bytesWritten == (60U * AUDIO_WIRE_SAMPLE_RATE /
                          AUDIO_FRAME_SAMPLES_WIRE) * AUDIO_FRAME_BYTES);
}
