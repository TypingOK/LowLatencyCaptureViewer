#include "audio/AudioLatencyStats.h"
int wmain(){AudioLatencyStats s;s.RequestReset(0,2000);s.Observe(480,0,480,1000);if(s.Snapshot(1000).samples)return 1;s.Observe(480,0,480,2000);auto a=s.Snapshot(2000);return a.currentUs==20000&&a.minimumUs==20000&&a.averageUs==20000?0:1;}
