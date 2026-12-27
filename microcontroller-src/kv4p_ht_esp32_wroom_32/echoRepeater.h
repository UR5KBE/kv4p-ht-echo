/*
Simplex echo repeater support for KV4P-HT.
Copyright (C) 2026
GPL-3.0
*/
#pragma once

#include <Arduino.h>
#include <esp_partition.h>
#include "globals.h"

void processTxAudio(uint8_t *src, size_t len);
void playEchoRogerBeep();

#ifndef KV4P_ECHO_RECORD_SECONDS
#define KV4P_ECHO_RECORD_SECONDS 60
#endif

#ifndef KV4P_ECHO_TAIL_MS
#define KV4P_ECHO_TAIL_MS 500
#endif

class SimplexEchoRepeater {
public:
  enum State : uint8_t {
    IDLE,
    RECORDING,
    PLAYING,
    WAIT_FOR_CLEAR
  };

  bool begin() {
    partition_ = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA,
      (esp_partition_subtype_t)0x40,
      "echo");
    if (!partition_) _LOGE("Echo partition not found");
    return partition_ != nullptr;
  }

  State state() const {
    return state_;
  }

  void capture(const uint8_t *data, size_t len) {
    if (state_ != RECORDING || partition_ == nullptr ||
        data == nullptr || len == 0) {
      return;
    }

    const size_t maxBytes =
      ((size_t)KV4P_ECHO_RECORD_SECONDS * AUDIO_WIRE_SAMPLE_RATE /
       AUDIO_FRAME_SAMPLES_WIRE) * AUDIO_FRAME_BYTES;
    size_t limit = min((size_t)partition_->size, maxBytes);
    size_t remaining = limit - recordOffset_;
    if (remaining == 0) return;
    size_t writeLen = min(len, remaining);
    if (esp_partition_write(partition_, recordOffset_, data, writeLen) != ESP_OK) {
      _LOGE("Echo recording failed");
      state_ = WAIT_FOR_CLEAR;
      return;
    }
    recordOffset_ += writeLen;
  }

  void loop() {
    if (partition_ == nullptr) return;

    uint32_t now = millis();
    if (state_ == PLAYING) {
      if (mode != MODE_TX) {
        _LOGE("Echo playback interrupted");
        state_ = WAIT_FOR_CLEAR;
        return;
      }
      if ((int32_t)(micros() - playbackNextAt_) < 0) return;

      size_t remaining = recordOffset_ - playbackOffset_;
      if (remaining < AUDIO_FRAME_BYTES) {
        playEchoRogerBeep();
        finishPlayback();
        return;
      }

      uint8_t frame[AUDIO_FRAME_BYTES];
      if (esp_partition_read(partition_, playbackOffset_, frame, sizeof(frame)) != ESP_OK) {
        _LOGE("Echo playback read failed");
        finishPlayback();
        return;
      }
      processTxAudio(frame, sizeof(frame));
      playbackOffset_ += sizeof(frame);
      playbackNextAt_ += (uint32_t)(AUDIO_FRAME_SAMPLES_WIRE * 1000000ULL /
                                    AUDIO_WIRE_SAMPLE_RATE);
      return;
    }

    bool carrierOpen = mode == MODE_RX && !squelched;
    if (state_ == WAIT_FOR_CLEAR) {
      if (!carrierOpen && mode == MODE_RX) state_ = IDLE;
      return;
    }

    if (carrierOpen) {
      if (state_ == IDLE && radioModuleStatus == RADIO_MODULE_FOUND &&
          radioConfigReady()) {
        beginRecording();
      }
      if (state_ == RECORDING) {
        carrierClosedAt_ = 0;
      }
      return;
    }

    if (state_ == RECORDING) {
      if (carrierClosedAt_ == 0) {
        carrierClosedAt_ = now;
      } else if ((uint32_t)(now - carrierClosedAt_) >= (uint32_t)KV4P_ECHO_TAIL_MS) {
        if (recordOffset_ < AUDIO_FRAME_BYTES ||
            radioModuleStatus != RADIO_MODULE_FOUND || !radioConfigReady()) {
          state_ = WAIT_FOR_CLEAR;
        } else {
          playbackOffset_ = 0;
          setMode(MODE_TX);
          state_ = PLAYING;
          playbackNextAt_ = micros();
        }
      }
      return;
    }
  }

private:
  const esp_partition_t *partition_ = nullptr;
  State state_ = IDLE;
  size_t recordOffset_ = 0;
  size_t playbackOffset_ = 0;
  uint32_t carrierClosedAt_ = 0;
  uint32_t playbackNextAt_ = 0;

  void beginRecording() {
    if (partition_ == nullptr) return;
    if (esp_partition_erase_range(partition_, 0, partition_->size) == ESP_OK) {
      recordOffset_ = 0;
      carrierClosedAt_ = 0;
      playbackOffset_ = 0;
      state_ = RECORDING;
    } else {
      _LOGE("Echo buffer erase failed");
      state_ = WAIT_FOR_CLEAR;
    }
  }

  void finishPlayback() {
    state_ = WAIT_FOR_CLEAR;
    playbackOffset_ = 0;
    carrierClosedAt_ = 0;
    setMode(MODE_RX);
  }
};
