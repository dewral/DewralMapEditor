#ifndef CLIENTANIMATION_H
#define CLIENTANIMATION_H
#include <QtGlobal>
#include <QRandomGenerator>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <random>
#include <vector>

// DAT animation metadata and independently implemented playback state.
struct ClientAnimation {
    struct Duration { quint32 minimum, maximum; };
    bool asynchronous = false;
    qint32 loops = 0; // 0: repeat, negative: ping-pong, positive: finite.
    qint8 start = 0; // -1: random initial phase.
    std::vector<Duration> durations;
private:
    struct Playback {
        std::mutex mutex;
        quint32 seed = QRandomGenerator::global()->generate();
        std::minstd_rand random;
        bool initialized = false, complete = false;
        int phase = 0, direction = 1;
        quint32 completedLoops = 0;
        quint64 origin = 0, boundary = 0, lastTime = 0;
    };
    // Copies share the playback state. std::atomic is not copyable, so the
    // copy and move operations load it explicitly instead of racing frameAt().
    mutable std::atomic<std::shared_ptr<Playback>> playback;
public:
    ClientAnimation() = default;
    ClientAnimation(const ClientAnimation &other)
        : asynchronous(other.asynchronous), loops(other.loops), start(other.start),
          durations(other.durations), playback(other.playback.load()) {}
    ClientAnimation(ClientAnimation &&other) noexcept
        : asynchronous(other.asynchronous), loops(other.loops), start(other.start),
          durations(std::move(other.durations)), playback(other.playback.load()) {}
    ClientAnimation &operator=(const ClientAnimation &other) {
        if (this == &other) return *this;
        asynchronous = other.asynchronous;
        loops = other.loops;
        start = other.start;
        durations = other.durations;
        playback.store(other.playback.load());
        return *this;
    }
    ClientAnimation &operator=(ClientAnimation &&other) noexcept {
        if (this == &other) return *this;
        asynchronous = other.asynchronous;
        loops = other.loops;
        start = other.start;
        durations = std::move(other.durations);
        playback.store(other.playback.load());
        return *this;
    }

    int frameAt(int frames, quint64 time) const {
        if (frames <= 1 || durations.size() != size_t(frames)) return 0;
        auto state = playback.load();
        if (!state) {
            auto created = std::make_shared<Playback>();
            if (playback.compare_exchange_strong(state, created)) state = std::move(created);
        }
        auto &p = *state;
        std::lock_guard<std::mutex> lock(p.mutex);
        const auto sample = [&]() -> quint64 {
            const auto &d = durations[size_t(p.phase)];
            const quint32 low = std::max<quint32>(1, d.minimum);
            const quint32 high = std::max(low, d.maximum);
            return std::uniform_int_distribution<quint32>(low, high)(p.random);
        };
        if (!p.initialized || time < p.lastTime) {
            if (!p.initialized) p.origin = asynchronous ? time : 0;
            p.random.seed(p.seed);
            p.phase = start == -1 ? std::uniform_int_distribution<int>(0, frames - 1)(p.random)
                                 : std::clamp<int>(start, 0, frames - 1);
            p.direction = 1; p.completedLoops = 0; p.complete = false;
            p.boundary = p.origin + sample();
            p.initialized = true;
        }
        while (!p.complete && time >= p.boundary) {
            if (loops < 0) {
                if (p.phase + p.direction >= frames || p.phase + p.direction < 0)
                    p.direction = -p.direction;
                p.phase += p.direction;
            } else if (p.phase + 1 < frames) {
                ++p.phase;
            } else {
                ++p.completedLoops;
                if (loops > 0 && p.completedLoops >= quint32(loops)) {
                    p.complete = true;
                    break;
                }
                p.phase = 0;
            }
            p.boundary += sample();
        }
        p.lastTime = time;
        return p.phase;
    }
};
#endif