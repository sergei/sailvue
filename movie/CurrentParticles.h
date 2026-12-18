#ifndef SAILVUE_CURRENTPARTICLES_H
#define SAILVUE_CURRENTPARTICLES_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <vector>
#include <QLineF>
#include <QPainter>
#include <QPointF>
#include <QTransform>
#include "navcomputer/CurrentField.h"
#include "navcomputer/CurrentStyle.h"

// Particles drifting with the tidal current over a map clip.
// They live on the map (Web Mercator world pixels at zoom 0), so they stay on the water while the camera
// pans and zooms; new ones appear wherever the camera looks, so their number on screen stays about the same.
// Their speed on screen follows the current's speed, but not the clip's time scale or zoom: in a clip
// that compresses hours into minutes the true drift would be a blur, and in a wide view it would be still.
class CurrentParticles {
public:
    // What the clip shows in a frame: world0 -> output pixels, and the time of the current
    struct View {
        QTransform t;
        int64_t utcMs = 0;
    };
    using ViewAt = std::function<View(int)>;

    CurrentParticles(std::shared_ptr<const CurrentField> field, const CurrentStyle &style, int width, int height,
                     double fps, ViewAt viewAt);

    // Draws the particles of frame idx. Frames are simulated in order from the first, so going back starts
    // again: rendering in order costs one step a frame, a preview of any frame the steps up to it.
    // Thread-safe; only the simulation is serialized, not the drawing.
    void draw(QPainter &painter, int idx);
    // Simulates frames [from, to) in order now and keeps what each one draws, so that they can then be
    // drawn in any order, from several threads at once. Each kept frame is dropped once drawn.
    void prepare(int from, int to);

    [[nodiscard]] size_t particleCount() const { return m_particles.size(); }

    static constexpr int TRAIL = 10;   // Frames of trail behind each particle

private:
    struct Particle {
        QPointF trail[TRAIL];   // world0, trail[0] the newest
        int len = 0;            // Trail points in use; 0: waiting to appear
        int age = 0;
        int life = 0;
        float speed = 0;        // m/s, last step
    };

    // Segments of one frame in screen pixels, by opacity level
    using Segments = std::vector<std::vector<QLineF>>;

    void reset();
    // The segments of frame idx, simulating up to it. Called with the mutex held.
    Segments segmentsAt(int idx);
    void step(int idx);
    bool spawn(Particle &p, const View &v, const QTransform &inv);

    std::shared_ptr<const CurrentField> m_field;
    CurrentStyle m_style;
    int m_width, m_height;
    double m_fps;
    ViewAt m_viewAt;
    double m_k;   // Output pixels per 1080 lines

    std::mutex m_mutex;
    std::vector<Particle> m_particles;
    std::mt19937 m_rng;
    int m_frame = -1;   // Last frame simulated
    std::map<int, Segments> m_prepared;
};

#endif //SAILVUE_CURRENTPARTICLES_H
