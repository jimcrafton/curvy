#pragma once

namespace curvy {

    // Decides when a live preview may cook again, so recording the pen never waits on a slow input asset: at least `minInterval` seconds between
    // cooks, and longer when the last cook was slow (twice its cost). It takes the time as an argument, so it is tested without a clock.
    class CookThrottle {
    public:
        void setMinInterval(double seconds) { minInterval_ = seconds < 0.0 ? 0.0 : seconds; }
        double minInterval() const { return minInterval_; }

        // True when a cook may start at `now` (seconds).
        bool ready(double now) const {
            return !started_ || now - lastStart_ >= interval();
        }
        void started(double now) {
            started_ = true;
            lastStart_ = now;
        }
        // Reports how long the cook took, which stretches the interval while cooks are slow.
        void finished(double cost) {
            lastCost_ = cost < 0.0 ? 0.0 : cost;
        }
        double interval() const {
            return lastCost_ * 2.0 > minInterval_ ? lastCost_ * 2.0 : minInterval_;
        }
        void reset() {
            started_ = false;
            lastCost_ = 0.0;
        }

    private:
        double minInterval_ = 0.033;
        double lastStart_ = 0.0;
        double lastCost_ = 0.0;
        bool started_ = false;
    };

}
