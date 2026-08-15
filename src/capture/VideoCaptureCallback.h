#pragma once

#include "capture/DirectShowTypes.h"

class LatestVideoFrame;
using VideoStatisticsTrackingPredicate = bool (*)();
ISampleGrabberCB* CreateVideoCaptureCallback(
    LatestVideoFrame& frame,
    VideoStatisticsTrackingPredicate statisticsTrackingActive);
