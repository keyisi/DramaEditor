#include "StudioMedia.h"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>
#include <array>
#include <cmath>

namespace de::media {
namespace {

double setting(const QVariantMap& settings, const QString& name, double fallback = 0) {
    return settings.value(name, fallback).toDouble();
}

struct Offset { double r, g, b; };

Offset wheel(const QVariantMap& settings, const QString& prefix) {
    const auto x = setting(settings, prefix + "X");
    const auto y = setting(settings, prefix + "Y");
    const auto strength = std::min(1.0, std::hypot(x, y));
    const double hue = std::fmod(1.96 - std::atan2(x, -y) / (2.0 * std::acos(-1.0)), 1.0);
    const auto color = QColor::fromHsvF(float(hue), 1, 1);
    const auto mean = (color.redF() + color.greenF() + color.blueF()) / 3.0;
    return {(color.redF() - mean) * strength * 118,
            (color.greenF() - mean) * strength * 118,
            (color.blueF() - mean) * strength * 118};
}

struct ColorTable {
    std::array<std::array<int, 256>, 3> channel{};
    std::array<std::array<int, 256>, 3> tone{};
    int saturation{256};
    bool neutral{true};

    explicit ColorTable(const QVariantMap& s) {
        const auto baked = s.value("sourceGrade").toMap();
        auto temperature = setting(s, "temperature") - setting(baked, "temperature");
        auto contrast = (125.0 + setting(s, "contrast")) / (125.0 + setting(baked, "contrast"));
        auto chroma = (100.0 + setting(s, "saturation")) / (100.0 + setting(baked, "saturation"));
        const double light = std::exp2(setting(s, "exposure") - setting(baked, "exposure"));
        const auto lut = s.value("lut").toString();
        const auto effect = s.value("effect").toString();
        auto dark = wheel(s, "shadow");
        auto mid = wheel(s, "mid");
        auto high = wheel(s, "high");
        if (lut == "mono" || effect == "mono") chroma = 0;
        if (lut == "warm") { temperature += 36; chroma *= 1.12; }
        if (lut == "cool") { temperature -= 38; chroma *= 0.92; }
        if (lut == "cinema") {
            dark.r -= 18; dark.g += 7; dark.b += 14; high.r += 15; high.b -= 10;
            contrast *= 1.12;
            chroma *= 0.88;
        }
        if (lut == "vintage") {
            temperature += 23; contrast *= 0.83; chroma *= 0.68;
            dark.r += 13; dark.b += 9;
        }
        if (effect == "punch") { contrast *= 1.23; chroma *= 1.26; }
        if (effect == "mist") { contrast *= 0.8; high.r += 14; mid.b += 9; dark.g += 15; }
        saturation = qRound(256 * chroma);
        const std::array<double, 5> curve{0, setting(s, "curveShadows") * 2.55,
              setting(s, "curveMid") * 2.55, setting(s, "curveLights") * 2.55, 0};
        const double balances[3] = {temperature * 0.52, temperature * 0.035, -temperature * 0.58};
        const double shadows[3] = {dark.r, dark.g, dark.b};
        const double mids[3] = {mid.r, mid.g, mid.b};
        const double lights[3] = {high.r, high.g, high.b};
        neutral = saturation == 256;
        for (int i = 0; i < 256; ++i) {
            const double t = i / 255.0;
            const int segment = std::min(3, int(t * 4));
            const double blend = std::lerp(curve[segment], curve[segment + 1], t * 4 - segment);
            const double value = (i * light - 128) * contrast + 128;
            for (int c = 0; c < 3; ++c) {
                channel[c][i] = qRound(value + balances[c]);
                tone[c][i] = qRound(blend + shadows[c] * (1 - t) * (1 - t)
                                     + 4 * mids[c] * t * (1 - t) + lights[c] * t * t);
                if (channel[c][i] != i || tone[c][i]) neutral = false;
            }
        }
    }

    QImage apply(const QImage& original) const {
        if (neutral || original.isNull()) return original;
        QImage image = original.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const QRgb pixel = row[x];
                const int luma = (54 * qRed(pixel) + 183 * qGreen(pixel) + 19 * qBlue(pixel)) >> 8;
                const auto map = [&](int c, int component) {
                    const int chroma = ((channel[c][component] - channel[c][luma]) * saturation) / 256;
                    return std::clamp(channel[c][luma] + chroma + tone[c][luma], 0, 255);
                };
                row[x] = qRgba(map(0, qRed(pixel)), map(1, qGreen(pixel)), map(2, qBlue(pixel)), qAlpha(pixel));
            }
        }
        return image;
    }
};

void drawCaption(QPainter& painter, const QSize& size, const Layer& layer) {
    const auto& s = layer.settings;
    const qreal unit = std::min(size.width(), size.height()) / 1080.0;
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(std::max(8, qRound(unit * setting(s, "fontSize", 54))));
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    const qreal y = size.height() * setting(s, "textY", 86) / 100.0;
    const auto flags = Qt::AlignCenter | Qt::TextWrapAnywhere;
    QRectF rect(0, 0, size.width() * 0.92, size.height());
    auto bounds = painter.boundingRect(rect, flags, layer.name);
    bounds.setWidth(rect.width());
    bounds.setHeight(std::min<double>(size.height(), bounds.height() + 5 * unit));
    const auto center = std::clamp(y, bounds.height() * 0.5, size.height() - bounds.height() * 0.5);
    bounds.moveCenter({size.width() / 2.0, center});
    painter.setPen(QColor(0, 0, 0, 210));
    const auto edge = std::max(1.0, 2.2 * unit);
    for (const auto& point : {QPointF(-edge, 0), QPointF(edge, 0), QPointF(0, -edge), QPointF(0, edge * 1.5)})
        painter.drawText(bounds.translated(point), flags, layer.name);
    painter.setPen(Qt::white);
    painter.drawText(bounds, flags, layer.name);
}

