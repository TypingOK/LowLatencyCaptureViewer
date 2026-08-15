#include "capture/PcmAudioBranch.h"

#include <type_traits>

int wmain() {
    static_assert(!std::is_copy_constructible_v<PcmAudioBranch>);
    static_assert(!std::is_copy_assignable_v<PcmAudioBranch>);
    PcmAudioBranch branch;
    branch.DetachCallback();
    branch.ReleaseGraphReferences();
    branch.ReleaseCallback();
    branch.Reset();
    branch.Reset();
    return 0;
}
