#pragma once

namespace curvy {

    // A run of animation frames, both ends included.
    // @reflect ignore=true
    struct FrameRange {
        int first = 0;
        int last = 48;

        static constexpr int kMostFrames = 1000000;

        bool contains(int frame) const { return frame >= first && frame <= last; }
        int count() const { return last - first + 1; }
        bool operator==(const FrameRange& other) const { return first == other.first && last == other.last; }
        bool operator!=(const FrameRange& other) const { return !(*this == other); }
    };

}
