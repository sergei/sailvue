#include <algorithm>
#include <cmath>
#include <QColor>
#include <QLineF>
#include "CurrentParticles.h"
#include "MapSource.h"

static constexpr int BASE_COUNT = 1400;           // Particles at 1080p, density 1
static constexpr double PX_PER_MPS = 70;          // Screen speed at 1080p of 1 m/s, speed 1
static constexpr double FULL_BRIGHT_MPS = 0.7;    // Current shown at full opacity
static constexpr double MIN_OPACITY = 0.12;       // Of slack water
static constexpr double MIN_LIFE_S = 1.5, MAX_LIFE_S = 4.0;
static constexpr int FADE_FRAMES = 8;             // In and out
static constexpr int WARM_UP_FRAMES = 45;         // Simulated before the first frame, so it starts with trails
static constexpr int OPACITY_LEVELS = 8;          // Segments drawn in batches of one opacity

CurrentParticles::CurrentParticles(std::shared_ptr<const CurrentField> field, const CurrentStyle &style, int width,
                                   int height, double fps, ViewAt viewAt)
    : m_field(std::move(field)), m_style(style), m_width(width), m_height(height), m_fps(fps),
      m_viewAt(std::move(viewAt)), m_k(height / 1080.0) {
    double n = BASE_COUNT * style.density * double(width) * height / (1920.0 * 1080.0);
    m_particles.resize(size_t(std::clamp(n, 10.0, 20000.0)));
}

void CurrentParticles::reset() {
    m_rng.seed(20261213);
    for (auto &p: m_particles) p = Particle{};
    m_frame = -1;
    // Warm up on the first frame's view, at random ages, so the particles don't all appear at once
    View v0 = m_viewAt(0);
    QTransform inv = v0.t.inverted();
    std::uniform_int_distribution<int> warm(0, WARM_UP_FRAMES);
    for (auto &p: m_particles) {
        if (spawn(p, v0, inv)) p.age = warm(m_rng) % std::max(1, p.life);
    }
    for (int i = 0; i < WARM_UP_FRAMES; i++) step(0);
    m_frame = 0;
}

bool CurrentParticles::spawn(Particle &p, const View &v, const QTransform &inv) {
    std::uniform_real_distribution<double> ux(0, m_width), uy(0, m_height);
    std::uniform_real_distribution<double> life(MIN_LIFE_S * m_fps, MAX_LIFE_S * m_fps);
    p = Particle{};
    // A few tries to land on water
    for (int attempt = 0; attempt < 4; attempt++) {
        QPointF w = inv.map(QPointF(ux(m_rng), uy(m_rng)));
        auto vel = m_field->at(WebMercator::yToLat(w.y(), 0), WebMercator::xToLon(w.x(), 0), v.utcMs);
        if (!vel.valid) continue;
        p.trail[0] = w;
        p.len = 1;
        p.life = int(life(m_rng));
        p.speed = float(std::hypot(vel.east, vel.north));
        return true;
    }
    return false;
}

void CurrentParticles::step(int idx) {
    View v = m_viewAt(idx);
    QTransform inv = v.t.inverted();
    // Output pixels per world0 pixel, whatever the rotation
    const double scale = std::sqrt(std::abs(v.t.determinant()));
    const double perStep = PX_PER_MPS * m_style.speed * m_k / m_fps / scale;   // world0 per (m/s) per frame
    const QRectF screen(-20 * m_k, -20 * m_k, m_width + 40 * m_k, m_height + 40 * m_k);

    for (auto &p: m_particles) {
        if (p.len == 0 || p.age >= p.life) {
            spawn(p, v, inv);
            continue;
        }
        QPointF w = p.trail[0];
        auto vel = m_field->at(WebMercator::yToLat(w.y(), 0), WebMercator::xToLon(w.x(), 0), v.utcMs);
        if (!vel.valid || !screen.contains(v.t.map(w))) {
            spawn(p, v, inv);   // Ashore, or out of view
            continue;
        }
        QPointF next = w + QPointF(vel.east, -vel.north) * perStep;
        std::copy_backward(p.trail, p.trail + std::min(p.len, TRAIL - 1), p.trail + std::min(p.len, TRAIL - 1) + 1);
        p.trail[0] = next;
        p.len = std::min(p.len + 1, TRAIL);
        p.age++;
        p.speed = float(std::hypot(vel.east, vel.north));
    }
}

void CurrentParticles::prepare(int from, int to) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_field || m_field->empty() || m_particles.empty()) return;
    for (int idx = from; idx < to; idx++) m_prepared[idx] = segmentsAt(idx);
}

