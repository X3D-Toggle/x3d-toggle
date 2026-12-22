#include "popup_telemetry.hpp"

#include "../lib/theme.hpp"

#include "../lib/widgets.hpp"
#include "libc.h"
#include "telemetry_visual.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>

namespace {

constexpr int kHistLen = 60;
constexpr double kPi = 3.14159265358979323846;

const std::array<QColor, TELEMETRY_VISUAL_MAX_METRICS> kPalette = {
    QColor(232, 97, 26),   // #e8611a Ryzen Orange
    QColor(61, 174, 233),  // #3daee9 Plasma Cyan
    QColor(74, 222, 128),  // #4ade80 Emerald
    QColor(245, 158, 11),  // #f59e0b Amber Gold
    QColor(167, 139, 250), // #a78bfa Violet
    QColor(248, 113, 113), // #f87171 Coral Red
};

modelSTATE snapshotModelState(const ModelViewState &view)
{
    modelSTATE model;
    memset(&model, 0, sizeof(model));
    model.connected = view.connected ? 1 : 0;
    model.total_cores = view.totalCores;
    model.ccd1_start = view.ccd1Start;
    model.aod_supported = view.aodSupported ? 1 : 0;
    snprintf(model.cache_mask, sizeof(model.cache_mask), "%s",
             view.cacheMask.toUtf8().constData());
    snprintf(model.frequency_mask, sizeof(model.frequency_mask), "%s",
             view.frequencyMask.toUtf8().constData());
    snprintf(model.ppt, sizeof(model.ppt), "%s",
             view.ppt.toUtf8().constData());
    snprintf(model.tdc, sizeof(model.tdc), "%s",
             view.tdc.toUtf8().constData());
    snprintf(model.edc, sizeof(model.edc), "%s",
             view.edc.toUtf8().constData());
    snprintf(model.mem, sizeof(model.mem), "%s",
             view.memory.toUtf8().constData());
    snprintf(model.cpu_throttled, sizeof(model.cpu_throttled), "%s",
             view.cpuThrottled.toUtf8().constData());
    snprintf(model.driver, sizeof(model.driver), "%s",
             view.driver.toUtf8().constData());
    snprintf(model.governor, sizeof(model.governor), "%s",
             view.governor.toUtf8().constData());
    snprintf(model.epp, sizeof(model.epp), "%s",
             view.epp.toUtf8().constData());
    snprintf(model.boost, sizeof(model.boost), "%s",
             view.boost.toUtf8().constData());
    return model;
}

QString titleForKind(TelemetryKind kind)
{
    switch (kind) {
    case TelemetryKind::Gpu:
        return QStringLiteral("GPU Live Telemetry Visualizer");
    case TelemetryKind::Aod:
        return QStringLiteral("AOD Live Telemetry Visualizer");
    case TelemetryKind::Cpu:
    default:
        return QStringLiteral("CPU Live Telemetry Visualizer");
    }
}

QString formatRowsText(const visualDATA &sample)
{
    const int keyWidth =
        sample.key_column_width > 0 ? static_cast<int>(sample.key_column_width)
                                    : 14;
    QStringList lines;
    const size_t rows = std::min<size_t>(sample.row_count,
                                         TELEMETRY_VISUAL_MAX_ROWS);
    for (size_t i = 0; i < rows; ++i) {
        const QString key =
            QString::fromUtf8(sample.row_keys[i]).leftJustified(keyWidth);
        const QString value = QString::fromUtf8(sample.row_values[i]);
        lines.push_back(QStringLiteral("%1  %2").arg(key, value));
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

class TelemetryCanvas final : public QWidget {
public:
    explicit TelemetryCanvas(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumSize(520, 320);
    }

    void setMode(unsigned mode)
    {
        m_mode = mode;
        update();
    }

    void resetHistory()
    {
        m_histCount = 0;
        m_histHead = 0;
        for (auto &series : m_hist)
            series.fill(0.0);
        update();
    }

    void pushSample(const visualDATA &sample)
    {
        const size_t count = std::min<size_t>(sample.metric_count,
                                              TELEMETRY_VISUAL_MAX_METRICS);
        m_metricCount = static_cast<unsigned>(count);
        for (size_t i = 0; i < count; ++i) {
            m_metrics[i] = sample.metrics[i];
            const double val = std::max(0.0, m_metrics[i].value);
            const double maxVal =
                m_metrics[i].maximum > 0.0 ? m_metrics[i].maximum : 100.0;
            m_metrics[i].value = val;
            m_metrics[i].maximum = maxVal;
            m_pct[i] = std::clamp(val / maxVal, 0.0, 1.0);
            m_hist[i][m_histHead] = m_pct[i];
        }
        m_histHead = (m_histHead + 1) % kHistLen;
        if (m_histCount < kHistLen)
            ++m_histCount;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = rect();
        p.fillRect(r, QColor(12, 14, 18, 235));
        p.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 10.0, 10.0);

        if (m_metricCount == 0) {
            p.setPen(QColor(180, 188, 196));
            p.drawText(r, Qt::AlignCenter,
                       QStringLiteral("Waiting for live telemetry..."));
            return;
        }

        switch (m_mode) {
        case TELEMETRY_VISUAL_GRAPH:
            drawGraph(p, r.width(), r.height());
            break;
        case TELEMETRY_VISUAL_PIE:
            drawPie(p, r.width(), r.height());
            break;
        case TELEMETRY_VISUAL_CHART:
            drawChart(p, r.width(), r.height());
            break;
        case TELEMETRY_VISUAL_BREAKDOWN:
            drawBreakdown(p, r.width(), r.height());
            break;
        case TELEMETRY_VISUAL_POLYGON:
            drawPolygon(p, r.width(), r.height());
            break;
        case TELEMETRY_VISUAL_RING:
            drawConcentricRing(p, r.width(), r.height());
            break;
        default:
            drawGraph(p, r.width(), r.height());
            break;
        }
    }

private:
    QFont monoFont(int pixelSize, bool bold = true) const
    {
        QFont f(QStringLiteral("Share Tech Mono"));
        f.setStyleHint(QFont::Monospace);
        f.setPixelSize(pixelSize);
        f.setBold(bold);
        return f;
    }

    void drawGraph(QPainter &p, double w, double h) const
    {
        const double padL = 44.0, padR = 16.0, padT = 46.0, padB = 24.0;
        const double gw = w - padL - padR;
        const double gh = h - padT - padB;
        if (gw < 40.0 || gh < 40.0)
            return;

        p.setFont(monoFont(11));
        double lx = padL;
        double ly = 18.0;
        for (unsigned i = 0; i < m_metricCount; ++i) {
            p.fillRect(QRectF(lx, ly - 8.0, 9.0, 9.0), kPalette[i]);
            p.setPen(QColor(232, 236, 240, 240));
            const QString item = QStringLiteral("%1 %2%3")
                                     .arg(QString::fromUtf8(m_metrics[i].name))
                                     .arg(m_metrics[i].value, 0, 'f', 0)
                                     .arg(QString::fromUtf8(m_metrics[i].unit));
            p.drawText(QPointF(lx + 13.0, ly), item);
            lx += (w - padL - padR) / 3.0;
            if ((i + 1) % 3 == 0) {
                lx = padL;
                ly += 16.0;
            }
        }

        p.setFont(monoFont(10));
        for (int g = 0; g <= 4; ++g) {
            const double frac = static_cast<double>(g) / 4.0;
            const double y = padT + gh * (1.0 - frac);
            p.setPen(QPen(QColor(255, 255, 255, 26), 1.0));
            p.drawLine(QPointF(padL, y), QPointF(padL + gw, y));
            p.setPen(QColor(184, 194, 204, 215));
            p.drawText(QPointF(6.0, y + 3.5),
                       QStringLiteral("%1%").arg(g * 25));
        }

        if (m_histCount < 2)
            return;

        const unsigned n = m_histCount;
        const unsigned start = (m_histHead + kHistLen - n) % kHistLen;

        QPainterPath fillPath;
        for (unsigned s = 0; s < n; ++s) {
            const unsigned slot = (start + s) % kHistLen;
            const double x =
                padL + gw * (static_cast<double>(s) / (kHistLen - 1));
            const double y = padT + gh * (1.0 - m_hist[0][slot]);
            if (s == 0)
                fillPath.moveTo(x, y);
            else
                fillPath.lineTo(x, y);
        }
        const double xLast =
            padL + gw * (static_cast<double>(n - 1) / (kHistLen - 1));
        fillPath.lineTo(xLast, padT + gh);
        fillPath.lineTo(padL, padT + gh);
        fillPath.closeSubpath();
        QColor fillColor = kPalette[0];
        fillColor.setAlpha(42);
        p.fillPath(fillPath, fillColor);

        for (unsigned i = 0; i < m_metricCount; ++i) {
            QPainterPath linePath;
            for (unsigned s = 0; s < n; ++s) {
                const unsigned slot = (start + s) % kHistLen;
                const double x =
                    padL + gw * (static_cast<double>(s) / (kHistLen - 1));
                const double y = padT + gh * (1.0 - m_hist[i][slot]);
                if (s == 0)
                    linePath.moveTo(x, y);
                else
                    linePath.lineTo(x, y);
            }
            QColor col = kPalette[i];
            col.setAlpha(i == 0 ? 255 : 215);
            p.setPen(QPen(col, i == 0 ? 2.4 : 1.7, Qt::SolidLine,
                          Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(linePath);
        }
    }

    void drawPie(QPainter &p, double w, double h) const
    {
        const double cx = w * 0.34;
        const double cy = h * 0.50;
        const double r = std::min(w * 0.28, h * 0.40);
        if (r < 20.0)
            return;

        double total = 0.0;
        for (unsigned i = 0; i < m_metricCount; ++i)
            total += std::max(m_pct[i], 0.02);

        const QRectF circle(cx - r, cy - r, r * 2.0, r * 2.0);
        double startDeg = 90.0;
        for (unsigned i = 0; i < m_metricCount; ++i) {
            const double weight = std::max(m_pct[i], 0.02);
            const double spanDeg = (weight / total) * 360.0;
            QColor col = kPalette[i];
            col.setAlpha(232);
            p.setBrush(col);
            p.setPen(QPen(QColor(20, 23, 28, 240), 2.0));
            p.drawPie(circle, static_cast<int>(std::lround(startDeg * 16.0)),
                      static_cast<int>(std::lround(-spanDeg * 16.0)));
            startDeg -= spanDeg;
        }

        double lx = w * 0.62;
        double ly = cy - static_cast<double>(m_metricCount) * 14.0 + 8.0;
        p.setFont(monoFont(12));
        for (unsigned i = 0; i < m_metricCount; ++i) {
            const double share =
                (std::max(m_pct[i], 0.02) / total) * 100.0;
            p.fillRect(QRectF(lx, ly - 10.0, 12.0, 12.0), kPalette[i]);
            p.setPen(QColor(235, 240, 245, 242));
            const QString name =
                QString::fromUtf8(m_metrics[i].name).leftJustified(11);
            const QString txt =
                QStringLiteral("%1 %2%3 (%4%)")
                    .arg(name)
                    .arg(m_metrics[i].value, 0, 'f', 1)
                    .arg(QString::fromUtf8(m_metrics[i].unit))
                    .arg(share, 0, 'f', 0);
            p.drawText(QPointF(lx + 18.0, ly), txt);
            ly += 28.0;
        }
    }

    void drawChart(QPainter &p, double w, double h) const
    {
        const double padL = 44.0, padR = 20.0, padT = 32.0, padB = 46.0;
        const double gw = w - padL - padR;
        const double gh = h - padT - padB;
        if (gw < 40.0 || gh < 40.0)
            return;

        p.setFont(monoFont(10));
        for (int g = 0; g <= 4; ++g) {
            const double frac = static_cast<double>(g) / 4.0;
            const double y = padT + gh * (1.0 - frac);
            p.setPen(QPen(QColor(255, 255, 255, 26), 1.0));
            p.drawLine(QPointF(padL, y), QPointF(padL + gw, y));
            p.setPen(QColor(184, 194, 204, 215));
            p.drawText(QPointF(6.0, y + 3.5),
                       QStringLiteral("%1%").arg(g * 25));
        }

        const double slotW = gw / static_cast<double>(m_metricCount);
        const double barW = std::min(slotW * 0.56, 56.0);
        for (unsigned i = 0; i < m_metricCount; ++i) {
            const double cx = padL + slotW * (static_cast<double>(i) + 0.5);
            const double bh = std::max(gh * m_pct[i], 3.0);
            const double bx = cx - barW * 0.5;
            const double by = padT + gh - bh;

            p.fillRect(QRectF(bx, padT, barW, gh), QColor(255, 255, 255, 14));
            QColor col = kPalette[i];
            col.setAlpha(232);
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawRoundedRect(QRectF(bx, by, barW, bh), 4.0, 4.0);

            const QString valLbl =
                QStringLiteral("%1%2")
                    .arg(m_metrics[i].value, 0, 'f', 0)
                    .arg(QString::fromUtf8(m_metrics[i].unit));
            p.setFont(monoFont(11));
            p.setPen(QColor(242, 245, 250, 245));
            p.drawText(QRectF(cx - slotW * 0.5, by - 20.0, slotW, 18.0),
                       Qt::AlignHCenter | Qt::AlignBottom, valLbl);

            p.setFont(monoFont(10));
            p.setPen(QColor(200, 210, 220, 230));
            p.drawText(QRectF(cx - slotW * 0.5, padT + gh + 6.0, slotW, 20.0),
                       Qt::AlignHCenter | Qt::AlignTop,
                       QString::fromUtf8(m_metrics[i].name));
        }
    }

    void drawBreakdown(QPainter &p, double w, double h) const
    {
        const double padX = 24.0;
        const double rowH = (h - 24.0) / static_cast<double>(m_metricCount);
        const double barH = std::min(16.0, rowH * 0.34);

        p.setFont(monoFont(12));
        for (unsigned i = 0; i < m_metricCount; ++i) {
            const double y0 = 14.0 + static_cast<double>(i) * rowH;
            p.setPen(QColor(235, 240, 245, 242));
            p.drawText(QPointF(padX, y0 + 14.0),
                       QString::fromUtf8(m_metrics[i].name));

            const QString rtxt =
                QStringLiteral("%1 / %2 %3 (%4%)")
                    .arg(m_metrics[i].value, 0, 'f', 1)
                    .arg(m_metrics[i].maximum, 0, 'f', 0)
                    .arg(QString::fromUtf8(m_metrics[i].unit))
                    .arg(m_pct[i] * 100.0, 0, 'f', 0);
            p.setPen(kPalette[i]);
            p.drawText(QRectF(padX, y0, w - 2.0 * padX, 18.0),
                       Qt::AlignRight | Qt::AlignVCenter, rtxt);

            const double bw = w - 2.0 * padX;
            const double by = y0 + 22.0;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 26));
            p.drawRoundedRect(QRectF(padX, by, bw, barH), 4.0, 4.0);

            QColor col = kPalette[i];
            col.setAlpha(235);
            p.setBrush(col);
            p.drawRoundedRect(
                QRectF(padX, by, std::max(bw * m_pct[i], 4.0), barH), 4.0, 4.0);
        }
    }

    void drawPolygon(QPainter &p, double w, double h) const
    {
        if (m_metricCount < 3) {
            drawBreakdown(p, w, h);
            return;
        }
        const unsigned n = m_metricCount;
        const double cx = w * 0.50;
        const double cy = h * 0.52;
        const double r = std::min(w, h) * 0.33;
        if (r < 24.0)
            return;

        p.setPen(QPen(QColor(255, 255, 255, 32), 1.0));
        p.setBrush(Qt::NoBrush);
        for (int ring = 1; ring <= 4; ++ring) {
            const double rr = r * (static_cast<double>(ring) / 4.0);
            QPolygonF poly;
            for (unsigned i = 0; i < n; ++i) {
                const double ang =
                    -kPi / 2.0 + (2.0 * kPi * static_cast<double>(i)) / n;
                poly << QPointF(cx + cos(ang) * rr,
                                cy + sin(ang) * rr);
            }
            p.drawPolygon(poly);
        }

        p.setFont(monoFont(11));
        const QFontMetrics fm(p.font());
        for (unsigned i = 0; i < n; ++i) {
            const double ang =
                -kPi / 2.0 + (2.0 * kPi * static_cast<double>(i)) / n;
            p.setPen(QPen(QColor(255, 255, 255, 36), 1.0));
            p.drawLine(QPointF(cx, cy),
                       QPointF(cx + cos(ang) * r,
                               cy + sin(ang) * r));

            const QString lbl =
                QStringLiteral("%1 (%2%3)")
                    .arg(QString::fromUtf8(m_metrics[i].name))
                    .arg(m_metrics[i].value, 0, 'f', 0)
                    .arg(QString::fromUtf8(m_metrics[i].unit));
            const double tw = fm.horizontalAdvance(lbl);
            double lx = cx + cos(ang) * (r + 16.0);
            double ly = cy + sin(ang) * (r + 16.0);
            if (cos(ang) < -0.25)
                lx -= tw;
            else if (fabs(cos(ang)) <= 0.25)
                lx -= tw * 0.5;
            if (sin(ang) > 0.25)
                ly += fm.ascent() * 0.5;
            p.setPen(QColor(230, 238, 245, 242));
            p.drawText(QPointF(lx, ly), lbl);
        }

        QPolygonF dataPoly;
        for (unsigned i = 0; i < n; ++i) {
            const double ang =
                -kPi / 2.0 + (2.0 * kPi * static_cast<double>(i)) / n;
            const double rr = r * std::max(m_pct[i], 0.06);
            dataPoly << QPointF(cx + cos(ang) * rr,
                                cy + sin(ang) * rr);
        }
        QColor fillCol = kPalette[0];
        fillCol.setAlpha(72);
        p.setBrush(fillCol);
        p.setPen(QPen(kPalette[0], 2.2));
        p.drawPolygon(dataPoly);

        p.setPen(Qt::NoPen);
        for (unsigned i = 0; i < n; ++i) {
            p.setBrush(kPalette[i]);
            p.drawEllipse(dataPoly.at(static_cast<qsizetype>(i)), 4.0, 4.0);
        }
    }

    void drawConcentricRing(QPainter &p, double w, double h) const
    {
        const unsigned n = m_metricCount;
        const double cx = w * 0.34;
        const double cy = h * 0.50;
        const double maxR = std::min(w * 0.28, h * 0.42);
        const double ringStep = (maxR * 0.72) / static_cast<double>(n);
        const double lw = std::max(ringStep * 0.64, 5.0);
        const int startAngle = 225 * 16; // -135 deg in Qt (CCW from 3 o'clock)
        const int spanAngle = -270 * 16; // 270 deg clockwise

        for (unsigned i = 0; i < n; ++i) {
            const double r = maxR - static_cast<double>(i) * ringStep;
            if (r < 12.0)
                break;
            const QRectF arcRect(cx - r, cy - r, r * 2.0, r * 2.0);
            p.setPen(QPen(QColor(255, 255, 255, 28), lw, Qt::SolidLine,
                          Qt::RoundCap));
            p.drawArc(arcRect, startAngle, spanAngle);

            QColor col = kPalette[i];
            col.setAlpha(242);
            p.setPen(QPen(col, lw, Qt::SolidLine, Qt::RoundCap));
            const int sweep = static_cast<int>(
                std::lround(spanAngle * std::max(m_pct[i], 0.015)));
            p.drawArc(arcRect, startAngle, sweep);
        }

        const QString centerTxt =
            QStringLiteral("%1%2")
                .arg(m_metrics[0].value, 0, 'f', 0)
                .arg(QString::fromUtf8(m_metrics[0].unit));
        p.setFont(monoFont(16));
        p.setPen(QColor(242, 247, 252, 245));
        p.drawText(QRectF(cx - 48.0, cy - 14.0, 96.0, 28.0), Qt::AlignCenter,
                   centerTxt);

        double lx = w * 0.62;
        double ly = cy - static_cast<double>(n) * 14.0 + 8.0;
        p.setFont(monoFont(12));
        for (unsigned i = 0; i < n; ++i) {
            p.setPen(Qt::NoPen);
            p.setBrush(kPalette[i]);
            p.drawEllipse(QPointF(lx + 5.0, ly - 4.0), 5.0, 5.0);
            p.setPen(QColor(235, 240, 245, 242));
            const QString name =
                QString::fromUtf8(m_metrics[i].name).leftJustified(11);
            const QString txt =
                QStringLiteral("%1 %2%3 (%4%)")
                    .arg(name)
                    .arg(m_metrics[i].value, 0, 'f', 1)
                    .arg(QString::fromUtf8(m_metrics[i].unit))
                    .arg(m_pct[i] * 100.0, 0, 'f', 0);
            p.drawText(QPointF(lx + 18.0, ly), txt);
            ly += 28.0;
        }
    }

    unsigned m_mode{TELEMETRY_VISUAL_GRAPH};
    unsigned m_metricCount{0};
    std::array<visualMETRIC, TELEMETRY_VISUAL_MAX_METRICS> m_metrics{};
    std::array<double, TELEMETRY_VISUAL_MAX_METRICS> m_pct{};
    std::array<std::array<double, kHistLen>, TELEMETRY_VISUAL_MAX_METRICS>
        m_hist{};
    unsigned m_histCount{0};
    unsigned m_histHead{0};
};

TelemetryDialog::TelemetryDialog(Controller *controller, QWidget *parent)
    : TelemetryDialog(controller, TelemetryKind::Cpu, nullptr, parent)
{
}

TelemetryDialog::TelemetryDialog(Controller *controller, TelemetryKind kind,
                                 const gpuDEVICE *gpu, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
    , m_kind(kind)
{
    unsigned discoveredPreferred = 0;
    if (gpu) {
        m_gpu = *gpu;
        m_hasGpu = true;
    }
    if (kind == TelemetryKind::Gpu) {
        std::array<gpuDEVICE, 16> found{};
        const size_t count =
            gpu_telemetry_discover(found.data(), found.size(),
                                   &discoveredPreferred);
        m_gpus.clear();
        m_gpus.reserve(static_cast<qsizetype>(count));
        for (size_t i = 0; i < count; ++i)
            m_gpus.push_back(found[i]);
        if (!m_hasGpu && count > 0) {
            m_gpu = found[discoveredPreferred < count ? discoveredPreferred : 0];
            m_hasGpu = true;
        }
    }

    setWindowTitle(titleForKind(m_kind));
    setMinimumSize(680, 460);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(12);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(10);

    m_subtitle = new QLabel(QStringLiteral("Live telemetry"), this);
    m_subtitle->setProperty("muted", true);
    m_subtitle->setWordWrap(true);
    topRow->addWidget(m_subtitle, 1);

    if (m_kind == TelemetryKind::Cpu) {
        m_cpuScope = new QComboBox(this);
        styleComboBoxPopup(m_cpuScope);
        const modelSTATE initModel =
            snapshotModelState(m_controller->modelState());
        const int coreCount = cpu_telemetry_core_count(&initModel);
        m_cpuScope->addItem(QStringLiteral("All Cores"));
        m_cpuScope->addItem(QStringLiteral("Per Die"));
        for (int core = 0; core < coreCount; ++core)
            m_cpuScope->addItem(QStringLiteral("Core #%1").arg(core));
        connect(m_cpuScope, qOverload<int>(&QComboBox::currentIndexChanged),
                this, [this](int) {
                    if (m_canvas)
                        m_canvas->resetHistory();
                    pollSample();
                });
        topRow->addWidget(m_cpuScope);
    } else if (m_kind == TelemetryKind::Gpu) {
        const size_t count = static_cast<size_t>(m_gpus.size());
        int initialIndex =
            (discoveredPreferred < count)
                ? static_cast<int>(discoveredPreferred)
                : 0;
        if (m_hasGpu) {
            bool matched = false;
            for (int i = 0; i < m_gpus.size(); ++i) {
                const gpuDEVICE &cand = m_gpus.at(i);
                if ((m_gpu.hwmon_path[0] &&
                     strcmp(cand.hwmon_path, m_gpu.hwmon_path) == 0) ||
                    (m_gpu.card_name[0] &&
                     strcmp(cand.card_name, m_gpu.card_name) == 0) ||
                    (m_gpu.pci_slot[0] &&
                     strcmp(cand.pci_slot, m_gpu.pci_slot) == 0)) {
                    initialIndex = i;
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                initialIndex = m_gpus.size();
                m_gpus.push_back(m_gpu);
            }
        }
        if (!m_gpus.isEmpty()) {
            m_gpu = m_gpus.at(initialIndex);
            m_hasGpu = true;
            m_gpuSelect = new QComboBox(this);
            styleComboBoxPopup(m_gpuSelect);
            for (const gpuDEVICE &dev : m_gpus) {
                const char *text =
                    dev.label[0] ? dev.label : dev.card_name;
                m_gpuSelect->addItem(QString::fromUtf8(text));
            }
            m_gpuSelect->setCurrentIndex(initialIndex);
            connect(m_gpuSelect,
                    qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this](int idx) {
                        if (idx >= 0 && idx < m_gpus.size()) {
                            m_gpu = m_gpus.at(idx);
                            m_hasGpu = true;
                            if (m_canvas)
                                m_canvas->resetHistory();
                            pollSample();
                        }
                    });
            topRow->addWidget(m_gpuSelect);
        }
    }

    m_modeSelect = new QComboBox(this);
    styleComboBoxPopup(m_modeSelect);
    for (unsigned i = 0; i < TELEMETRY_VISUAL_MODE_COUNT; ++i)
        m_modeSelect->addItem(
            QString::fromUtf8(telemetry_visual_mode_name(i)));
    m_modeSelect->setCurrentIndex(TELEMETRY_VISUAL_GRAPH);
    topRow->addWidget(m_modeSelect);
    root->addLayout(topRow);

    m_stack = new QStackedWidget(this);

    auto *textFrame = new QFrame(this);
    textFrame->setObjectName(QStringLiteral("telemetryTextCard"));
    auto *textLayout = new QVBoxLayout(textFrame);
    textLayout->setContentsMargins(16, 16, 16, 16);
    m_textView = new QLabel(QStringLiteral("Loading..."), textFrame);
    m_textView->setProperty("telemetryValue", true);
    m_textView->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_textView->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_textView->setWordWrap(true);
    textLayout->addWidget(m_textView, 1);

    m_canvas = new TelemetryCanvas(this);
    m_canvas->setMode(TELEMETRY_VISUAL_GRAPH);

    m_stack->addWidget(textFrame);
    m_stack->addWidget(m_canvas);
    m_stack->setCurrentIndex(1);
    root->addWidget(m_stack, 1);

    connect(m_modeSelect, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                if (idx <= TELEMETRY_VISUAL_TEXT) {
                    m_stack->setCurrentIndex(0);
                } else {
                    m_canvas->setMode(static_cast<unsigned>(idx));
                    m_stack->setCurrentIndex(1);
                }
            });

    auto *bottomRow = new QHBoxLayout();
    auto *refresh = new SweepButton(QStringLiteral("Refresh"), this);
    refresh->setProperty("popupAction", true);
    refresh->setEnabled(!m_controller->busy());
    connect(refresh, &QPushButton::clicked, this, [this] {
        (void)m_controller->requestRefresh(CARD_PAGE_DASHBOARD);
        pollSample();
    });
    connect(m_controller, &Controller::busyChanged, refresh,
            &QPushButton::setDisabled);
    connect(m_controller, &Controller::refreshCompleted, this,
            [this](int, int, const ModelViewState &,
                   const QVector<CardViewState> &) { pollSample(); });
    bottomRow->addWidget(refresh);
    bottomRow->addStretch(1);

    auto *closeBtn = new SweepButton(QStringLiteral("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    bottomRow->addWidget(closeBtn);
    root->addLayout(bottomRow);

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &TelemetryDialog::pollSample);
    m_timer->start(500);

    pollSample();
}

void TelemetryDialog::pollSample()
{
    visualDATA sample;
    memset(&sample, 0, sizeof(sample));
    bool ok = false;

    if (m_kind == TelemetryKind::Cpu) {
        const modelSTATE model = snapshotModelState(m_controller->modelState());
        const unsigned scope =
            m_cpuScope && m_cpuScope->currentIndex() >= 0
                ? static_cast<unsigned>(m_cpuScope->currentIndex())
                : 0u;
        ok = telemetry_visual_build_cpu(&model, scope, &sample);
    } else if (m_kind == TelemetryKind::Gpu) {
        ok = telemetry_visual_build_gpu(m_hasGpu ? &m_gpu : nullptr, &sample);
    } else {
        const modelSTATE model = snapshotModelState(m_controller->modelState());
        ok = telemetry_visual_build_aod(&model, &sample);
    }

    if (!ok)
        return;

    if (sample.subtitle[0] != '\0')
        m_subtitle->setText(QString::fromUtf8(sample.subtitle));
    if (sample.row_count > 0)
        m_textView->setText(formatRowsText(sample));
    if (m_canvas)
        m_canvas->pushSample(sample);
}
