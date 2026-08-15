#pragma once

#include "capture/DirectShowTypes.h"

class LatestVideoFrame;
ISampleGrabberCB* CreateVideoCaptureCallback(LatestVideoFrame& frame);
