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
    WAIT_TO_PLAY,
    PLAYING
  };

  void begin() {
    partition_ = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA,
      (esp_partition_subtype_t)0x40,
      "echo");
  }

  State state() const {
    return state_;
  }

  void capture(const uint8_t *data, size_t len) {
    if (state_ != RECORDING || partition_ == nullptr ||
        data == nullptr || len == 0) {
      return;
    }

    size_t remaining = partition_->size - recordOffset_;
    if (remaining == 0) return;
    size_t writeLen = min(len, remaining);
    if (esp_partition_write(partition_, recordOffset_, data, writeLen) == ESP_OK) {
      recordOffset_ += writeLen;
    }
  }

  void loop() {
    if (partition_ == nullptr) return;

    uint32_t now = millis();
    bool carrierOpen = mode != MODE_STOPPED && !squelched;

    if (carrierOpen) {
      if (state_ == IDLE || state_ == WAIT_TO_PLAY) {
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
        state_ = WAIT_TO_PLAY;
        playbackOffset_ = 0;
        playbackNextAt_ = now;
        setMode(MODE_TX);
      }
      return;
    }

    if (state_ == WAIT_TO_PLAY) {
      if (mode != MODE_TX) {
        setMode(MODE_TX);
      }
      if ((int32_t)(now - playbackNextAt_) < 0) return;
      state_ = PLAYING;
    }

    if (state_ == PLAYING) {
      if (mode != MODE_TX) setMode(MODE_TX);
      if ((int32_t)(now - playbackNextAt_) < 0) return;

      size_t remaining = recordOffset_ - playbackOffset_;
      if (remaining == 0) {
        finishPlayback();
        return;
      }

      uint8_t frame[AUDIO_FRAME_BYTES];
      size_t readLen = min((size_t)AUDIO_FRAME_BYTES, remaining);
      if (esp_partition_read(partition_, playbackOffset_, frame, readLen) == ESP_OK &&
          readLen == AUDIO_FRAME_BYTES) {
        processTxAudio(frame, AUDIO_FRAME_BYTES);
        playbackOffset_ += AUDIO_FRAME_BYTES;
        playbackNextAt_ = now + (uint32_t)(AUDIO_FRAME_SAMPLES_WIRE * 1000 /
                                           AUDIO_WIRE_SAMPLE_RATE);
      } else {
        finishPlayback();
      }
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
    }
  }

  void finishPlayback() {
    state_ = IDLE;
    playbackOffset_ = 0;
    carrierClosedAt_ = 0;
    setMode(MODE_RX);
  }
};
