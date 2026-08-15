#include "audio/PcmRingBuffer.h"

#include <algorithm>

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

void PcmRingBuffer::Push(const int16_t* samples, size_t frames, bool trackOverrun,
                         uint64_t nowMs) {
    if (!samples || frames == 0) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);

    if (frames >= capacity_) {
        const size_t skippedIncomingFrames = frames - capacity_;
        const size_t droppedFrames = available_ + skippedIncomingFrames;
        samples += skippedIncomingFrames * kChannels;
        frames = capacity_;
        readFrame_ = 0;
        writeFrame_ = 0;
        available_ = 0;
        if (trackOverrun) {
            RecordOverrun(droppedFrames, nowMs);
        }
    }

    if (available_ + frames > capacity_) {
        const size_t droppedFrames = available_ + frames - capacity_;
        readFrame_ = (readFrame_ + droppedFrames) % capacity_;
        available_ -= droppedFrames;
        if (trackOverrun) {
            RecordOverrun(droppedFrames, nowMs);
        }
    }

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