CurrentParticles::Segments CurrentParticles::segmentsAt(int idx) {
    if (m_frame < 0 || idx < m_frame) reset();
    while (m_frame < idx) step(++m_frame);

    const QTransform t = m_viewAt(idx).t;
    Segments batches(OPACITY_LEVELS);
    for (const auto &p: m_particles) {
        if (p.len < 2) continue;
        double fade = std::min({1.0, double(p.age) / FADE_FRAMES, double(p.life - p.age) / FADE_FRAMES});
        double bright = std::clamp(p.speed / FULL_BRIGHT_MPS, MIN_OPACITY, 1.0);
        double a = fade * bright;
        if (a <= 0.02) continue;
        QPointF prev = t.map(p.trail[0]);
        for (int i = 1; i < p.len; i++) {
            QPointF cur = t.map(p.trail[i]);
            // Bright at the head, fading along the trail
            double segA = a * (1.0 - double(i - 1) / (TRAIL - 1));
            int level = std::clamp(int(segA * OPACITY_LEVELS), 0, OPACITY_LEVELS - 1);
            if (segA > 0.02) batches[level].emplace_back(prev, cur);
            prev = cur;
        }
    }
    return batches;
}

// Blends anti-aliased lines with round ends into a premultiplied image, each pixel by its distance from the
// segment. QPainter would do the same, but takes a lock shared by all threads for every line it fills, and the
// particles are thousands of short lines a frame drawn from many threads at once.
static void blendLines(QImage &img, const std::vector<QLineF> &lines, QColor color, double width) {
    const double half = width / 2;
    const int W = img.width(), H = img.height();
    const int r = color.red(), g = color.green(), b = color.blue(), a = color.alpha();
    for (const auto &l: lines) {
        const double ax = l.x1(), ay = l.y1(), dx = l.x2() - ax, dy = l.y2() - ay;
        const double len2 = dx * dx + dy * dy;
        const int x0 = std::max(0, int(std::floor(std::min(l.x1(), l.x2()) - half - 1)));
        const int x1 = std::min(W - 1, int(std::ceil(std::max(l.x1(), l.x2()) + half + 1)));
        const int y0 = std::max(0, int(std::floor(std::min(l.y1(), l.y2()) - half - 1)));
        const int y1 = std::min(H - 1, int(std::ceil(std::max(l.y1(), l.y2()) + half + 1)));
        for (int y = y0; y <= y1; y++) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            const double py = y + 0.5 - ay;
            for (int x = x0; x <= x1; x++) {
                const double px = x + 0.5 - ax;
                const double t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0, 1.0) : 0.0;
                const double ex = px - t * dx, ey = py - t * dy;
                const double coverage = std::clamp(half + 0.5 - std::sqrt(ex * ex + ey * ey), 0.0, 1.0);
                if (coverage <= 0) continue;
                const int k = int(a * coverage + 0.5);   // Source alpha, 0 to 255
                if (k == 0) continue;
                const QRgb d = line[x];
                auto mix = [k](int s, int dv) { return (s * k + dv * (255 - k) + 127) / 255; };
                line[x] = qRgba(mix(r, qRed(d)), mix(g, qGreen(d)), mix(b, qBlue(d)), mix(255, qAlpha(d)));
            }
        }
    }
}

void CurrentParticles::draw(QPainter &painter, int idx) {
    Segments batches;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_field || m_field->empty() || m_particles.empty()) return;
        if (auto it = m_prepared.find(idx); it != m_prepared.end()) {
            batches = std::move(it->second);
            m_prepared.erase(it);
        } else {
            batches = segmentsAt(idx);
        }
    }

    QColor color(QString::fromStdString(m_style.color));
    if (!color.isValid()) color = Qt::white;
    const double baseAlpha = color.alphaF();
    color.setAlpha(255);
    const double width = 2.0 * m_k;
    // Straight into the pixels when the painter draws on a premultiplied image as it is
    auto *img = dynamic_cast<QImage *>(painter.device());
    const bool direct = img && img->format() == QImage::Format_ARGB32_Premultiplied &&
                        painter.transform().isIdentity() && !painter.hasClipping() &&
                        painter.compositionMode() == QPainter::CompositionMode_SourceOver;
    painter.save();
    for (int level = 0; level < OPACITY_LEVELS; level++) {
        if (batches[level].empty()) continue;
        QColor c = color;
        c.setAlphaF(float(baseAlpha * painter.opacity() * (level + 0.5) / OPACITY_LEVELS));
        if (direct) {
            blendLines(*img, batches[level], c, width);
        } else {
            c.setAlphaF(float(baseAlpha * (level + 0.5) / OPACITY_LEVELS));
            painter.setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap));
            painter.drawLines(batches[level].data(), int(batches[level].size()));
        }
    }
    painter.restore();
}
