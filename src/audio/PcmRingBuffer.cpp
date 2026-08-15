#include "audio/PcmRingBuffer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace {

int16_t ConvertIntegerSample(const BYTE* source, uint16_t bits) noexcept {
    int32_t value = 0;
    if (bits == 16) {
        value = static_cast<int16_t>(static_cast<uint16_t>(source[0]) |
                                     (static_cast<uint16_t>(source[1]) << 8));
    } else if (bits == 24) {
        value = static_cast<int32_t>(source[0]) |
                (static_cast<int32_t>(source[1]) << 8) |
                (static_cast<int32_t>(source[2]) << 16);
        if (value & 0x00800000) value |= ~0x00ffffff;
        value /= 256;
    } else {
        const uint32_t raw = static_cast<uint32_t>(source[0]) |
                             (static_cast<uint32_t>(source[1]) << 8) |
                             (static_cast<uint32_t>(source[2]) << 16) |
                             (static_cast<uint32_t>(source[3]) << 24);
        value = static_cast<int32_t>(raw) / 65536;
    }
    return static_cast<int16_t>(value);
}

int16_t ConvertFloatSample(const BYTE* source) noexcept {
    float value = 0.0f;
    std::memcpy(&value, source, sizeof(value));
    if (!std::isfinite(value)) return 0;
    if (value >= 1.0f) return std::numeric_limits<int16_t>::max();
    if (value <= -1.0f) return std::numeric_limits<int16_t>::min();
    return static_cast<int16_t>(value * 32768.0f);
}

int16_t ConvertSample(const BYTE* source,
                      const CaptureAudioFormat& format) noexcept {
    return format.encoding == CaptureAudioEncoding::Float
               ? ConvertFloatSample(source)
               : ConvertIntegerSample(source, format.bitsPerSample);
}

}  // namespace

PcmRingBuffer::PcmRingBuffer(size_t capacityFrames, std::atomic<UINT32>& availableFrames,
                             std::atomic<uint64_t>& overrunFrames,
                             std::atomic<uint64_t>& lastOverrunMs)
    : data_(capacityFrames * kChannels),
      capacity_(capacityFrames),
      availableStat_(availableFrames),
      overrunStat_(overrunFrames),
      lastOverrunStat_(lastOverrunMs) {}

void PcmRingBuffer::RecordOverrun(size_t droppedFrames, uint64_t nowMs) {
    if (droppedFrames == 0) {
        return;
    }
    overruns_.fetch_add(1, std::memory_order_relaxed);
    overrunStat_.fetch_add(droppedFrames, std::memory_order_relaxed);
    lastOverrunStat_.store(nowMs, std::memory_order_release);
}

void PcmRingBuffer::MakeRoomForPush(size_t& frames, bool trackOverrun,
                                    uint64_t nowMs) {
    if (frames >= capacity_) {
        const size_t droppedFrames = available_ + frames - capacity_;
        frames = capacity_;
        readFrame_ = 0;
        writeFrame_ = 0;
        available_ = 0;
        if (trackOverrun) RecordOverrun(droppedFrames, nowMs);
    }
    if (available_ + frames > capacity_) {
        const size_t droppedFrames = available_ + frames - capacity_;
        readFrame_ = (readFrame_ + droppedFrames) % capacity_;
        available_ -= droppedFrames;
        if (trackOverrun) RecordOverrun(droppedFrames, nowMs);
    }
}

void PcmRingBuffer::Push(const int16_t* samples, size_t frames, bool trackOverrun,
                         uint64_t nowMs) {
    if (!samples || frames == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);

    if (frames >= capacity_) {
        const size_t skippedIncomingFrames = frames - capacity_;
        samples += skippedIncomingFrames * kChannels;
    }
    MakeRoomForPush(frames, trackOverrun, nowMs);

    for (size_t frame = 0; frame < frames; ++frame) {
        const size_t destination = ((writeFrame_ + frame) % capacity_) * kChannels;
        const size_t source = frame * kChannels;
        data_[destination] = samples[source];
        data_[destination + 1] = samples[source + 1];
    }

    writeFrame_ = (writeFrame_ + frames) % capacity_;
    available_ += frames;
    availableStat_.store(static_cast<UINT32>(available_), std::memory_order_release);
}

void PcmRingBuffer::PushConverted(const BYTE* source, size_t frames,
                                  const CaptureAudioFormat& format,
                                  bool trackOverrun, uint64_t nowMs) {
    if (!source || frames == 0 || format.channels < 1 || format.channels > 2 ||
        format.blockAlign == 0) return;

    std::lock_guard<std::mutex> lock(mutex_);
    if (frames >= capacity_) {
        const size_t skippedIncomingFrames = frames - capacity_;
        source += skippedIncomingFrames * format.blockAlign;
    }
    MakeRoomForPush(frames, trackOverrun, nowMs);

    const size_t sampleBytes = format.bitsPerSample / 8;
    for (size_t frame = 0; frame < frames; ++frame) {
        const BYTE* input = source + frame * format.blockAlign;
        const int16_t left = ConvertSample(input, format);
        const int16_t right = format.channels == 1
                                  ? left
                                  : ConvertSample(input + sampleBytes, format);
        const size_t destination = ((writeFrame_ + frame) % capacity_) * kChannels;
        data_[destination] = left;
        data_[destination + 1] = right;
    }
    writeFrame_ = (writeFrame_ + frames) % capacity_;
    available_ += frames;
    availableStat_.store(static_cast<UINT32>(available_), std::memory_order_release);
}

size_t PcmRingBuffer::Pop(int16_t* output, size_t frames) {
    if (!output) {
        return 0;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const size_t poppedFrames = std::min(frames, available_);
    for (size_t frame = 0; frame < poppedFrames; ++frame) {
        const size_t source = ((readFrame_ + frame) % capacity_) * kChannels;
        const size_t destination = frame * kChannels;
        output[destination] = data_[source];
        output[destination + 1] = data_[source + 1];
    }

    readFrame_ = (readFrame_ + poppedFrames) % capacity_;
    available_ -= poppedFrames;
    availableStat_.store(static_cast<UINT32>(available_), std::memory_order_release);
    return poppedFrames;
}

size_t PcmRingBuffer::AvailableFrames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return available_;
}

void PcmRingBuffer::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    readFrame_ = 0;
    writeFrame_ = 0;
    available_ = 0;
    availableStat_.store(0, std::memory_order_release);
}

uint64_t PcmRingBuffer::Overruns() const {
    return overruns_.load(std::memory_order_relaxed);
}