void drawVisual(QPainter& painter, const QSize& size, const Layer& layer,
                const QImage& image, int frame, double fps) {
    const auto& s = layer.settings;
    const auto mode = s.value("animation", "none").toString();
    const auto transition = s.value("transition", "none").toString();
    const double position = (frame - layer.start) / double(std::max(1, layer.length - 1));
    const double intro = std::clamp((frame - layer.start) / (fps * 0.55), 0.0, 1.0);
    const double outro = std::clamp((layer.start + layer.length - 1 - frame) / (fps * 0.55), 0.0, 1.0);
    double opacity = setting(s, "opacity", 100) / 100.0;
    double scale = setting(s, "scale", 100) / 100.0;
    double x = size.width() * (0.5 + setting(s, "positionX") / 100.0);
    const double y = size.height() * (0.5 + setting(s, "positionY") / 100.0);
    if (mode == "fade") opacity *= std::min(intro, outro);
    if (mode == "zoomIn") scale *= 1 + 0.14 * position * position;
    if (mode == "zoomOut") scale *= 1 + 0.14 * (1 - position) * (1 - position);
    if (mode == "slide") x -= size.width() * std::pow(1.0 - intro, 3.0);
    if (transition == "fade") opacity *= intro;
    if (transition == "wipe") painter.setClipRect(QRectF(0, 0, size.width() * intro, size.height()));
    if (transition == "white") painter.fillRect(QRect(QPoint(), size), Qt::white);
    if (transition == "white") opacity *= intro;
    painter.setOpacity(std::clamp(opacity, 0.0, 1.0));
    if (layer.kind == "text") {
        drawCaption(painter, size, layer);
        return;
    }
    if (image.isNull()) return;
    QSizeF native = image.size();
    native.scale(size, s.value("cover", layer.asset.sample).toBool() ? Qt::KeepAspectRatioByExpanding
                                                                   : Qt::KeepAspectRatio);
    painter.translate(x, y);
    painter.rotate(setting(s, "rotate"));
    painter.scale(s.value("flipX").toBool() ? -scale : scale, s.value("flipY").toBool() ? -scale : scale);
    const QRectF box(-native.width() / 2, -native.height() / 2, native.width(), native.height());
    painter.drawImage(box, image);
    if (s.value("effect").toString() == "vignette") {
        QRadialGradient shade({0, 0}, 0.58 * std::hypot(native.width(), native.height()));
        shade.setColorAt(0.34, Qt::transparent);
        shade.setColorAt(1.0, QColor(0, 0, 0, 185));
        painter.fillRect(box, shade);
    }
}

} // namespace

int Layer::sourceFrame(int frame) const {
    return sourceIn + int(mulDivFloor(std::clamp(frame - start, 0, std::max(0, length - 1)),
                                     sourceFrames, std::max(1, length)));
}

qreal Layer::volume(int frame, double fps) const {
    if (!audible()) return 0;
    const double in = setting(settings, "fadeIn") * fps;
    const double out = setting(settings, "fadeOut") * fps;
    double envelope = 1;
    if (in > 0) envelope = std::min(envelope, (frame - start) / in);
    if (out > 0) envelope = std::min(envelope, (start + length - 1 - frame) / out);
    return std::max(0.0, envelope * std::pow(10.0, setting(settings, "gain") / 20.0));
}

QList<const Layer*> Composition::visibleLayers(int frame) const {
    QList<const Layer*> result;
    for (const auto& layer : layers) {
        if (layer.contains(frame) && (layer.visual() || layer.kind == "text")) result.append(&layer);
    }
    return result;
}

void FrameComposer::clear() {
    prepared_.clear();
    lastFrame_ = {};
    lastStillKey_.clear();
}

QImage FrameComposer::render(const Composition& plan, QSize size, int frame, const Source& source) {
    if (size.isEmpty()) return {};
    frame = std::clamp(frame, 0, std::max(0, plan.frames - 1));
    const auto active = plan.visibleLayers(frame);
    QString key = QStringLiteral("frame");
    bool still = true;
    for (const auto* layer : active) {
        key += layer->id;
        const auto& s = layer->settings;
        if (layer->kind == "video" || s.value("animation", "none") != "none" ||
            s.value("transition", "none") != "none") still = false;
    }
    if (still && lastStillKey_ == key && size == lastFrame_.size()) return lastFrame_;
    QImage result(size, QImage::Format_RGB32);
    result.fill(Qt::black);
    QPainter painter(&result);
    const QSize displaySize(qRound(size.width() * toDouble(plan.pixelAspect)), size.height());
    painter.scale(double(size.width()) / displaySize.width(), 1.0);
    painter.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing | QPainter::TextAntialiasing);
    for (const auto* layer : active) {
        QImage image;
        if (layer->visual()) {
            const auto original = source(*layer, frame);
            if (original.isNull()) { still = false; continue; }
            if (prepared_.size() >= 6 && !prepared_.contains(layer->id)) prepared_.clear();
            auto& entry = prepared_[layer->id];
            if (entry.imageKey != original.cacheKey() || entry.settings != layer->settings) {
                entry.imageKey = original.cacheKey();
                entry.settings = layer->settings;
                entry.pixels = ColorTable(entry.settings).apply(original);
            }
            image = entry.pixels;
        }
        painter.save();
        drawVisual(painter, displaySize, *layer, image, frame, plan.rate());
        painter.restore();
    }
    painter.end();
    lastStillKey_ = still ? key : QString{};
    lastFrame_ = result;
    return result;
}

} // namespace de::media
