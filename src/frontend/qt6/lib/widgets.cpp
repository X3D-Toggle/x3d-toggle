#include "widgets.hpp"

#include "buttons.h"
#include "error.h"
#include "sni_core.h"
#include "ycruncher_facade.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QEnterEvent>
#include <QEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSizePolicy>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QPixmap>

#include <algorithm>
#include <limits>

SweepButton::SweepButton(QWidget *parent)
    : QPushButton(parent)
{
    initSweep();
}

SweepButton::SweepButton(const QString &text, QWidget *parent)
    : QPushButton(text, parent)
{
    initSweep();
}

void SweepButton::initSweep()
{
    setCursor(Qt::PointingHandCursor);
    QSizePolicy sp(QSizePolicy::Expanding, QSizePolicy::Minimum);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
    m_anim = new QVariantAnimation(this);
    m_anim->setDuration(650);
    m_anim->setStartValue(-0.35);
    m_anim->setEndValue(1.35);
    m_anim->setEasingCurve(QEasingCurve::OutExpo);
    connect(m_anim, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) {
                m_sweep = value.toReal();
                update();
            });
    connect(m_anim, &QVariantAnimation::finished, this, [this] {
        m_sweeping = false;
        update();
    });
}

QString SweepButton::displayText() const
{
    QString out = text();
    out.replace(QStringLiteral("&&"), QStringLiteral("&"));
    return out;
}

int SweepButton::minOuterHeight() const
{
    if (objectName() == QStringLiteral("sidebarApply") ||
        objectName() == QStringLiteral("sidebarCancel") ||
        objectName() == QStringLiteral("sidebarDefault")) {
        return 30;
    }
    if (property("summaryHint").toBool())
        return 24;
    if (property("popupAction").toBool() ||
        property("oneshotAction").toBool() ||
        property("dangerAction").toBool()) {
        return 38;
    }
    return 36;
}

QColor SweepButton::resolveTextColor() const
{
    const ButtonTextColors c = currentButtonTextColors();
    if (!isEnabled())
        return c.muted;
    if (property("dangerAction").toBool())
        return c.danger;
    if (property("summaryHint").toBool())
        return underMouse() ? c.accent : c.muted;
    if (objectName() == QStringLiteral("sidebarApply"))
        return c.checked;
    if (objectName() == QStringLiteral("sidebarCancel") ||
        objectName() == QStringLiteral("sidebarDefault")) {
        return underMouse() ? c.accent : c.normal;
    }
    if (isDown())
        return c.checked;
    if (property("primaryAction").toBool())
        return c.checked;
    if (property("toggleButton").toBool() && isChecked())
        return c.checked;
    if (property("modeButton").toBool() && property("activeMode").toBool())
        return c.checked;
    if (property("popupAction").toBool())
        return underMouse() ? c.normal : c.popup;
    return c.normal;
}

static int longestWordWidth(const QFontMetrics &fm, const QString &label)
{
    int maxW = 0;
    const QStringList words = label.split(
        QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    for (const QString &w : words) {
        maxW = std::max(
            maxW, std::max(fm.horizontalAdvance(w), fm.boundingRect(w).width()));
    }
    return maxW;
}

static QFont fittedButtonFont(const QFont &base, const QString &label,
                              int availW)
{
    const int targetW = availW - 4;
    if (label.isEmpty() || targetW <= 16)
        return base;
    const QFontMetrics fm(base);
    const int maxWord = longestWordWidth(fm, label);
    if (maxWord <= targetW)
        return base;
    QFont shrunk = base;
    const qreal ratio =
        static_cast<qreal>(targetW) / static_cast<qreal>(maxWord);
    if (shrunk.pointSizeF() > 0.0) {
        qreal pt = std::max(6.5, shrunk.pointSizeF() * ratio);
        shrunk.setPointSizeF(pt);
        while (pt > 6.5 &&
               longestWordWidth(QFontMetrics(shrunk), label) > targetW) {
            pt = std::max(6.5, pt - 0.5);
            shrunk.setPointSizeF(pt);
        }
    } else if (shrunk.pixelSize() > 0) {
        int px = std::max(8, static_cast<int>(shrunk.pixelSize() * ratio));
        shrunk.setPixelSize(px);
        while (px > 8 &&
               longestWordWidth(QFontMetrics(shrunk), label) > targetW) {
            --px;
            shrunk.setPixelSize(px);
        }
    }
    return shrunk;
}

bool SweepButton::hasHeightForWidth() const
{
    return true;
}

int SweepButton::heightForWidth(int width) const
{
    const QString label = displayText();
    const int padX = 12;
    const int padY = 12;
    const int iconW = (!icon().isNull() && !label.isEmpty())
                          ? (iconSize().width() + 6)
                          : 0;
    const int availW = std::max(24, width - padX - iconW);
    const QFontMetrics fm(fittedButtonFont(font(), label, availW));
    const QRect bounds = fm.boundingRect(
        QRect(0, 0, availW, 1000), Qt::AlignCenter | Qt::TextWordWrap, label);
    const int contentH =
        std::max(bounds.height(), icon().isNull() ? 0 : iconSize().height());
    return std::max(minOuterHeight(), contentH + padY);
}

QSize SweepButton::sizeHint() const
{
    const QString label = displayText();
    const int padX = 20;
    const int padY = 12;
    const int iconW = (!icon().isNull() && !label.isEmpty())
                          ? (iconSize().width() + 6)
                          : (icon().isNull() ? 0 : iconSize().width());
    if (width() > 40) {
        return QSize(width(), heightForWidth(width()));
    }
    const QRect single = fontMetrics().boundingRect(
        QRect(0, 0, 1000, 1000), Qt::AlignCenter, label);
    const int w = std::max(44, single.width() + iconW + padX);
    const int h = std::max(minOuterHeight(),
                           std::max(single.height(),
                                    icon().isNull() ? 0 : iconSize().height()) +
                               padY);
    return QSize(w, h);
}

QSize SweepButton::minimumSizeHint() const
{
    const QSizePolicy::Policy hp = sizePolicy().horizontalPolicy();
    const QString label = displayText();
    const int iconW = (!icon().isNull() && !label.isEmpty())
                          ? (iconSize().width() + 6)
                          : (icon().isNull() ? 0 : iconSize().width());
    if (hp == QSizePolicy::Fixed || hp == QSizePolicy::Maximum ||
        hp == QSizePolicy::Minimum) {
        const int padX = 24;
        const int padY = 12;
        const QRect single = fontMetrics().boundingRect(
            QRect(0, 0, 1000, 1000), Qt::AlignCenter, label);
        const int w = std::max(44, single.width() + iconW + padX);
        const int h = std::max(
            minOuterHeight(),
            std::max(single.height(),
                     icon().isNull() ? 0 : iconSize().height()) +
                padY);
        return QSize(w, h);
    }
    const int h = width() > 40 ? heightForWidth(width()) : minOuterHeight();
    if (hp == QSizePolicy::Ignored)
        return QSize(0, h);
    const QFontMetrics fm = fontMetrics();
    const int wordW = longestWordWidth(fm, label);
    const int minW = std::max(44, wordW + iconW + 18);
    return QSize(minW, h);
}

void SweepButton::enterEvent(QEnterEvent *event)
{
    QPushButton::enterEvent(event);
    if (isEnabled() && m_anim) {
        m_sweeping = true;
        m_anim->stop();
        m_anim->start();
    }
}

void SweepButton::leaveEvent(QEvent *event)
{
    QPushButton::leaveEvent(event);
    m_sweeping = false;
    update();
}

void SweepButton::resizeEvent(QResizeEvent *event)
{
    QPushButton::resizeEvent(event);
    if (event && event->oldSize().width() != event->size().width())
        updateGeometry();
}

void SweepButton::paintEvent(QPaintEvent *event)
{
    (void)event;
    QStylePainter p(this);
    QStyleOptionButton opt;
    initStyleOption(&opt);
    opt.text.clear();
    opt.icon = QIcon();
    p.drawControl(QStyle::CE_PushButtonBevel, opt);

    const QRect content = rect().adjusted(5, 5, -5, -5);
    const QString label = displayText();
    const bool hasIcon = !icon().isNull();
    const QSize isz = hasIcon ? iconSize() : QSize();
    const int iconGap = (hasIcon && !label.isEmpty()) ? 6 : 0;

    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(resolveTextColor());

    if (hasIcon && !label.isEmpty()) {
        const int availW = std::max(16, content.width() - isz.width() - iconGap);
        const QFont drawFont = fittedButtonFont(font(), label, availW);
        p.setFont(drawFont);
        const QFontMetrics fm(drawFont);
        const QRect tb = fm.boundingRect(
            QRect(0, 0, availW, content.height() + 200),
            Qt::AlignCenter | Qt::TextWordWrap, label);
        const int blockW = std::min(content.width(),
                                    isz.width() + iconGap + tb.width());
        const int startX = content.left() + (content.width() - blockW) / 2;
        const QRect iconRect(
            startX, content.top() + (content.height() - isz.height()) / 2,
            isz.width(), isz.height());
        icon().paint(&p, iconRect, Qt::AlignCenter,
                     isEnabled() ? QIcon::Normal : QIcon::Disabled);
        const int tx = iconRect.right() + 1 + iconGap;
        const QRect textRect(tx, content.top(),
                             std::max(16, content.right() - tx + 1),
                             content.height());
        p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap,
                   label);
    } else if (hasIcon) {
        icon().paint(&p, content, Qt::AlignCenter,
                     isEnabled() ? QIcon::Normal : QIcon::Disabled);
    } else if (!label.isEmpty()) {
        const QFont drawFont = fittedButtonFont(font(), label, content.width());
        p.setFont(drawFont);
        p.drawText(content, Qt::AlignCenter | Qt::TextWordWrap, label);
    }

    if (!isEnabled() || !m_sweeping || !m_anim ||
        m_anim->state() != QAbstractAnimation::Running)
        return;

    const QRectF bounds = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QPainterPath clip;
    clip.addRoundedRect(bounds, 8.0, 8.0);
    p.setClipPath(clip);

    const qreal w = bounds.width();
    const qreal h = bounds.height();
    const qreal centerX = bounds.left() + m_sweep * w;
    const qreal band = std::max<qreal>(36.0, w * 0.34);
    const qreal slant = h * 0.46;

    QLinearGradient grad(centerX - band, bounds.top(),
                         centerX + band + slant, bounds.bottom());
    grad.setColorAt(0.0, QColor(255, 255, 255, 0));
    grad.setColorAt(0.45, QColor(255, 255, 255, 38));
    grad.setColorAt(0.50, QColor(255, 255, 255, 64));
    grad.setColorAt(0.55, QColor(255, 255, 255, 38));
    grad.setColorAt(1.0, QColor(255, 255, 255, 0));
    p.fillRect(bounds, grad);
}

namespace {

QString itemText(const char *value)
{
    return QString::fromUtf8(value ? value : "");
}

QString escapeMnemonic(QString text)
{
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

void makeOpaqueComboPopup(QComboBox *combo)
{
    styleComboBoxPopup(combo);
}

class CompactLabelComboBox final : public QComboBox {
public:
    using QComboBox::QComboBox;

    QSize sizeHint() const override
    {
        QSize sz = QComboBox::sizeHint();
        int maxText = 0;
        const QFontMetrics fm(font());
        for (int i = 0; i < count(); ++i) {
            QString t = itemText(i);
            const qsizetype p = t.indexOf(QStringLiteral(" ("));
            if (p > 0)
                t = t.left(p).trimmed();
            maxText = std::max(maxText, fm.horizontalAdvance(t));
        }
        if (maxText > 0)
            sz.setWidth(std::max(minimumWidth(), maxText + 52));
        return sz;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        painter.setPen(palette().color(QPalette::Text));
        QStyleOptionComboBox opt;
        initStyleOption(&opt);
        const qsizetype paren = opt.currentText.indexOf(QStringLiteral(" ("));
        if (paren > 0)
            opt.currentText = opt.currentText.left(paren).trimmed();
        painter.drawComplexControl(QStyle::CC_ComboBox, opt);
        painter.drawControl(QStyle::CE_ComboBoxLabel, opt);
    }

    void showPopup() override
    {
        if (QAbstractItemView *v = view()) {
            int maxW = width();
            const QFontMetrics fm(v->font());
            for (int i = 0; i < count(); ++i)
                maxW = std::max(maxW, fm.horizontalAdvance(itemText(i)) + 36);
            v->setMinimumWidth(maxW);
        }
        QComboBox::showPopup();
    }
};

bool validProfileToken(const QString &value)
{
    if (value.isEmpty() || value.size() >= 96)
        return false;
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]+$"));
    return re.match(value).hasMatch();
}

void makeCardClickable(QGroupBox *card, QObject *filter)
{
    if (!card || !filter)
        return;
    card->setProperty("clickable", true);
    card->setCursor(Qt::PointingHandCursor);
    card->installEventFilter(filter);
    for (QWidget *child : card->findChildren<QWidget *>()) {
        if (qobject_cast<QComboBox *>(child) ||
            qobject_cast<QAbstractButton *>(child) ||
            qobject_cast<QLineEdit *>(child))
            continue;
        child->setCursor(Qt::PointingHandCursor);
        child->installEventFilter(filter);
    }
}

QString itemSubtitle(const QString &cardId, const QString &itemId)
{
    static const QHash<QString, QString> kSubtitles = {
        {QStringLiteral("interface-theme/theme"),
         QStringLiteral("Visual stylesheet preset")},
        {QStringLiteral("interface-theme/color"),
         QStringLiteral("Primary accent color override")},
        {QStringLiteral("interface-theme/font"),
         QStringLiteral("Interface typography family")},
        {QStringLiteral("interface-theme/font-size"),
         QStringLiteral("Base interface font size")},
        {QStringLiteral("interface-theme/refresh-interval"),
         QStringLiteral("Live telemetry refresh cadence for dashboards and popups (250–5000 ms)")},
        {QStringLiteral("card-behavior/card-columns"),
         QStringLiteral("Card layout column count on CPU, Thread, Service, Advanced, Developer, Manager, and Extras (1–4)")},
        {QStringLiteral("system-profile/driver"),
         QStringLiteral("amd_pstate operational mode (active / passive / guided)")},
        {QStringLiteral("system-profile/governor"),
         QStringLiteral("CPUFreq scaling policy")},
        {QStringLiteral("system-profile/epp"),
         QStringLiteral("Energy Performance Preference (locked when Dynamic EPP is enabled)")},
        {QStringLiteral("service-behavior/polling-interval"),
         QStringLiteral("Seconds between workload checks (1–10)")},
        {QStringLiteral("service-behavior/load-threshold"),
         QStringLiteral("CPU % to trigger throughput mode (10–90)")},
        {QStringLiteral("service-behavior/detection-level"),
         QStringLiteral("Strict (Steam/GameMode) or Loose")},
        {QStringLiteral("service-behavior/fallback-profile"),
         QStringLiteral("Baseline profile when idle")},
        {QStringLiteral("service-behavior/state"),
         QStringLiteral("Runtime orchestration mode (default / auto / manual)")},
        {QStringLiteral("load-hysteresis/start-stop"),
         QStringLiteral("Consecutive sample count before switching")},
        {QStringLiteral("load-hysteresis/bearing"),
         QStringLiteral("Directional bias between latency and throughput")},
        {QStringLiteral("kernel-settings/burst-penalty-offset"),
         QStringLiteral("BORE interactivity protection offset (0–64)")},
        {QStringLiteral("kernel-settings/cfs-slice"),
         QStringLiteral("Scheduling slice in microseconds (us)")},
        {QStringLiteral("kernel-settings/vm-max-map"),
         QStringLiteral("Max memory map areas (Wine / Proton)")},
        {QStringLiteral("kernel-settings/pcie-aspm"),
         QStringLiteral("Active State Power Management policy")},
        {QStringLiteral("kernel-settings/thp"),
         QStringLiteral("Kernel THP allocation policy")},
        {QStringLiteral("network-settings/qdisc"),
         QStringLiteral("Packet scheduler (fq_codel, cake)")},
        {QStringLiteral("network-settings/tcp-congestion"),
         QStringLiteral("Probed from /proc/sys/net/ipv4/tcp_available_congestion_control")},
        {QStringLiteral("network-settings/buffer-preset"),
         QStringLiteral("Matched rmem/wmem & netdev/syn backlog tuple")},
        {QStringLiteral("network-settings/fastopen"),
         QStringLiteral("Connection initiation mode (0–3)")},
        {QStringLiteral("network-settings/rp-filter"),
         QStringLiteral("0 – Off, 1 – Strict, 2 – Loose")},
        {QStringLiteral("network-settings/server-address"),
         QStringLiteral("Target runtime bind/remote IP")},
        {QStringLiteral("network-settings/server-port"),
         QStringLiteral("Target runtime port (9370)")},
        {QStringLiteral("network-settings/ssh-mode"),
         QStringLiteral("Transport security mode")},
        {QStringLiteral("irq-affinity-topology/affinity-level"),
         QStringLiteral("Thread placement strategy across CCDs")},
        {QStringLiteral("valgrind/analysis-mode"),
         QStringLiteral("full / summary / disabled")},
        {QStringLiteral("valgrind/leak-kinds"),
         QStringLiteral("Target leak classifications")},
        {QStringLiteral("journal-rotation/retention-days"),
         QStringLiteral("Daily log archives retained (1–30)")},
        {QStringLiteral("journal-rotation/max-size"),
         QStringLiteral("Maximum log size before rotation")},
        {QStringLiteral("process-policies/default-policy"),
         QStringLiteral("Profile applied by x3d-run when no rule or --profile flag is given")},
    };
    return kSubtitles.value(cardId + QLatin1Char('/') + itemId);
}

QString subsectionBeforeItem(const QString &cardId, const QString &itemId)
{
    if (cardId == QStringLiteral("network-settings")) {
        if (itemId == QStringLiteral("qdisc"))
            return QStringLiteral("Performance & Throughput");
        if (itemId == QStringLiteral("rp-filter"))
            return QStringLiteral("Security & Filtering");
        if (itemId == QStringLiteral("server-enabled"))
            return QStringLiteral("Remote Management");
    }
    if (cardId == QStringLiteral("irq-vectors") &&
        itemId == QStringLiteral("irq-subsystem")) {
        return QStringLiteral("Hardware Affinity Controls");
    }
    return {};
}

int pillColumnsForCard(const QString &specId)
{
    if (specId == QStringLiteral("network-settings"))
        return 2;
    return 3;
}

void packPillGrid(QGridLayout *grid, const QVector<QWidget *> &widgets,
                  int maxCols)
{
    if (!grid)
        return;
    const int n = static_cast<int>(widgets.size());
    if (n == 0)
        return;
    const int cols = std::clamp(maxCols, 1, 3);
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, c < cols ? 1 : 0);
    for (int idx = 0; idx < n; ++idx) {
        const int r = idx / cols;
        const int c = idx % cols;
        QWidget *w = widgets.at(idx);
        w->setMinimumWidth(0);
        w->setMaximumWidth(QWIDGETSIZE_MAX);
        QSizePolicy sp(n < cols ? QSizePolicy::Expanding : QSizePolicy::Ignored,
                       QSizePolicy::Minimum);
        sp.setHeightForWidth(true);
        w->setSizePolicy(sp);
        grid->addWidget(w, r, c, 1, 1);
    }
    if (n < cols) {
        for (int c = n; c < cols; ++c)
            grid->addItem(
                new QSpacerItem(0, 0, QSizePolicy::Expanding,
                                QSizePolicy::Minimum),
                0, c);
    }
}

void packCompactActionGrid(QGridLayout *grid, const QVector<QWidget *> &widgets,
                           int cols = 3)
{
    if (!grid || widgets.isEmpty())
        return;
    const int effCols = std::clamp(cols, 1, 3);
    for (int c = 0; c < effCols; ++c)
        grid->setColumnStretch(c, 1);
    const int n = static_cast<int>(widgets.size());
    for (int idx = 0; idx < n; ++idx) {
        QWidget *w = widgets.at(idx);
        w->setMinimumWidth(0);
        w->setProperty("compactSingleAction", n == 1);
        QSizePolicy sp(n < effCols ? QSizePolicy::Expanding
                                   : QSizePolicy::Ignored,
                       QSizePolicy::Minimum);
        sp.setHeightForWidth(true);
        w->setSizePolicy(sp);
        grid->addWidget(w, idx / effCols, idx % effCols, 1, 1);
    }
    if (n < effCols) {
        for (int c = n; c < effCols; ++c)
            grid->addItem(
                new QSpacerItem(0, 0, QSizePolicy::Expanding,
                                QSizePolicy::Minimum),
                0, c);
    }
}

QString modeName(cardMODE mode)
{
    switch (mode) {
    case CARD_MODE_CURRENT:
        return QStringLiteral("current");
    case CARD_MODE_STAGED:
        return QStringLiteral("staged");
    case CARD_MODE_IMMEDIATE:
        return QStringLiteral("immediate");
    case CARD_MODE_DANGER:
        return QStringLiteral("danger");
    }
    return QStringLiteral("current");
}

bool boolValue(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QStringLiteral("1") ||
           normalized == QStringLiteral("on") ||
           normalized == QStringLiteral("enabled") ||
           normalized == QStringLiteral("true");
}

QString unitValue(const cardITEM *item, const QString &value)
{
    if (!item || itemText(item->unit).isEmpty() || value.isEmpty() ||
        value == QStringLiteral("N/A"))
        return value;
    const QString unit = itemText(item->unit);
    if (value.contains(unit))
        return value;
    return QStringLiteral("%1 %2").arg(value, unit);
}

} // namespace

struct CardPresenter::ItemState {
    CardState *card{nullptr};
    const cardITEM *item{nullptr};
    QWidget *widget{nullptr};
    QPushButton *toggle{nullptr};
    QComboBox *dropdown{nullptr};
    QSlider *slider{nullptr};
    QSpinBox *number{nullptr};
    QLineEdit *input{nullptr};
    QPushButton *action{nullptr};
    QPlainTextEdit *text{nullptr};
    QString baseline;
    QString value;
    bool dirty{false};
    bool visible{true};
    bool enabled{false};
    bool actionQueued{false};
    int snapshotIndex{-1};
};

struct CardPresenter::CardState {
    struct PillSection {
        QGridLayout *grid{nullptr};
        QVector<ItemState *> items;
    };
    const cardSPEC *spec{nullptr};
    QGroupBox *group{nullptr};
    QVector<PillSection> pillSections;
    QVector<ItemState *> items;
};

namespace {

bool localThemeItem(const cardSPEC *card, const cardITEM *item)
{
    return card && item && card->origin == CARD_ORIGIN_BUILTIN &&
           (itemText(card->id) == QStringLiteral("interface-theme") ||
            itemText(card->id) == QStringLiteral("card-behavior"));
}

bool multiColumnPage(cardPAGE page, PageScope scope)
{
    if (scope == PageScope::DesktopOptions ||
        scope == PageScope::KernelOnly ||
        scope == PageScope::NetworkOnly ||
        scope == PageScope::GamesOnly)
        return false;
    switch (page) {
    case CARD_PAGE_CPU:
    case CARD_PAGE_THREAD:
    case CARD_PAGE_SERVICE:
    case CARD_PAGE_ADVANCED:
    case CARD_PAGE_DEVELOPER:
    case CARD_PAGE_PROFILE:
    case CARD_PAGE_EXTRAS:
        return true;
    default:
        return false;
    }
}

QString pageLayoutKey(cardPAGE page)
{
    switch (page) {
    case CARD_PAGE_CPU:
        return QStringLiteral("cpu");
    case CARD_PAGE_THREAD:
        return QStringLiteral("threads");
    case CARD_PAGE_SERVICE:
        return QStringLiteral("service_settings");
    case CARD_PAGE_ADVANCED:
        return QStringLiteral("advanced");
    case CARD_PAGE_DEVELOPER:
        return QStringLiteral("developer");
    case CARD_PAGE_PROFILE:
        return QStringLiteral("profiles");
    case CARD_PAGE_EXTRAS:
        return QStringLiteral("extras");
    default:
        return {};
    }
}

bool isOneShotActionItem(const cardSPEC *card, const cardITEM *item)
{
    if (!card || !item || item->kind != CARD_ITEM_ACTION)
        return false;
    if (card->mode == CARD_MODE_DANGER)
        return false;
    const QString cid = itemText(card->id);
    const QString iid = itemText(item->id);
    if (cid == QStringLiteral("hardware-modes") ||
        cid == QStringLiteral("lifecycle-modes") ||
        cid == QStringLiteral("system-profile") ||
        iid == QStringLiteral("emergency-override"))
        return false;
    return true;
}

bool localGpuItem(const cardSPEC *card, const cardITEM *item)
{
    if (!card || !item || card->origin != CARD_ORIGIN_BUILTIN ||
        itemText(card->id) != QStringLiteral("gpu-dashboard"))
        return false;
    return item->kind == CARD_ITEM_TELEMETRY ||
           itemText(item->id) == QStringLiteral("gpu-selector");
}

const QStringList &colorLabels()
{
    static const QStringList labels = {
        QStringLiteral("Theme Default"), QStringLiteral("Ryzen Ember"),
        QStringLiteral("Imperial Gold"), QStringLiteral("Plasma Blue"),
        QStringLiteral("Cyber Cyan"), QStringLiteral("Terminal Emerald"),
    };
    return labels;
}

const QStringList &fontLabels()
{
    static const QStringList labels = {
        QStringLiteral("Theme Default"), QStringLiteral("Inter"),
        QStringLiteral("System Sans"), QStringLiteral("Monospace"),
        QStringLiteral("Cinzel"),
    };
    return labels;
}

const QStringList &colorValues()
{
    static const QStringList values = {
        QStringLiteral("theme-default"), QStringLiteral("ember"),
        QStringLiteral("gold"), QStringLiteral("blue"),
        QStringLiteral("cyan"), QStringLiteral("green"),
    };
    return values;
}

const QStringList &fontValues()
{
    static const QStringList values = {
        QStringLiteral("theme-default"), QStringLiteral("inter"),
        QStringLiteral("sans"), QStringLiteral("monospace"),
        QStringLiteral("cinzel"),
    };
    return values;
}

QString localThemeValue(const ThemePreferences &preferences,
                        const QString &itemId)
{
    if (itemId == QStringLiteral("theme")) {
        static const QStringList values = {
            QStringLiteral("obsidian"), QStringLiteral("imperial"),
            QStringLiteral("lact"), QStringLiteral("light"),
            QStringLiteral("dark"), QStringLiteral("system"),
        };
        return values.value(preferences.themeIndex, values.first());
    }
    if (itemId == QStringLiteral("color"))
        return colorValues().value(preferences.colorIndex,
                                   colorValues().first());
    if (itemId == QStringLiteral("font"))
        return fontValues().value(preferences.fontIndex,
                                  fontValues().first());
    if (itemId == QStringLiteral("font-size"))
        return QString::number(preferences.fontSizePt);
    if (itemId == QStringLiteral("refresh-interval"))
        return QString::number(preferences.updateIntervalMs);
    if (itemId == QStringLiteral("card-columns"))
        return QString::number(std::clamp(preferences.cardColumns, 1, 4));
    if (itemId == QStringLiteral("card-reposition"))
        return preferences.cardReposition ? QStringLiteral("1")
                                          : QStringLiteral("0");
    return {};
}

} // namespace

CardPresenter::CardPresenter(Controller *controller, cardPAGE page,
                             PageScope scope, QWidget *parent)
    : QFrame(parent)
    , m_controller(controller)
    , m_page(page)
    , m_scope(scope)
{
    setFrameShape(QFrame::NoFrame);
    setObjectName(QStringLiteral("cardPresenter"));
    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(14);
    layout->setVerticalSpacing(14);
    layout->setAlignment(Qt::AlignTop);
    connect(m_controller, &Controller::refreshCompleted, this,
            &CardPresenter::updateSnapshot);
    connect(m_controller, &Controller::mutationsCompleted, this,
            &CardPresenter::updateMutations);
    connect(m_controller, &Controller::busyChanged, this,
            &CardPresenter::updateBusy);
    buildCards();
}

bool CardPresenter::hasDirty() const noexcept
{
    return dirtyCount() > 0;
}

int CardPresenter::dirtyCount() const
{
    int count = 0;
    for (const CardState *card : m_cards) {
        for (const ItemState *item : card->items) {
            if (item->dirty)
                ++count;
        }
    }
    return count;
}

bool CardPresenter::apply()
{
    if (!applyLocalThemePreferences())
        return false;
    const QVector<MutationRequest> requests = pendingRequests();
    if (requests.isEmpty())
        return !hasDirty();
    if (!m_controller->apply(requests))
        return false;
    return true;
}

bool CardPresenter::applyLocalThemePreferences()
{
    ThemePreferences preferences = loadThemePreferences();
    bool changed = false;
    QVector<ItemState *> applied;

    for (CardState *card : m_cards) {
        if (!card->spec)
            continue;
        const QString cardId = itemText(card->spec->id);
        if (cardId != QStringLiteral("interface-theme") &&
            cardId != QStringLiteral("card-behavior"))
            continue;
        for (ItemState *item : card->items) {
            if (!item->dirty || !localThemeItem(card->spec, item->item))
                continue;
            const QString id = itemText(item->item->id);
            const QString value = controlValue(item);
            if (id == QStringLiteral("theme")) {
                static const QStringList values = {
                    QStringLiteral("obsidian"), QStringLiteral("imperial"),
                    QStringLiteral("lact"), QStringLiteral("light"),
                    QStringLiteral("dark"), QStringLiteral("system"),
                };
                preferences.themeIndex =
                    std::max(0, static_cast<int>(values.indexOf(value)));
            } else if (id == QStringLiteral("color")) {
                preferences.colorIndex =
                    std::max(0, static_cast<int>(
                                      colorValues().indexOf(value)));
            } else if (id == QStringLiteral("font")) {
                preferences.fontIndex =
                    std::max(0, static_cast<int>(
                                      fontValues().indexOf(value)));
            } else if (id == QStringLiteral("font-size")) {
                preferences.fontSizePt = value.toInt();
            } else if (id == QStringLiteral("refresh-interval")) {
                preferences.updateIntervalMs = value.toInt();
            } else if (id == QStringLiteral("card-columns")) {
                preferences.cardColumns =
                    std::clamp(value.toInt(), 1, 4);
            } else if (id == QStringLiteral("card-reposition")) {
                preferences.cardReposition = boolValue(value);
            }
            changed = true;
            applied.push_back(item);
        }
    }

    if (!changed)
        return true;
    if (!saveThemePreferences(preferences))
        return false;
    applyThemePreferences(preferences);
    for (ItemState *item : applied) {
        item->baseline = controlValue(item);
        item->value = item->baseline;
        setItemDirty(item, false);
    }
    emit interfacePreferencesApplied(preferences.updateIntervalMs);
    return true;
}

void CardPresenter::cancel()
{
    for (CardState *card : m_cards) {
        for (ItemState *item : card->items) {
            if (!item->dirty)
                continue;
            item->value = item->baseline;
            item->actionQueued = false;
            setControlValue(item, item->value);
            setItemDirty(item, false);
        }
    }
}

void CardPresenter::defaultValues()
{
    for (CardState *card : m_cards) {
        for (ItemState *item : card->items) {
            if (!item->item || !item->enabled ||
                item->item->kind == CARD_ITEM_TELEMETRY ||
                item->item->kind == CARD_ITEM_TOPOLOGY ||
                item->item->kind == CARD_ITEM_LOG ||
                item->item->kind == CARD_ITEM_ACTION)
                continue;

            QString value = itemText(item->item->default_value);
            if (value.isEmpty() && item->item->kind == CARD_ITEM_TOGGLE)
                value = itemText(item->item->value_off);
            if (value.isEmpty() &&
                (item->item->kind == CARD_ITEM_SLIDER ||
                 item->item->kind == CARD_ITEM_NUMBER)) {
                value = QString::number(item->item->minimum);
            }
            if (value.isEmpty() && item->dropdown &&
                item->dropdown->count() > 0)
                value = item->dropdown->itemData(0).toString();
            if (!value.isEmpty()) {
                setControlValue(item, value);
                changed(item);
            }
        }
    }
}

bool CardPresenter::setItemValue(const QString &cardId, const QString &itemId,
                                 const QString &value)
{
    for (CardState *card : m_cards) {
        if (itemText(card->spec->id) != cardId)
            continue;
        for (ItemState *item : card->items) {
            if (itemText(item->item->id) != itemId)
                continue;
            if (!item->enabled || !item->visible)
                return false;
            setControlValue(item, value);
            changed(item);
            return true;
        }
    }
    return false;
}

int CardPresenter::cardWidgetCount() const
{
    return m_cards.size() + m_dashboardCards.size();
}

int CardPresenter::itemWidgetCount() const
{
    int count = m_dashboardItemCount;
    for (const CardState *card : m_cards)
        count += card->items.size();
    return count;
}

bool CardPresenter::rendersKind(cardITEM_KIND kind) const
{
    for (const CardState *card : m_cards) {
        for (const ItemState *item : card->items) {
            if (item->item->kind == kind && item->widget)
                return true;
        }
    }
    return false;
}

cardPAGE CardPresenter::page() const noexcept
{
    return m_page;
}

const gpuDEVICE *CardPresenter::selectedGpu() const noexcept
{
    if (m_gpus.isEmpty() ||
        m_selectedGpu >= static_cast<unsigned>(m_gpus.size()))
        return nullptr;
    return &m_gpus.at(static_cast<qsizetype>(m_selectedGpu));
}

void CardPresenter::refreshLayout()
{
    relayoutCards(true);
}

void CardPresenter::updateSnapshot(
    int page, int error, const ModelViewState &model,
    const QVector<CardViewState> &cards)
{
    if (static_cast<cardPAGE>(page) != m_page)
        return;
    updateDashboardSnapshot(model);
    if (m_page == CARD_PAGE_GPU)
        updateGpuTelemetry();

    if (m_devModeToggle && !m_busy) {
        if (m_devModeToggle->isChecked() != model.developerEnabled) {
            QSignalBlocker blocker(m_devModeToggle);
            m_devModeToggle->setChecked(model.developerEnabled);
        }
        if (!m_devModeToggle->isEnabled())
            m_devModeToggle->setEnabled(true);
    }
    const bool showYcControls =
        yc_build_verified() &&
        (model.developerEnabled || model.forceUnsupported);
    if (m_ycEnableToggle) {
        if (m_ycEnableToggle->isVisible() != showYcControls)
            m_ycEnableToggle->setVisible(showYcControls);
        const bool ycOn = yc_state_is_enabled();
        if (m_ycEnableToggle->isChecked() != ycOn) {
            QSignalBlocker blocker(m_ycEnableToggle);
            m_ycEnableToggle->setChecked(ycOn);
        }
    }
    if (m_ycBinaryCard && m_ycBinaryCard->isVisible() != showYcControls) {
        m_ycBinaryCard->setVisible(showYcControls);
        relayoutCards(true);
    }
    if (m_serviceAdvToggle && !m_busy) {
        if (m_serviceAdvToggle->isChecked() != model.advancedEnabled) {
            QSignalBlocker blocker(m_serviceAdvToggle);
            m_serviceAdvToggle->setChecked(model.advancedEnabled);
        }
        if (!m_serviceAdvToggle->isEnabled())
            m_serviceAdvToggle->setEnabled(true);
    }
    if (m_serviceBootToggle && !m_busy) {
        bool bootOn = false;
        for (const CardViewState &candidate : cards) {
            if (candidate.id != QStringLiteral("lifecycle-modes"))
                continue;
            for (const ItemViewState &iv : candidate.items) {
                if (iv.id == QStringLiteral("boot-persistence")) {
                    bootOn = boolValue(iv.value);
                    break;
                }
            }
        }
        if (m_serviceBootToggle->isChecked() != bootOn) {
            QSignalBlocker blocker(m_serviceBootToggle);
            m_serviceBootToggle->setChecked(bootOn);
        }
        if (!m_serviceBootToggle->isEnabled())
            m_serviceBootToggle->setEnabled(true);
    }
    if (m_serviceAutostartToggle) {
        const bool autostartOn = sni_autostart_is_enabled(nullptr) != 0;
        if (m_serviceAutostartToggle->isChecked() != autostartOn) {
            QSignalBlocker blocker(m_serviceAutostartToggle);
            m_serviceAutostartToggle->setChecked(autostartOn);
        }
        if (!m_serviceAutostartToggle->isEnabled())
            m_serviceAutostartToggle->setEnabled(true);
    }
    if (m_devForceUnsupportedToggle && !m_busy) {
        if (m_devForceUnsupportedToggle->isChecked() !=
            model.forceUnsupported) {
            QSignalBlocker blocker(m_devForceUnsupportedToggle);
            m_devForceUnsupportedToggle->setChecked(model.forceUnsupported);
        }
        if (!m_devForceUnsupportedToggle->isEnabled())
            m_devForceUnsupportedToggle->setEnabled(true);
    }
    if (m_devDebugLoggingToggle && !m_busy) {
        bool dbgOn = false;
        for (const CardViewState &candidate : cards) {
            if (candidate.id != QStringLiteral("journal-audits"))
                continue;
            for (const ItemViewState &iv : candidate.items) {
                if (iv.id == QStringLiteral("debug-logging")) {
                    dbgOn = boolValue(iv.value);
                    break;
                }
            }
        }
        if (m_devDebugLoggingToggle->isChecked() != dbgOn) {
            QSignalBlocker blocker(m_devDebugLoggingToggle);
            m_devDebugLoggingToggle->setChecked(dbgOn);
        }
        if (!m_devDebugLoggingToggle->isEnabled())
            m_devDebugLoggingToggle->setEnabled(true);
    }

    if (m_page == CARD_PAGE_GPU) {
        const bool hasLact =
            model.forceUnsupported || button_launcher_installed("lact") != 0;
        const bool hasCoreCtrl =
            model.forceUnsupported || button_launcher_installed("corectrl") != 0;
        if (m_gpuLactButton)
            m_gpuLactButton->setVisible(hasLact);
        if (m_gpuCoreCtrlButton)
            m_gpuCoreCtrlButton->setVisible(hasCoreCtrl);
        if (m_gpuNoToolsLabel)
            m_gpuNoToolsLabel->setVisible(!hasLact && !hasCoreCtrl);
    }

    if (m_page == CARD_PAGE_THREAD) {
        QString irqPayload;
        QString topoMask = model.cacheMask;
        for (const CardViewState &candidate : cards) {
            if (candidate.id == QStringLiteral("irq-verification")) {
                for (const ItemViewState &iv : candidate.items) {
                    if (iv.id == QStringLiteral("irq-summary") && iv.valid) {
                        irqPayload = iv.value;
                        break;
                    }
                }
            } else if (candidate.id ==
                       QStringLiteral("irq-affinity-topology")) {
                for (const ItemViewState &iv : candidate.items) {
                    if (iv.id == QStringLiteral("cache-mask") && iv.valid &&
                        !iv.value.isEmpty() &&
                        iv.value != QStringLiteral("none")) {
                        topoMask = iv.value;
                    }
                }
            }
        }
        renderIrqBanner(irqPayload);
        if (m_topoMaskSummary) {
            m_topoMaskSummary->setText(
                QStringLiteral("Staged Pin Mask: %1")
                    .arg(topoMask.isEmpty() ? QStringLiteral("Auto")
                                            : topoMask));
        }
    }

    if (m_page == CARD_PAGE_PROFILE) {
        for (const CardViewState &candidate : cards) {
            if (candidate.id == QStringLiteral("profile-manager")) {
                for (const ItemViewState &iv : candidate.items) {
                    if (iv.id == QStringLiteral("process-rules") && iv.valid)
                        renderProcessRules(iv.value);
                }
            } else if (candidate.id == QStringLiteral("games-profile")) {
                for (const ItemViewState &iv : candidate.items) {
                    if (iv.id == QStringLiteral("game-list") && iv.valid)
                        renderGamesList(iv.value);
                }
            }
        }
    }

    bool visibilityChanged = false;
    if (m_conflictsCard && m_conflictsLabel) {
        const bool anyConflict = model.irqbalanceActive ||
                                 model.ananicyCppActive ||
                                 model.gamemodeReniceActive;
        if (anyConflict) {
            QStringList lines;
            if (model.irqbalanceActive) {
                lines.push_back(QStringLiteral(
                    "• irqbalance.service is active — may override GPU and "
                    "peripheral IRQ affinity steering."));
            }
            if (model.ananicyCppActive) {
                lines.push_back(QStringLiteral(
                    "• ananicy-cpp.service is active — may override "
                    "per-process nice and I/O priority rules."));
            }
            if (model.gamemodeReniceActive) {
                lines.push_back(QStringLiteral(
                    "• gamemoded is active with renice > 0 — may override "
                    "process nice priorities. Set renice=0 in gamemode.ini "
                    "to resolve the priority conflict without disabling "
                    "GameMode's screen/sleep inhibition."));
            }
            m_conflictsLabel->setText(lines.join(QLatin1Char('\n')));
        }
        if (m_conflictsCard->isHidden() == anyConflict) {
            m_conflictsCard->setVisible(anyConflict);
            visibilityChanged = true;
        }
    }
    if (m_irqConflictCard) {
        if (m_irqConflictCard->isHidden() == model.irqbalanceActive) {
            m_irqConflictCard->setVisible(model.irqbalanceActive);
            visibilityChanged = true;
        }
    }
    if (m_policyConflictCard && m_policyConflictLabel) {
        const bool anyPol =
            model.ananicyCppActive || model.gamemodeReniceActive;
        if (model.ananicyCppActive && model.gamemodeReniceActive) {
            m_policyConflictLabel->setText(QStringLiteral(
                "⚠ ananicy-cpp & GameMode renice active — may override "
                "process nice / I/O rules (set renice=0 in gamemode.ini)"));
        } else if (model.ananicyCppActive) {
            m_policyConflictLabel->setText(QStringLiteral(
                "⚠ ananicy-cpp.service is active — may override process nice "
                "and I/O priority rules"));
        } else if (model.gamemodeReniceActive) {
            m_policyConflictLabel->setText(QStringLiteral(
                "⚠ GameMode renice is active — set renice=0 in gamemode.ini "
                "to avoid process nice priority conflicts"));
        }
        if (m_policyConflictCard->isHidden() == anyPol) {
            m_policyConflictCard->setVisible(anyPol);
            visibilityChanged = true;
        }
    }

    const bool scxSupported = model.connected && model.schedExtSupported;
    const bool scxActive = model.connected && model.schedExtActive;
    const bool scxPartial = scxActive && model.schedExtPartial;
    const bool scxBypass = scxActive && !scxPartial;
    if (m_scxBanner) {
        const QString ops = model.schedExtOps.isEmpty()
                                ? QStringLiteral("active")
                                : model.schedExtOps;
        if (scxBypass) {
            m_scxBanner->setText(QStringLiteral(
                "⚠ Active sched_ext scheduler detected (%1) — BORE fair-class "
                "tunables are bypassed while loaded.").arg(ops));
            m_scxBanner->setProperty("warningBadge", true);
            m_scxBanner->setProperty("infoBadge", false);
            m_scxBanner->style()->unpolish(m_scxBanner);
            m_scxBanner->style()->polish(m_scxBanner);
            m_scxBanner->setVisible(true);
        } else if (scxPartial) {
            m_scxBanner->setText(QStringLiteral(
                "ℹ Partial sched_ext scheduler active (%1) — BORE fair-class "
                "tunables remain active.").arg(ops));
            m_scxBanner->setProperty("warningBadge", false);
            m_scxBanner->setProperty("infoBadge", true);
            m_scxBanner->style()->unpolish(m_scxBanner);
            m_scxBanner->style()->polish(m_scxBanner);
            m_scxBanner->setVisible(true);
        } else {
            m_scxBanner->setVisible(false);
        }
    }
    if (m_scxActionBar && m_scxLaunchButton) {
        if (!m_scxProbed || m_scxBinPath.isEmpty()) {
            m_scxProbed = true;
            m_scxBinPath.clear();
            m_scxBtnLabel.clear();
            const QString scxMgr =
                QStandardPaths::findExecutable(QStringLiteral("scx-manager"));
            if (!scxMgr.isEmpty()) {
                m_scxBinPath = scxMgr;
                m_scxBtnLabel = QStringLiteral("⧉ SCX Manager");
            } else {
                const QString cachyMgr = QStandardPaths::findExecutable(
                    QStringLiteral("cachyos-kernel-manager"));
                if (!cachyMgr.isEmpty()) {
                    m_scxBinPath = cachyMgr;
                    m_scxBtnLabel = QStringLiteral("⧉ Kernel & SCX Manager");
                }
            }
        }
        const bool hasBin = !m_scxBinPath.isEmpty();
        if ((scxSupported || model.forceUnsupported) && hasBin) {
            m_scxLaunchButton->setText(m_scxBtnLabel);
            m_scxLaunchButton->setEnabled(!m_busy);
            m_scxLaunchButton->setToolTip(m_scxBinPath);
            m_scxActionBar->setVisible(true);
        } else if (model.forceUnsupported && !hasBin) {
            m_scxLaunchButton->setText(QStringLiteral("⧉ SCX Manager"));
            m_scxLaunchButton->setEnabled(false);
            m_scxLaunchButton->setToolTip(
                QStringLiteral("No external SCX manager found in PATH"));
            m_scxActionBar->setVisible(true);
        } else {
            m_scxActionBar->setVisible(false);
        }
    }

    for (CardState *card : m_cards) {
        const CardViewState *snapshot = nullptr;
        for (const CardViewState &candidate : cards) {
            if (candidate.id == itemText(card->spec->id)) {
                snapshot = &candidate;
                break;
            }
        }

        bool anyVisible = false;
        const QString cardId = itemText(card->spec->id);
        const bool localTheme =
            cardId == QStringLiteral("interface-theme") ||
            cardId == QStringLiteral("card-behavior");
        if (error != ERR_SUCCESS && !localTheme)
            continue;
        const ThemePreferences themePreferences =
            localTheme ? loadThemePreferences() : ThemePreferences{};
        for (ItemState *item : card->items) {
            const ItemViewState *value = nullptr;
            if (snapshot) {
                for (const ItemViewState &candidate : snapshot->items) {
                    if (candidate.id == itemText(item->item->id)) {
                        value = &candidate;
                        break;
                    }
                }
            }
            if (localThemeItem(card->spec, item->item)) {
                item->visible = true;
                item->enabled = true;
                if (!item->dirty) {
                    item->baseline =
                        localThemeValue(themePreferences,
                                        itemText(item->item->id));
                    item->value = item->baseline;
                    setControlValue(item, item->value);
                }
            } else if (localGpuItem(card->spec, item->item)) {
                item->visible = true;
                item->enabled =
                    itemText(item->item->id) == QStringLiteral("gpu-selector")
                        ? !m_gpus.isEmpty()
                        : true;
            } else if (!value) {
                item->visible = false;
                item->enabled = false;
            } else {
                item->visible = value->visible;
                item->enabled =
                    value->enabled &&
                    item->item->binding != CARD_BIND_STUB &&
                    (value->valid ||
                     item->item->kind == CARD_ITEM_ACTION);
                if (cardId == QStringLiteral("kernel-settings") && scxBypass &&
                    !model.forceUnsupported) {
                    const QString iid = itemText(item->item->id);
                    if (iid == QStringLiteral("sched-bore") ||
                        iid == QStringLiteral("burst-penalty-offset") ||
                        iid == QStringLiteral("burst-inheritance") ||
                        iid == QStringLiteral("cfs-slice")) {
                        item->enabled = false;
                    }
                }
                if (!item->dirty) {
                    item->baseline =
                        value->valid ? value->value
                                     : itemText(item->item->default_value);
                    item->value = item->baseline;
                    setControlValue(item, item->value);
                }
            }
            const bool targetEnabled = item->enabled && !m_busy;
            if (item->widget->isHidden() == item->visible)
                item->widget->setVisible(item->visible);
            if (item->widget->isEnabled() != targetEnabled)
                item->widget->setEnabled(targetEnabled);
            anyVisible |= item->visible;
        }
        if (cardId == QStringLiteral("system-profile")) {
            bool dynEppActive = false;
            ItemState *eppItem = nullptr;
            for (ItemState *it : card->items) {
                if (!it || !it->item)
                    continue;
                const QString iid = itemText(it->item->id);
                if (iid == QStringLiteral("dynamic-epp") && it->visible &&
                    it->toggle && it->toggle->isChecked()) {
                    dynEppActive = true;
                } else if (iid == QStringLiteral("epp")) {
                    eppItem = it;
                }
            }
            if (eppItem && eppItem->dropdown)
                eppItem->dropdown->setEnabled(eppItem->enabled && !m_busy &&
                                              !dynEppActive);
        }
        if (card->group->isHidden() == anyVisible) {
            card->group->setVisible(anyVisible);
            visibilityChanged = true;
        }
        const int maxPillCols = pillColumnsForCard(itemText(card->spec->id));
        for (CardState::PillSection &section : card->pillSections) {
            if (!section.grid)
                continue;
            while (QLayoutItem *li = section.grid->takeAt(0))
                delete li;
            QVector<QWidget *> visiblePills;
            for (ItemState *item : section.items) {
                if (item->visible)
                    visiblePills.push_back(item->widget);
            }
            packPillGrid(section.grid, visiblePills, maxPillCols);
        }
        if (itemText(card->spec->id) == QStringLiteral("hardware-modes")) {
            const QString vcache = model.vcache.toUpper();
            for (ItemState *item : card->items) {
                if (!item->action)
                    continue;
                const QString id = itemText(item->item->id);
                bool active = false;
                if (id == QStringLiteral("dual"))
                    active = vcache.contains(QStringLiteral("DUAL"));
                else if (id == QStringLiteral("cache"))
                    active = vcache.contains(QStringLiteral("CACHE")) &&
                             !vcache.contains(QStringLiteral("DUAL"));
                else if (id == QStringLiteral("frequency"))
                    active = vcache.contains(QStringLiteral("FREQUENCY"));
                else if (id == QStringLiteral("default"))
                    active = vcache.contains(QStringLiteral("DEFAULT"));
                else if (id == QStringLiteral("auto"))
                    active = vcache.contains(QStringLiteral("AUTO")) ||
                             vcache.contains(QStringLiteral("CPPC"));
                if (item->action->property("activeMode").toBool() != active) {
                    item->action->setProperty("activeMode", active);
                    item->action->style()->unpolish(item->action);
                    item->action->style()->polish(item->action);
                }
            }
        }
    }
    if (visibilityChanged && multiColumnPage(m_page, m_scope))
        relayoutCards(true);
}

void CardPresenter::updateMutations(
    const QVector<MutationResult> &results)
{
    for (const MutationResult &result : results) {
        for (CardState *card : m_cards) {
            if (itemText(card->spec->id) != result.request.cardId)
                continue;
            for (ItemState *item : card->items) {
                if (itemText(item->item->id) != result.request.itemId)
                    continue;
                if (result.error == ERR_SUCCESS) {
                    item->baseline = result.request.value;
                    item->value = result.request.value;
                    item->actionQueued = false;
                    setControlValue(item, item->value);
                    setItemDirty(item, false);
                } else {
                    item->widget->setToolTip(
                        Controller::errorMessage(result.error));
                }
            }
        }
    }
}

void CardPresenter::updateBusy(bool busy)
{
    m_busy = busy;
    setInteractionsEnabled(!busy);
}

void CardPresenter::appendLayoutCard(QWidget *widget, const QString &cardId,
                                     bool fullWidth)
{
    if (!widget)
        return;
    if (fullWidth)
        widget->setProperty("fullWidth", true);
    const QString id =
        cardId.isEmpty()
            ? QStringLiteral("card-%1").arg(m_layoutCards.size())
            : cardId;
    m_layoutCards.push_back({widget, id, fullWidth, -1});
    if (!fullWidth && multiColumnPage(m_page, m_scope)) {
        widget->setAcceptDrops(true);
        widget->installEventFilter(this);
    }
}

void CardPresenter::applySavedCardOrder()
{
    const QString key = pageLayoutKey(m_page);
    if (key.isEmpty() || m_layoutCards.isEmpty())
        return;
    const QString saved = loadCardOrder(key);
    if (saved.isEmpty())
        return;
    if (saved.contains(QLatin1Char('|'))) {
        const QStringList colSpecs = saved.split(QLatin1Char('|'));
        qsizetype insertAt = 0;
        for (int c = 0; c < colSpecs.size() && c < 4; ++c) {
            const QStringList ids =
                colSpecs.at(c).split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &id : ids) {
                while (insertAt < m_layoutCards.size() &&
                       m_layoutCards.at(insertAt).fullWidth) {
                    ++insertAt;
                }
                for (qsizetype i = insertAt; i < m_layoutCards.size(); ++i) {
                    if (!m_layoutCards.at(i).fullWidth &&
                        m_layoutCards.at(i).cardId == id) {
                        m_layoutCards[i].column = c;
                        if (i != insertAt)
                            m_layoutCards.move(i, insertAt);
                        ++insertAt;
                        break;
                    }
                }
            }
        }
        m_hasCustomLayout = true;
        const int cols = std::clamp(loadThemePreferences().cardColumns, 1, 4);
        int counts[4] = {0, 0, 0, 0};
        for (const LayoutEntry &entry : m_layoutCards) {
            if (!entry.fullWidth && entry.column >= 0)
                counts[std::min(entry.column, cols - 1)]++;
        }
        for (LayoutEntry &entry : m_layoutCards) {
            if (!entry.fullWidth && entry.column < 0) {
                int best = 0;
                for (int c = 1; c < cols; ++c) {
                    if (counts[c] < counts[best])
                        best = c;
                }
                entry.column = best;
                counts[best]++;
            }
        }
    } else {
        const QStringList ids =
            saved.split(QLatin1Char(','), Qt::SkipEmptyParts);
        qsizetype insertAt = 0;
        for (const QString &id : ids) {
            while (insertAt < m_layoutCards.size() &&
                   m_layoutCards.at(insertAt).fullWidth) {
                ++insertAt;
            }
            for (qsizetype i = insertAt; i < m_layoutCards.size(); ++i) {
                if (!m_layoutCards.at(i).fullWidth &&
                    m_layoutCards.at(i).cardId == id) {
                    if (i != insertAt)
                        m_layoutCards.move(i, insertAt);
                    ++insertAt;
                    break;
                }
            }
        }
    }
}

void CardPresenter::materializeColumns(int effCols)
{
    const int cols = std::clamp(effCols, 1, 4);
    int visIdx = 0;
    for (LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget || entry.fullWidth)
            continue;
        if (m_hasCustomLayout && entry.column >= 0) {
            entry.column = std::clamp(entry.column, 0, cols - 1);
        } else if (!entry.widget->isHidden()) {
            entry.column = visIdx % cols;
            ++visIdx;
        } else if (entry.column < 0) {
            entry.column = 0;
        }
    }
    m_hasCustomLayout = true;
}

void CardPresenter::setDropZonesDragActive(bool active)
{
    for (QFrame *zone : m_dropZones) {
        if (!zone)
            continue;
        zone->setProperty("dragActive", active);
        if (!active)
            zone->setProperty("dropTarget", false);
        zone->style()->unpolish(zone);
        zone->style()->polish(zone);
    }
}

void CardPresenter::persistCardOrder() const
{
    const QString key = pageLayoutKey(m_page);
    if (key.isEmpty())
        return;
    const int effCols = std::clamp(m_gridColumns, 1, 4);
    QVector<QStringList> buckets(effCols);
    int visIdx = 0;
    bool anyId = false;
    for (const LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget || entry.fullWidth || entry.cardId.isEmpty())
            continue;
        int col = 0;
        if (m_hasCustomLayout && entry.column >= 0) {
            col = std::clamp(entry.column, 0, effCols - 1);
        } else {
            col = visIdx % effCols;
            if (!entry.widget->isHidden())
                ++visIdx;
        }
        buckets[col].push_back(entry.cardId);
        anyId = true;
    }
    if (!anyId)
        return;
    QStringList parts;
    parts.reserve(effCols);
    for (int c = 0; c < effCols; ++c)
        parts.push_back(buckets.at(c).join(QLatin1Char(',')));
    (void)saveCardOrder(key, parts.join(QLatin1Char('|')));
}

void CardPresenter::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    relayoutCards(false);
}

bool CardPresenter::eventFilter(QObject *watched, QEvent *event)
{
    if (m_aboutFooter && m_aboutHoverHint &&
        (watched == m_aboutFooter || watched->parent() == m_aboutFooter)) {
        if (event->type() == QEvent::Enter) {
            m_aboutHoverHint->setVisible(true);
            return false;
        }
        if (event->type() == QEvent::Leave) {
            if (!m_aboutFooter->underMouse())
                m_aboutHoverHint->setVisible(false);
            return false;
        }
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            if (m_dragSource) {
                m_dragSource->unsetCursor();
                m_dragSource = nullptr;
            }
            if (m_aboutFooter &&
                (watched == m_aboutFooter ||
                 watched->parent() == m_aboutFooter)) {
                QDesktopServices::openUrl(
                    QUrl(QStringLiteral("https://github.com/X3D-Toggle")));
                return true;
            }
            if (m_hardwareCard && m_hardwareModeMenu &&
                (watched == m_hardwareCard ||
                 watched->parent() == m_hardwareCard)) {
                m_hardwareModeMenu->popup(QCursor::pos());
                return true;
            }
            if (m_powerCard &&
                (watched == m_powerCard ||
                 watched->parent() == m_powerCard)) {
                emit actionRequested(QStringLiteral("aod-dashboard"),
                                     QStringLiteral("live-aod-stats"));
                return true;
            }
            if (m_cpuDashCard &&
                (watched == m_cpuDashCard ||
                 m_cpuDashCard->isAncestorOf(qobject_cast<QWidget *>(watched)))) {
                emit actionRequested(QStringLiteral("cpu-dashboard"),
                                     QStringLiteral("live-cpu-stats"));
                return true;
            }
            if (m_gpuDashCard &&
                (watched == m_gpuDashCard ||
                 m_gpuDashCard->isAncestorOf(qobject_cast<QWidget *>(watched)))) {
                auto *w = qobject_cast<QWidget *>(watched);
                if (!m_gpuSelector ||
                    (w != m_gpuSelector && !m_gpuSelector->isAncestorOf(w))) {
                    emit actionRequested(QStringLiteral("gpu-dashboard"),
                                         QStringLiteral("live-gpu-stats"));
                    return true;
                }
            }
        }
    }

    if (m_repositionEnabled && multiColumnPage(m_page, m_scope)) {
        auto *zone = qobject_cast<QFrame *>(watched);
        if (zone && m_dropZones.contains(zone)) {
            if (event->type() == QEvent::DragEnter) {
                auto *de = static_cast<QDragEnterEvent *>(event);
                if (de->mimeData()->hasFormat(
                        QStringLiteral("application/x-x3d-card-id"))) {
                    de->acceptProposedAction();
                    zone->setProperty("dropTarget", true);
                    zone->style()->unpolish(zone);
                    zone->style()->polish(zone);
                    return true;
                }
            } else if (event->type() == QEvent::DragLeave) {
                zone->setProperty("dropTarget", false);
                zone->style()->unpolish(zone);
                zone->style()->polish(zone);
            } else if (event->type() == QEvent::Drop) {
                auto *de = static_cast<QDropEvent *>(event);
                const int targetCol = zone->property("dropColumn").toInt();
                zone->setProperty("dropTarget", false);
                zone->style()->unpolish(zone);
                zone->style()->polish(zone);
                const QString srcId = QString::fromUtf8(
                    de->mimeData()->data(
                        QStringLiteral("application/x-x3d-card-id")));
                qsizetype srcIdx = -1;
                for (qsizetype i = 0; i < m_layoutCards.size(); ++i) {
                    if (m_layoutCards.at(i).cardId == srcId) {
                        srcIdx = i;
                        break;
                    }
                }
                if (srcIdx >= 0) {
                    materializeColumns(m_gridColumns);
                    m_layoutCards[srcIdx].column =
                        std::clamp(targetCol, 0, std::max(0, m_gridColumns - 1));
                    qsizetype lastGrid = m_layoutCards.size() - 1;
                    while (lastGrid > 0 && m_layoutCards.at(lastGrid).fullWidth)
                        --lastGrid;
                    m_layoutCards.move(srcIdx, lastGrid);
                    relayoutCards(true);
                    persistCardOrder();
                    de->acceptProposedAction();
                    return true;
                }
            }
            return QFrame::eventFilter(watched, event);
        }

        auto *card = qobject_cast<QWidget *>(watched);
        qsizetype cardIndex = -1;
        for (qsizetype i = 0; card && i < m_layoutCards.size(); ++i) {
            if (m_layoutCards.at(i).widget == card &&
                !m_layoutCards.at(i).fullWidth) {
                cardIndex = i;
                break;
            }
        }
        if (cardIndex >= 0) {
            const bool isGroup = qobject_cast<QGroupBox *>(card) != nullptr;
            if (event->type() == QEvent::MouseButtonPress) {
                auto *mouse = static_cast<QMouseEvent *>(event);
                if (mouse->button() == Qt::LeftButton) {
                    const bool inTitleArea = !isGroup || mouse->pos().y() <= 34;
                    if (inTitleArea) {
                        m_dragSource = card;
                        m_dragStartPos = mouse->pos();
                        if (isGroup)
                            card->setCursor(Qt::ClosedHandCursor);
                    }
                }
            } else if (event->type() == QEvent::MouseMove) {
                auto *mouse = static_cast<QMouseEvent *>(event);
                if (m_dragSource == card &&
                    (mouse->buttons() & Qt::LeftButton) &&
                    (mouse->pos() - m_dragStartPos).manhattanLength() >=
                        QApplication::startDragDistance()) {
                    m_dragSource = nullptr;
                    card->setCursor(Qt::ClosedHandCursor);
                    setDropZonesDragActive(true);
                    auto *drag = new QDrag(card);
                    auto *mime = new QMimeData();
                    mime->setData(
                        QStringLiteral("application/x-x3d-card-id"),
                        m_layoutCards.at(cardIndex).cardId.toUtf8());
                    drag->setMimeData(mime);
                    QPixmap shot = card->grab();
                    if (!shot.isNull())
                        drag->setPixmap(shot.scaledToWidth(
                            std::min(280, shot.width()),
                            Qt::SmoothTransformation));
                    drag->exec(Qt::MoveAction);
                    card->unsetCursor();
                    setDropZonesDragActive(false);
                    return true;
                }
            } else if (event->type() == QEvent::DragEnter) {
                auto *de = static_cast<QDragEnterEvent *>(event);
                if (de->mimeData()->hasFormat(
                        QStringLiteral("application/x-x3d-card-id"))) {
                    const QString srcId = QString::fromUtf8(
                        de->mimeData()->data(
                            QStringLiteral("application/x-x3d-card-id")));
                    if (srcId != m_layoutCards.at(cardIndex).cardId) {
                        de->acceptProposedAction();
                        card->setProperty("dropTarget", true);
                        card->style()->unpolish(card);
                        card->style()->polish(card);
                        return true;
                    }
                }
            } else if (event->type() == QEvent::DragLeave) {
                card->setProperty("dropTarget", false);
                card->style()->unpolish(card);
                card->style()->polish(card);
            } else if (event->type() == QEvent::Drop) {
                auto *de = static_cast<QDropEvent *>(event);
                card->setProperty("dropTarget", false);
                card->style()->unpolish(card);
                card->style()->polish(card);
                const QString srcId = QString::fromUtf8(
                    de->mimeData()->data(
                        QStringLiteral("application/x-x3d-card-id")));
                qsizetype srcIdx = -1;
                for (qsizetype i = 0; i < m_layoutCards.size(); ++i) {
                    if (m_layoutCards.at(i).cardId == srcId) {
                        srcIdx = i;
                        break;
                    }
                }
                if (srcIdx >= 0 && srcIdx != cardIndex) {
                    materializeColumns(m_gridColumns);
                    const int dstCol = m_layoutCards.at(cardIndex).column;
                    const bool after =
                        card->height() > 0 &&
                        de->position().y() >= card->height() * 0.5;
                    m_layoutCards[srcIdx].column = dstCol;
                    qsizetype target = after ? cardIndex + 1 : cardIndex;
                    if (srcIdx < target)
                        --target;
                    m_layoutCards.move(srcIdx, target);
                    relayoutCards(true);
                    persistCardOrder();
                    de->acceptProposedAction();
                    return true;
                }
            }
        }
    }
    return QFrame::eventFilter(watched, event);
}

void CardPresenter::relayoutCards(bool force)
{
    auto *layout = qobject_cast<QGridLayout *>(QFrame::layout());
    if (!layout)
        return;

    if (m_page == CARD_PAGE_DASHBOARD) {
        const int targetCols = !(width() > 0 && width() < 620) ? 2 : 1;
        if (!force && targetCols == m_gridColumns)
            return;
        m_gridColumns = targetCols;

        while (QLayoutItem *item = layout->takeAt(0))
            delete item;

        for (int r = 0; r <= m_dashboardCards.size(); ++r)
            layout->setRowStretch(r, 0);
        if (targetCols == 1) {
            for (int i = 0; i < m_dashboardCards.size(); ++i)
                layout->addWidget(m_dashboardCards.at(i), i, 0,
                                  Qt::AlignTop);
            layout->setColumnStretch(0, 1);
            layout->setColumnStretch(1, 0);
            layout->setRowStretch(m_dashboardCards.size(), 1);
        } else {
            for (int i = 0; i < m_dashboardCards.size(); ++i)
                layout->addWidget(m_dashboardCards.at(i), i / 2, i % 2,
                                  Qt::AlignTop);
            layout->setColumnStretch(0, 1);
            layout->setColumnStretch(1, 1);
            layout->setRowStretch((m_dashboardCards.size() + 1) / 2, 1);
        }
        return;
    }

    int targetCols = 1;
    if (multiColumnPage(m_page, m_scope)) {
        const ThemePreferences prefs = loadThemePreferences();
        m_repositionEnabled = prefs.cardReposition;
        const int configured = std::clamp(prefs.cardColumns, 1, 4);
        const int minColWidth = 420;
        const int maxFitCols =
            (width() > 0) ? std::max(1, width() / minColWidth) : configured;
        targetCols = std::min(configured, maxFitCols);
        for (const LayoutEntry &entry : m_layoutCards) {
            if (!entry.widget || entry.fullWidth)
                continue;
            entry.widget->setAcceptDrops(m_repositionEnabled);
            entry.widget->unsetCursor();
        }
    }
    if (!force && targetCols == m_gridColumns)
        return;
    m_gridColumns = targetCols;

    for (const LayoutEntry &entry : m_layoutCards) {
        if (entry.widget && entry.widget->parentWidget() != this) {
            const bool wasHidden = entry.widget->isHidden();
            entry.widget->setParent(this);
            entry.widget->setHidden(wasHidden);
        }
    }

    for (QFrame *zone : m_dropZones) {
        if (zone) {
            zone->removeEventFilter(this);
            zone->hide();
            zone->deleteLater();
        }
    }
    m_dropZones.clear();

    auto clearLayout = [](QLayout *target, auto &&self) -> void {
        while (QLayoutItem *item = target->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                if (w->property("colHost").toBool()) {
                    if (QLayout *cl = w->layout())
                        self(cl, self);
                    w->hide();
                    w->deleteLater();
                }
            } else if (QLayout *child = item->layout()) {
                self(child, self);
            }
            delete item;
        }
    };
    clearLayout(layout, clearLayout);

    const int effCols = std::clamp(targetCols, 1, 4);
    const int spacing = effCols >= 3 ? 10 : 12;
    layout->setHorizontalSpacing(spacing);
    layout->setVerticalSpacing(spacing);

    for (int c = 0; c < 4; ++c)
        layout->setColumnStretch(c, c < effCols ? 1 : 0);

    int row = 0;
    int lastGridRow = -1;
    QVector<const LayoutEntry *> pendingGrid;
    auto flushGrid = [&]() {
        if (pendingGrid.isEmpty())
            return;
        lastGridRow = row;
        QVector<QVBoxLayout *> cols;
        cols.reserve(effCols);
        for (int c = 0; c < effCols; ++c) {
            auto *colHost = new QWidget(this);
            colHost->setProperty("colHost", true);
            colHost->setSizePolicy(QSizePolicy::Ignored,
                                   QSizePolicy::Preferred);
            auto *colBox = new QVBoxLayout(colHost);
            colBox->setContentsMargins(0, 0, 0, 0);
            colBox->setSpacing(spacing);
            layout->addWidget(colHost, row, c, 1, 1);
            colHost->show();
            cols.push_back(colBox);
        }
        int visIdx = 0;
        for (const LayoutEntry *entry : pendingGrid) {
            int col = 0;
            if (m_hasCustomLayout && entry->column >= 0) {
                col = std::clamp(entry->column, 0, effCols - 1);
            } else {
                col = visIdx % effCols;
                ++visIdx;
            }
            cols.at(col)->addWidget(entry->widget, 0, Qt::AlignTop);
            entry->widget->show();
        }
        if (multiColumnPage(m_page, m_scope)) {
            for (int c = 0; c < effCols; ++c) {
                auto *zone = new QFrame(this);
                zone->setObjectName(QStringLiteral("cardDropZone"));
                zone->setProperty("dropColumn", c);
                zone->setAcceptDrops(m_repositionEnabled);
                zone->setSizePolicy(QSizePolicy::Expanding,
                                    QSizePolicy::Expanding);
                zone->installEventFilter(this);
                m_dropZones.push_back(zone);
                cols.at(c)->addWidget(zone, 1);
                zone->show();
            }
        } else {
            for (QVBoxLayout *colBox : cols)
                colBox->addStretch(1);
        }
        ++row;
        pendingGrid.clear();
    };

    for (const LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget || entry.widget->isHidden())
            continue;
        if (entry.fullWidth) {
            flushGrid();
            layout->addWidget(entry.widget, row++, 0, 1, effCols,
                              Qt::AlignTop);
        } else {
            pendingGrid.push_back(&entry);
        }
    }
    flushGrid();
    for (int r = 0; r <= row; ++r)
        layout->setRowStretch(r, 0);
    if (lastGridRow >= 0)
        layout->setRowStretch(lastGridRow, 1);
    else
        layout->setRowStretch(row, 1);
}

void CardPresenter::buildCards()
{
    auto *layout = qobject_cast<QGridLayout *>(QFrame::layout());
    if (!layout)
        return;
    if (buildDashboard())
        return;

    static const QStringList kDesktopItemIds = {
        QStringLiteral("pin-desktop"), QStringLiteral("plasma-widget"),
        QStringLiteral("sni-enabled"), QStringLiteral("sni-style"),
        QStringLiteral("sni-badge"),   QStringLiteral("sni-tooltip"),
    };
    static const QStringList kSafetyItemIds = {
        QStringLiteral("emergency-override"),
    };

    if (m_page == CARD_PAGE_SERVICE) {
        m_conflictsCard =
            new QGroupBox(QStringLiteral("SERVICE CONFLICTS"), this);
        m_conflictsCard->setMinimumWidth(0);
        m_conflictsCard->setSizePolicy(QSizePolicy::Expanding,
                                       QSizePolicy::Maximum);
        m_conflictsCard->setProperty("cardMode", QStringLiteral("warning"));
        auto *confLayout = new QVBoxLayout(m_conflictsCard);
        confLayout->setContentsMargins(14, 10, 14, 12);
        m_conflictsLabel = new QLabel(m_conflictsCard);
        m_conflictsLabel->setProperty("rowSubtitle", true);
        m_conflictsLabel->setWordWrap(true);
        confLayout->addWidget(m_conflictsLabel);
        m_conflictsCard->setVisible(false);
        appendLayoutCard(m_conflictsCard, QStringLiteral("service-conflicts"),
                         true);

        if (const cardSPEC *behavior =
                m_controller->cardById("service-behavior")) {
            if (CardState *state = buildCard(behavior)) {
                ItemState *ebpfItem = nullptr;
                for (ItemState *it : state->items) {
                    if (it && it->item &&
                        itemText(it->item->id) == QStringLiteral("ebpf")) {
                        ebpfItem = it;
                        break;
                    }
                }
                if (ebpfItem) {
                    for (CardState::PillSection &sec : state->pillSections) {
                        if (sec.items.removeAll(ebpfItem) > 0 && sec.grid) {
                            sec.grid->removeWidget(ebpfItem->widget);
                        }
                    }
                }
                auto *nestedGrid = new QGridLayout();
                nestedGrid->setContentsMargins(0, 6, 0, 2);
                nestedGrid->setHorizontalSpacing(10);
                nestedGrid->setColumnStretch(0, 1);
                nestedGrid->setColumnStretch(1, 1);
                nestedGrid->setColumnStretch(2, 1);

                m_serviceBootToggle =
                    new SweepButton(QStringLiteral("Systemd Unit"),
                                    state->group);
                m_serviceBootToggle->setCheckable(true);
                m_serviceBootToggle->setProperty("toggleButton", true);
                m_serviceBootToggle->setMinimumWidth(0);
                m_serviceBootToggle->setSizePolicy(QSizePolicy::Expanding,
                                                   QSizePolicy::Fixed);
                connect(m_serviceBootToggle, &QPushButton::toggled, this,
                        [this](bool enabled) {
                            const QString cmd =
                                QStringLiteral("UNIT_BOOT_ENABLE %1")
                                    .arg(enabled ? 1 : 0);
                            if (m_controller->requestCommands(94, {cmd}))
                                (void)m_controller->requestRefresh(
                                    CARD_PAGE_SERVICE);
                        });
                if (ebpfItem && ebpfItem->widget)
                    nestedGrid->addWidget(ebpfItem->widget, 0, 0, 1, 1);
                nestedGrid->addItem(
                    new QSpacerItem(0, 0, QSizePolicy::Expanding,
                                    QSizePolicy::Minimum),
                    0, 1);
                nestedGrid->addWidget(m_serviceBootToggle, 0, 2, 1, 1);
                if (auto *vbox = qobject_cast<QVBoxLayout *>(
                        state->group->layout()))
                    vbox->addLayout(nestedGrid);
                appendLayoutCard(state->group,
                                 QStringLiteral("service-behavior"), false);
            }
        }
        auto *lcGroup = new QGroupBox(QStringLiteral("LIFECYCLE MODES"), this);
        lcGroup->setMinimumWidth(0);
        lcGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        lcGroup->setProperty("cardMode", QStringLiteral("immediate"));
        auto *lcLay = new QVBoxLayout(lcGroup);
        lcLay->setContentsMargins(14, 10, 14, 12);
        auto *lcGrid = new QGridLayout();
        lcGrid->setHorizontalSpacing(10);
        lcGrid->setVerticalSpacing(10);
        const QVector<QPair<QString, QString>> lcItems = {
            {QStringLiteral("Wake"), QStringLiteral("SERVICE_WAKE")},
            {QStringLiteral("Sleep"), QStringLiteral("SET_RUNTIME manual")},
            {QStringLiteral("Stop"), QStringLiteral("SERVICE_DISABLE")},
            {QStringLiteral("Enable"), QStringLiteral("SERVICE_ENABLE")},
        };
        QVector<QWidget *> lcBtns;
        for (const auto &entry : lcItems) {
            auto *btn = new SweepButton(entry.first, lcGroup);
            btn->setProperty("toggleButton", true);
            btn->setMinimumWidth(0);
            QSizePolicy lsp(QSizePolicy::Ignored, QSizePolicy::Minimum);
            lsp.setHeightForWidth(true);
            btn->setSizePolicy(lsp);
            const QString cmd = entry.second;
            connect(btn, &QPushButton::clicked, this, [this, cmd] {
                if (m_controller->requestCommands(93, {cmd}))
                    (void)m_controller->requestRefresh(CARD_PAGE_SERVICE);
            });
            lcBtns.push_back(btn);
        }
        m_serviceAutostartToggle =
            new SweepButton(QStringLiteral("Autostart"), lcGroup);
        m_serviceAutostartToggle->setObjectName(
            QStringLiteral("serviceAutostartToggle"));
        m_serviceAutostartToggle->setCheckable(true);
        m_serviceAutostartToggle->setProperty("toggleButton", true);
        m_serviceAutostartToggle->setToolTip(QStringLiteral(
            "Enable / Disable Desktop Login Autostart for System Tray"));
        m_serviceAutostartToggle->setMinimumWidth(0);
        QSizePolicy asp(QSizePolicy::Ignored, QSizePolicy::Minimum);
        asp.setHeightForWidth(true);
        m_serviceAutostartToggle->setSizePolicy(asp);
        m_serviceAutostartToggle->setChecked(
            sni_autostart_is_enabled(nullptr) != 0);
        connect(m_serviceAutostartToggle, &QPushButton::toggled, this,
                [this](bool enabled) {
                    if (sni_autostart_set_enabled(nullptr, enabled ? 1 : 0,
                                                  "qt6") != ERR_SUCCESS) {
                        QSignalBlocker blocker(m_serviceAutostartToggle);
                        m_serviceAutostartToggle->setChecked(
                            sni_autostart_is_enabled(nullptr) != 0);
                    }
                    if (m_controller)
                        (void)m_controller->requestRefresh(CARD_PAGE_SERVICE);
                });
        lcBtns.push_back(m_serviceAutostartToggle);
        packPillGrid(lcGrid, lcBtns, 3);
        lcLay->addLayout(lcGrid);
        appendLayoutCard(lcGroup, QStringLiteral("lifecycle-modes"), false);
        if (const cardSPEC *desktop =
                m_controller->cardById("desktop-options")) {
            if (CardState *state = buildCard(
                    desktop,
                    QStringLiteral("Desktop Widgets & Status Notifier Item"),
                    kDesktopItemIds))
                appendLayoutCard(state->group,
                                 QStringLiteral("desktop-widgets"), false);
        }
        for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
            if (!card)
                continue;
            const QString id = itemText(card->id);
            if (id == QStringLiteral("service-behavior") ||
                id == QStringLiteral("lifecycle-modes"))
                continue;
            if (CardState *state = buildCard(card))
                appendLayoutCard(state->group, id, false);
        }
        applySavedCardOrder();
        relayoutCards(true);
        return;
    }

    if (m_page == CARD_PAGE_EXTRAS) {
        const bool gridFlow = m_scope != PageScope::DesktopOptions;
        if (const cardSPEC *theme = m_controller->cardById("interface-theme")) {
            if (selectedByScope(theme)) {
                if (CardState *state = buildCard(theme))
                    appendLayoutCard(state->group,
                                     QStringLiteral("interface-theme"),
                                     !gridFlow);
            }
        }
        if (gridFlow) {
            if (const cardSPEC *layoutCard =
                    m_controller->cardById("card-behavior")) {
                if (CardState *state = buildCard(layoutCard))
                    appendLayoutCard(state->group,
                                     QStringLiteral("card-behavior"), false);
            }
            if (const cardSPEC *launcherCard =
                    m_controller->cardById("default-interface")) {
                if (CardState *state = buildCard(launcherCard))
                    appendLayoutCard(state->group,
                                     QStringLiteral("default-interface"),
                                     false);
            }
            auto *ycGroup =
                new QGroupBox(QStringLiteral("Y-CRUNCHER BINARY PATH"), this);
            ycGroup->setMinimumWidth(0);
            ycGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
            ycGroup->setProperty("cardMode", QStringLiteral("immediate"));
            auto *ycV = new QVBoxLayout(ycGroup);
            ycV->setContentsMargins(14, 10, 14, 14);
            ycV->setSpacing(8);
            auto *ycPickRow = new QWidget(ycGroup);
            auto *ycPickH = new QHBoxLayout(ycPickRow);
            ycPickH->setContentsMargins(0, 0, 0, 0);
            ycPickH->setSpacing(8);
            m_ycPathEdit = new QLineEdit(ycPickRow);
            m_ycPathEdit->setMinimumWidth(0);
            m_ycPathEdit->setPlaceholderText(
                QStringLiteral("Exact path to y-cruncher binary"));
            auto *ycBrowse =
                new SweepButton(QStringLiteral("Browse..."), ycPickRow);
            ycBrowse->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
            connect(ycBrowse, &QPushButton::clicked, this, [this] {
                const QString picked = QFileDialog::getOpenFileName(
                    this, QStringLiteral("Select y-cruncher Binary"),
                    m_ycPathEdit ? m_ycPathEdit->text().trimmed() : QString());
                if (!picked.isEmpty() && m_ycPathEdit)
                    m_ycPathEdit->setText(picked);
            });
            ycPickH->addWidget(m_ycPathEdit, 1);
            ycPickH->addWidget(ycBrowse);
            ycV->addWidget(ycPickRow);

            m_ycStatusLabel = new QLabel(ycGroup);
            m_ycStatusLabel->setWordWrap(true);
            m_ycStatusLabel->setProperty("summaryValue", true);
            ycV->addWidget(m_ycStatusLabel);

            auto syncYcExtras = [this](const ycBINARY_VIEW &bv) {
                if (m_ycPathEdit)
                    m_ycPathEdit->setText(QString::fromUtf8(bv.binary_path));
                if (m_ycStatusLabel)
                    m_ycStatusLabel->setText(QString::fromUtf8(bv.extras_status));
            };
            ycSTATE initialYc;
            (void)yc_state_load(&initialYc);
            ycBINARY_VIEW initialBv;
            yc_facade_format_binary(&initialYc, &initialBv);
            syncYcExtras(initialBv);

            auto *ycBtnRow = new QHBoxLayout();
            ycBtnRow->setSpacing(8);
            auto *ycApplyBtn =
                new SweepButton(QStringLiteral("Validate && Apply"), ycGroup);
            ycApplyBtn->setProperty("oneshotAction", true);
            ycApplyBtn->setMinimumWidth(0);
            auto *ycProbeBtn = new SweepButton(
                QStringLiteral("Re-run Probe / Clear"), ycGroup);
            ycProbeBtn->setToolTip(
                QStringLiteral("Re-run Install Probe / Clear Override"));
            ycProbeBtn->setMinimumWidth(0);
            connect(ycApplyBtn, &QPushButton::clicked, this,
                    [this, syncYcExtras] {
                        ycBINARY_VIEW bv;
                        const QByteArray pathUtf8 =
                            m_ycPathEdit
                                ? m_ycPathEdit->text().trimmed().toUtf8()
                                : QByteArray();
                        (void)yc_facade_extras_validate_apply(
                            nullptr, pathUtf8.constData(), &bv, nullptr);
                        syncYcExtras(bv);
                        emit ycruncherStateChanged();
                    });
            connect(ycProbeBtn, &QPushButton::clicked, this,
                    [this, syncYcExtras] {
                        ycBINARY_VIEW bv;
                        (void)yc_facade_extras_reprobe(nullptr, &bv, nullptr);
                        syncYcExtras(bv);
                        emit ycruncherStateChanged();
                    });
            ycBtnRow->addWidget(ycApplyBtn, 1);
            ycBtnRow->addWidget(ycProbeBtn, 1);
            ycV->addLayout(ycBtnRow);
            m_ycBinaryCard = ycGroup;
            m_ycBinaryCard->setVisible(
                yc_build_verified() &&
                (m_controller->modelState().developerEnabled ||
                 m_controller->modelState().forceUnsupported));
            appendLayoutCard(ycGroup, QStringLiteral("ycruncher-binary-path"),
                             false);

            auto *docsGroup =
                new QGroupBox(QStringLiteral("DOCUMENTATION && LORE"), this);
            docsGroup->setMinimumWidth(0);
            docsGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
            docsGroup->setProperty("cardMode", QStringLiteral("immediate"));
            auto *docsLayout = new QGridLayout(docsGroup);
            docsLayout->setContentsMargins(14, 10, 14, 14);
            docsLayout->setHorizontalSpacing(10);
            auto *docsButton =
                new SweepButton(QStringLiteral("Document Viewer"), docsGroup);
            docsButton->setProperty("popupAction", true);
            docsButton->setSizePolicy(QSizePolicy::Expanding,
                                      QSizePolicy::Fixed);
            docsButton->setMinimumWidth(0);
            docsButton->setIcon(
                style()->standardIcon(QStyle::SP_FileDialogDetailedView));
            connect(docsButton, &QPushButton::clicked, this, [this] {
                emit actionRequested(QStringLiteral("documentation"),
                                     QStringLiteral("doc-viewer"));
            });
            packCompactActionGrid(docsLayout, {docsButton}, 3);
            appendLayoutCard(docsGroup, QStringLiteral("documentation-lore"),
                             false);

            if (const cardSPEC *options =
                    m_controller->cardById("desktop-options")) {
                if (CardState *state = buildCard(
                        options, QStringLiteral("Emergency Override"),
                        kSafetyItemIds)) {
                    state->group->setTitle(QString());
                    state->group->setProperty("titleless", true);
                    state->group->setAccessibleName(
                        QStringLiteral("Emergency Override"));
                    state->group->setProperty("cardMode",
                                              QStringLiteral("danger"));
                    if (auto *vb = qobject_cast<QVBoxLayout *>(
                            state->group->layout())) {
                        auto *desc = new QLabel(
                            QStringLiteral(
                                "Resets all hardware and runtime states to "
                                "stock defaults, returns CCD and CPPC control "
                                "to native kernel drivers, and erases saved "
                                "profiles."),
                            state->group);
                        desc->setProperty("rowSubtitle", true);
                        desc->setWordWrap(true);
                        vb->addWidget(desc);
                    }
                    appendLayoutCard(state->group,
                                     QStringLiteral("emergency-override"),
                                     false);
                }
            }
            auto *gatesBox = new QGroupBox(this);
            gatesBox->setObjectName(QStringLiteral("extrasFeatureGates"));
            gatesBox->setMinimumWidth(0);
            gatesBox->setProperty("titleless", true);
            gatesBox->setSizePolicy(QSizePolicy::Expanding,
                                    QSizePolicy::Maximum);
            auto *gatesGrid = new QGridLayout(gatesBox);
            gatesGrid->setContentsMargins(0, 2, 0, 2);
            gatesGrid->setHorizontalSpacing(10);
            gatesGrid->setVerticalSpacing(0);
            gatesGrid->setColumnStretch(0, 1);
            gatesGrid->setColumnStretch(1, 1);
            gatesGrid->setColumnStretch(2, 1);

            auto makeGatePolicy = []() {
                QSizePolicy sp(QSizePolicy::Ignored, QSizePolicy::Minimum);
                sp.setHeightForWidth(true);
                return sp;
            };

            m_serviceAdvToggle =
                new SweepButton(QStringLiteral("Advanced Options"), gatesBox);
            m_serviceAdvToggle->setObjectName(
                QStringLiteral("extrasAdvancedToggle"));
            m_serviceAdvToggle->setCheckable(true);
            m_serviceAdvToggle->setProperty("toggleButton", true);
            m_serviceAdvToggle->setMinimumWidth(0);
            m_serviceAdvToggle->setSizePolicy(makeGatePolicy());
            connect(m_serviceAdvToggle, &QPushButton::toggled, this,
                    [this](bool enabled) {
                        const QString cmd =
                            QStringLiteral(
                                "SET_CONFIG ADVANCED_CONFIG_ENABLE %1")
                                .arg(enabled ? 1 : 0);
                        if (m_controller->requestCommands(95, {cmd}))
                            (void)m_controller->requestRefresh(
                                CARD_PAGE_EXTRAS);
                    });

            m_devModeToggle =
                new SweepButton(QStringLiteral("Developer Options"), gatesBox);
            m_devModeToggle->setObjectName(
                QStringLiteral("extrasDeveloperToggle"));
            m_devModeToggle->setCheckable(true);
            m_devModeToggle->setProperty("toggleButton", true);
            m_devModeToggle->setMinimumWidth(0);
            m_devModeToggle->setSizePolicy(makeGatePolicy());
            connect(m_devModeToggle, &QPushButton::toggled, this,
                    [this](bool enabled) {
                        const QString cmd =
                            QStringLiteral("SET_CONFIG DEV_ENABLE %1")
                                .arg(enabled ? 1 : 0);
                        if (m_controller->requestCommands(97, {cmd}))
                            (void)m_controller->requestRefresh(
                                CARD_PAGE_EXTRAS);
                    });

            auto *ycSlot = new QWidget(gatesBox);
            ycSlot->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
            auto *ycSlotLay = new QHBoxLayout(ycSlot);
            ycSlotLay->setContentsMargins(0, 0, 0, 0);
            ycSlotLay->setSpacing(0);
            m_ycEnableToggle =
                new SweepButton(QStringLiteral("Y-Cruncher"), ycSlot);
            m_ycEnableToggle->setObjectName(
                QStringLiteral("extrasYcruncherToggle"));
            m_ycEnableToggle->setCheckable(true);
            m_ycEnableToggle->setProperty("toggleButton", true);
            m_ycEnableToggle->setMinimumWidth(0);
            m_ycEnableToggle->setSizePolicy(makeGatePolicy());
            m_ycEnableToggle->setChecked(yc_state_is_enabled());
            const bool initShowYc =
                yc_build_verified() &&
                (m_controller->modelState().developerEnabled ||
                 m_controller->modelState().forceUnsupported);
            m_ycEnableToggle->setVisible(initShowYc);
            connect(m_ycEnableToggle, &QPushButton::toggled, this,
                    [this](bool enabled) {
                        (void)yc_state_set_enabled(enabled);
                        emit ycruncherStateChanged();
                    });
            ycSlotLay->addWidget(m_ycEnableToggle, 1);

            gatesGrid->addWidget(m_serviceAdvToggle, 0, 0, 1, 1);
            gatesGrid->addWidget(m_devModeToggle, 0, 1, 1, 1);
            gatesGrid->addWidget(ycSlot, 0, 2, 1, 1);

            appendLayoutCard(gatesBox, QStringLiteral("developer-options"),
                             false);
        } else if (const cardSPEC *desktop =
                       m_controller->cardById("desktop-options")) {
            if (CardState *state = buildCard(
                    desktop,
                    QStringLiteral("Desktop Widgets & Status Notifier Item"),
                    kDesktopItemIds))
                appendLayoutCard(state->group,
                                 QStringLiteral("desktop-widgets"), true);
        }
        for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
            if (!card || !selectedByScope(card))
                continue;
            const QString id = itemText(card->id);
            if (id == QStringLiteral("interface-theme") ||
                id == QStringLiteral("card-behavior") ||
                id == QStringLiteral("default-interface") ||
                id == QStringLiteral("desktop-options") ||
                id == QStringLiteral("about"))
                continue;
            if (CardState *state = buildCard(card))
                appendLayoutCard(state->group, id, !gridFlow);
        }
        if (gridFlow) {
            auto *aboutGroup = new QGroupBox(QStringLiteral("ABOUT"), this);
            aboutGroup->setMinimumWidth(0);
            aboutGroup->setProperty("cardMode", QStringLiteral("current"));
            aboutGroup->setProperty("clickable", true);
            aboutGroup->setCursor(Qt::PointingHandCursor);
            aboutGroup->setSizePolicy(QSizePolicy::Expanding,
                                      QSizePolicy::Maximum);
            auto *aboutLayout = new QVBoxLayout(aboutGroup);
            aboutLayout->setContentsMargins(16, 10, 16, 12);
            aboutLayout->setSpacing(4);
            auto *aboutKv = new QLabel(
                QStringLiteral(
                    "<pre style=\"margin:0;\">"
                    "  <b>X3D Toggle</b>  v%1  •  <b>Author:</b> Pyrotiger\n"
                    "  <b>Release Year:</b> 2026  •  <b>License:</b> GPLv3"
                    "</pre>")
                    .arg(QStringLiteral(PACKAGE_VERSION_STR)),
                aboutGroup);
            aboutKv->setTextFormat(Qt::RichText);
            aboutKv->setProperty("summaryValue", true);
            aboutKv->setCursor(Qt::PointingHandCursor);
            auto *ycNotice =
                new QLabel(QString::fromUtf8(yc_license_disclaimer()),
                           aboutGroup);
            ycNotice->setProperty("rowSubtitle", true);
            ycNotice->setWordWrap(true);
            ycNotice->setCursor(Qt::PointingHandCursor);
            m_aboutHoverHint = new QLabel(
                QStringLiteral("Click to view the repository for the project."),
                aboutGroup);
            m_aboutHoverHint->setProperty("rowSubtitle", true);
            m_aboutHoverHint->setCursor(Qt::PointingHandCursor);
            m_aboutHoverHint->setVisible(false);
            aboutLayout->addWidget(aboutKv);
            aboutLayout->addWidget(ycNotice);
            aboutLayout->addWidget(m_aboutHoverHint);
            m_aboutFooter = aboutGroup;
            aboutGroup->installEventFilter(this);
            aboutKv->installEventFilter(this);
            ycNotice->installEventFilter(this);
            m_aboutHoverHint->installEventFilter(this);
            appendLayoutCard(aboutGroup, QStringLiteral("about"), true);
        }
        applySavedCardOrder();
        relayoutCards(true);
        return;
    }

    if (m_page == CARD_PAGE_GPU) {
        buildGpuPage();
        return;
    }
    if (m_page == CARD_PAGE_THREAD) {
        buildThreadPage();
        return;
    }
    if (m_page == CARD_PAGE_DEVELOPER) {
        buildDeveloperPage();
        return;
    }
    if (m_page == CARD_PAGE_PROFILE) {
        buildProfilePage();
        return;
    }

    if (m_page == CARD_PAGE_ADVANCED) {
        if (const cardSPEC *hyst = m_controller->cardById("load-hysteresis")) {
            if (selectedByScope(hyst)) {
                if (CardState *state = buildCard(
                        hyst, {},
                        {QStringLiteral("start-stop"), QStringLiteral("bearing")})) {
                    appendLayoutCard(state->group,
                                     QStringLiteral("load-hysteresis"), false);
                }
            }
        }
        if (const cardSPEC *net = m_controller->cardById("network-settings")) {
            if (selectedByScope(net)) {
                if (CardState *state = buildCard(net)) {
                    for (ItemState *it : state->items) {
                        if (!it || !it->toggle)
                            continue;
                        const QString id = itemText(it->item->id);
                        if (id == QStringLiteral("slow-start-idle"))
                            it->toggle->setText(
                                QStringLiteral("TCP Slow Start\nAfter Idle"));
                        else if (id == QStringLiteral("5g-keepalive"))
                            it->toggle->setText(
                                QStringLiteral("5G / CGNAT\nKeepalive"));
                        else if (id == QStringLiteral("nic-coalescing"))
                            it->toggle->setText(
                                QStringLiteral("NIC Coalescing\nHints"));
                        if (it->toggle->text().contains(QLatin1Char('\n')))
                            it->toggle->setMinimumHeight(46);
                    }
                    appendLayoutCard(state->group,
                                     QStringLiteral("network-settings"),
                                     m_scope == PageScope::NetworkOnly);
                }
            }
        }
        if (const cardSPEC *kern = m_controller->cardById("kernel-settings")) {
            if (selectedByScope(kern)) {
                if (CardState *state = buildCard(kern)) {
                    for (ItemState *it : state->items) {
                        if (!it || !it->item)
                            continue;
                        const QString id = itemText(it->item->id);
                        if (id == QStringLiteral("cpu-dma-latency") && it->toggle) {
                            it->toggle->setText(QStringLiteral(
                                "CPU DMA Latency / Deep C-State Guard"));
                        } else if (id == QStringLiteral("cfs-slice") && it->widget) {
                            for (QLabel *lbl : it->widget->findChildren<QLabel *>()) {
                                if (lbl->property("rowTitle").toBool()) {
                                    lbl->setText(QStringLiteral(
                                        "CFS Bandwidth Slice (BORE Scheduler "
                                        "Tunables)"));
                                    break;
                                }
                            }
                        }
                    }
                    appendLayoutCard(state->group,
                                     QStringLiteral("kernel-settings"),
                                     m_scope == PageScope::KernelOnly);
                }
            }
        }
        for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
            if (!card || !selectedByScope(card))
                continue;
            const QString id = itemText(card->id);
            if (id == QStringLiteral("load-hysteresis") ||
                id == QStringLiteral("network-settings") ||
                id == QStringLiteral("kernel-settings"))
                continue;
            if (CardState *state = buildCard(card))
                appendLayoutCard(state->group, id, false);
        }
        applySavedCardOrder();
        relayoutCards(true);
        return;
    }

    const QVector<const cardSPEC *> cards = m_controller->cardsForPage(m_page);
    for (const cardSPEC *card : cards) {
        if (!selectedByScope(card))
            continue;
        const QString id = itemText(card->id);
        CardState *state = buildCard(card);
        if (!state)
            continue;
        const bool full = id == QStringLiteral("cpu-dashboard") ||
                          id == QStringLiteral("system-profile") ||
                          id == QStringLiteral("hardware-modes");
        appendLayoutCard(state->group, id, full);
    }

    applySavedCardOrder();
    relayoutCards(true);
}

void CardPresenter::buildGpuPage()
{
    gpuDEVICE discovered[8];
    unsigned preferred = 0;
    const size_t count = gpu_telemetry_discover(discovered, 8, &preferred);
    m_gpus.clear();
    m_gpus.reserve(static_cast<qsizetype>(count));
    for (size_t i = 0; i < count; ++i)
        m_gpus.push_back(discovered[i]);
    m_selectedGpu = count > 0 ? preferred : 0;

    if (const cardSPEC *gpuSpec = m_controller->cardById("gpu-dashboard")) {
        CardState *state = buildCard(
            gpuSpec, QStringLiteral("GPU Dashboard"), {},
            {QStringLiteral("gpu-selector"), QStringLiteral("launch-lact"),
             QStringLiteral("launch-corectrl")});
        if (state) {
            m_gpuDashCard = state->group;
            if (auto *vb = qobject_cast<QVBoxLayout *>(
                    state->group->layout())) {
                auto *topBar = new QHBoxLayout();
                topBar->setContentsMargins(0, 0, 0, 4);
                topBar->setSpacing(10);

                m_gpuMetaLabel = new QLabel(state->group);
                m_gpuMetaLabel->setProperty("rowSubtitle", true);
                m_gpuMetaLabel->setVisible(false);

                m_gpuSelector = new QComboBox(state->group);
                makeOpaqueComboPopup(m_gpuSelector);
                m_gpuSelector->setSizePolicy(QSizePolicy::Maximum,
                                             QSizePolicy::Fixed);
                if (m_gpus.isEmpty()) {
                    m_gpuSelector->addItem(
                        QStringLiteral("No supported AMD GPU detected"),
                        QStringLiteral("none"));
                    m_gpuSelector->setEnabled(false);
                } else {
                    for (qsizetype gi = 0; gi < m_gpus.size(); ++gi) {
                        m_gpuSelector->addItem(itemText(m_gpus.at(gi).label),
                                               QString::number(gi));
                    }
                    if (m_selectedGpu < static_cast<unsigned>(m_gpus.size()))
                        m_gpuSelector->setCurrentIndex(
                            static_cast<int>(m_selectedGpu));
                }
                connect(m_gpuSelector, &QComboBox::currentIndexChanged, this,
                        [this](int idx) {
                            if (idx >= 0 && idx < m_gpus.size()) {
                                m_selectedGpu = static_cast<unsigned>(idx);
                                updateGpuTelemetry();
                            }
                        });

                auto *liveBtn = new QPushButton(
                    QIcon::fromTheme(
                        QStringLiteral("utilities-system-monitor"),
                        style()->standardIcon(QStyle::SP_ArrowForward)),
                    QStringLiteral("Live GPU Stats"), state->group);
                liveBtn->setObjectName(QStringLiteral("gpuLiveStatsBtn"));
                liveBtn->setProperty("liveStatsBadge", true);
                liveBtn->setCursor(Qt::PointingHandCursor);
                liveBtn->setToolTip(
                    QStringLiteral("Open live GPU telemetry visualizer"));
                connect(liveBtn, &QPushButton::clicked, this, [this] {
                    emit actionRequested(QStringLiteral("gpu-dashboard"),
                                         QStringLiteral("live-gpu-stats"));
                });

                topBar->addWidget(m_gpuMetaLabel, 1, Qt::AlignVCenter);
                topBar->addWidget(liveBtn, 0, Qt::AlignVCenter);
                topBar->addWidget(m_gpuSelector, 0, Qt::AlignVCenter);
                vb->insertLayout(0, topBar);
            }
            makeCardClickable(state->group, this);
            appendLayoutCard(state->group, QStringLiteral("gpu-dashboard"),
                             true);
        }
    }

    auto *launchRow = new QWidget(this);
    launchRow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto *launchGrid = new QGridLayout(launchRow);
    launchGrid->setContentsMargins(0, 0, 0, 0);
    launchGrid->setHorizontalSpacing(10);
    launchGrid->setColumnStretch(0, 1);
    launchGrid->setColumnStretch(1, 1);
    launchGrid->setColumnStretch(2, 1);

    auto launchExternal = [this](const QString &itemId) {
        MutationRequest req;
        req.cardId = QStringLiteral("gpu-dashboard");
        req.itemId = itemId;
        req.value = QStringLiteral("1");
        req.enabled = true;
        req.confirmed = true;
        (void)m_controller->apply({req});
    };

    m_gpuCoreCtrlButton =
        new SweepButton(QStringLiteral("CoreCtrl"), launchRow);
    m_gpuCoreCtrlButton->setObjectName(QStringLiteral("gpuCoreCtrlButton"));
    m_gpuCoreCtrlButton->setProperty("primaryAction", true);
    m_gpuCoreCtrlButton->setMinimumWidth(0);
    m_gpuCoreCtrlButton->setSizePolicy(QSizePolicy::Expanding,
                                       QSizePolicy::Fixed);
    connect(m_gpuCoreCtrlButton, &QPushButton::clicked, this,
            [launchExternal] {
                launchExternal(QStringLiteral("launch-corectrl"));
            });

    m_gpuLactButton = new SweepButton(QStringLiteral("LACT"), launchRow);
    m_gpuLactButton->setObjectName(QStringLiteral("gpuLactButton"));
    m_gpuLactButton->setProperty("primaryAction", true);
    m_gpuLactButton->setMinimumWidth(0);
    m_gpuLactButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_gpuLactButton, &QPushButton::clicked, this,
            [launchExternal] { launchExternal(QStringLiteral("launch-lact")); });

    m_gpuNoToolsLabel = new QLabel(
        QStringLiteral("No supported GPU launcher installed (LACT, CoreCtrl)"),
        launchRow);
    m_gpuNoToolsLabel->setProperty("rowSubtitle", true);
    m_gpuNoToolsLabel->setAlignment(Qt::AlignCenter);

    const bool hasLact = button_launcher_installed("lact") != 0;
    const bool hasCc = button_launcher_installed("corectrl") != 0;
    m_gpuCoreCtrlButton->setVisible(hasCc);
    m_gpuLactButton->setVisible(hasLact);
    m_gpuNoToolsLabel->setVisible(!hasLact && !hasCc);

    auto *ccSlot = new QWidget(launchRow);
    ccSlot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *ccSlotLay = new QHBoxLayout(ccSlot);
    ccSlotLay->setContentsMargins(0, 0, 0, 0);
    ccSlotLay->setSpacing(0);
    ccSlotLay->addWidget(m_gpuCoreCtrlButton, 1);

    auto *lactSlot = new QWidget(launchRow);
    lactSlot->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *lactSlotLay = new QHBoxLayout(lactSlot);
    lactSlotLay->setContentsMargins(0, 0, 0, 0);
    lactSlotLay->setSpacing(0);
    lactSlotLay->addWidget(m_gpuLactButton, 1);

    launchGrid->addItem(
        new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum),
        0, 0);
    launchGrid->addWidget(ccSlot, 0, 1, 1, 1);
    launchGrid->addWidget(lactSlot, 0, 2, 1, 1);
    launchGrid->addWidget(m_gpuNoToolsLabel, 1, 0, 1, 3);
    appendLayoutCard(launchRow, QStringLiteral("gpu-launchers"), true);

    for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
        if (!card || itemText(card->id) == QStringLiteral("gpu-dashboard"))
            continue;
        if (CardState *state = buildCard(card))
            appendLayoutCard(state->group, itemText(card->id), true);
    }

    updateGpuTelemetry();
    relayoutCards(true);
}

void CardPresenter::renderIrqBanner(const QString &payload)
{
    if (m_irqCells.size() < 8)
        return;
    auto extractKv = [&payload](const QString &key,
                                const QString &fallback) -> QString {
        const QString prefix = key + QLatin1Char('=');
        const QStringList parts =
            payload.split(QLatin1Char('|'), Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            if (part.startsWith(prefix))
                return part.mid(prefix.size()).trimmed();
        }
        return fallback;
    };

    const bool enabled = extractKv(QStringLiteral("EN"), QStringLiteral("0"))
                             .toInt() != 0;
    const QString values[8] = {
        enabled ? QStringLiteral("Enabled") : QStringLiteral("Disabled"),
        extractKv(QStringLiteral("GPU"), QStringLiteral("Unbound")),
        extractKv(QStringLiteral("NVME"), QStringLiteral("Unbound")),
        extractKv(QStringLiteral("USB"), QStringLiteral("Unbound")),
        extractKv(QStringLiteral("NIC"), QStringLiteral("Unbound")),
        extractKv(QStringLiteral("AUDIO"), QStringLiteral("Unbound")),
        extractKv(QStringLiteral("STEER"), QStringLiteral("Unknown")),
        extractKv(QStringLiteral("IRQBAL"), QStringLiteral("Unknown")),
    };
    static const char *const kKeys[8] = {
        "IRQ Affinity", "GPU",   "NVMe",         "USB",
        "NIC",          "Audio", "GPU Steering", "IRQ Balance"};
    for (int i = 0; i < 8; ++i) {
        m_irqCells[i]->setText(QStringLiteral("<b>%1:</b> %2")
                                   .arg(QString::fromLatin1(kKeys[i]),
                                        values[i].toHtmlEscaped()));
    }
}

void CardPresenter::buildThreadPage()
{
    m_irqConflictCard = new QGroupBox(this);
    m_irqConflictCard->setMinimumWidth(0);
    m_irqConflictCard->setSizePolicy(QSizePolicy::Expanding,
                                     QSizePolicy::Maximum);
    m_irqConflictCard->setProperty("cardMode", QStringLiteral("warning"));
    m_irqConflictCard->setProperty("titleless", true);
    auto *irqConfLay = new QVBoxLayout(m_irqConflictCard);
    irqConfLay->setContentsMargins(0, 0, 0, 0);
    m_irqConflictLabel = new QLabel(
        QStringLiteral("⚠ irqbalance.service is active — may override GPU "
                       "and peripheral IRQ affinity steering."),
        m_irqConflictCard);
    m_irqConflictLabel->setWordWrap(true);
    irqConfLay->addWidget(m_irqConflictLabel);
    m_irqConflictCard->setVisible(false);
    appendLayoutCard(m_irqConflictCard, QStringLiteral("irq-conflict-header"),
                     true);

    auto *banner = new QGroupBox(
        QStringLiteral("LIVE IRQ / CCD VERIFICATION READOUT"), this);
    banner->setMinimumWidth(0);
    banner->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    banner->setProperty("cardMode", QStringLiteral("banner"));
    auto *grid = new QGridLayout(banner);
    grid->setContentsMargins(14, 8, 14, 10);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(4);
    m_irqCells.clear();
    m_irqCells.reserve(8);
    for (int i = 0; i < 8; ++i) {
        auto *cell = new QLabel(banner);
        cell->setTextFormat(Qt::RichText);
        cell->setProperty("summaryValue", true);
        cell->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid->addWidget(cell, i / 3, i % 3);
        m_irqCells.push_back(cell);
    }
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);
    renderIrqBanner({});
    appendLayoutCard(banner, QStringLiteral("irq-verification"), true);

    if (const cardSPEC *vectors = m_controller->cardById("irq-vectors")) {
        if (CardState *state = buildCard(
                vectors, QStringLiteral("IRQ Vectors"), {},
                {QStringLiteral("irq-apply"), QStringLiteral("irq-reset")})) {
            appendLayoutCard(state->group, QStringLiteral("irq-vectors"),
                             false);
        }
    }

    if (const cardSPEC *topo =
            m_controller->cardById("irq-affinity-topology")) {
        if (CardState *state = buildCard(
                topo, QStringLiteral("Pinning / Affinity Topology Map"),
                {QStringLiteral("affinity-level")})) {
            if (auto *vb = qobject_cast<QVBoxLayout *>(
                    state->group->layout())) {
                m_topoMaskSummary = new QLabel(
                    QStringLiteral("Staged Pin Mask: Auto"), state->group);
                m_topoMaskSummary->setProperty("rowSubtitle", true);
                vb->addWidget(m_topoMaskSummary);

                auto *bar = new QFrame(state->group);
                bar->setObjectName(QStringLiteral("actionBar"));
                bar->setProperty("hasDivider", true);
                auto *bl = new QGridLayout(bar);
                bl->setContentsMargins(0, 8, 0, 2);
                bl->setHorizontalSpacing(10);
                auto *topoBtn = new SweepButton(
                    QStringLiteral("Topology Pin/Bind Map"), bar);
                topoBtn->setProperty("popupAction", true);
                topoBtn->setMinimumWidth(0);
                topoBtn->setSizePolicy(QSizePolicy::Expanding,
                                       QSizePolicy::Fixed);
                topoBtn->setIcon(
                    style()->standardIcon(QStyle::SP_ArrowForward));
                connect(topoBtn, &QPushButton::clicked, this, [this] {
                    emit actionRequested(
                        QStringLiteral("irq-affinity-topology"),
                        QStringLiteral("topology-map"));
                });
                packCompactActionGrid(bl, {topoBtn}, 3);
                vb->addWidget(bar);
            }
            appendLayoutCard(state->group,
                             QStringLiteral("irq-affinity-topology"), false);
        }
    }

    for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
        if (!card)
            continue;
        const QString id = itemText(card->id);
        if (id == QStringLiteral("irq-verification") ||
            id == QStringLiteral("irq-vectors") ||
            id == QStringLiteral("irq-affinity-topology") ||
            id == QStringLiteral("ccd-topology"))
            continue;
        if (CardState *state = buildCard(card))
            appendLayoutCard(state->group, id, false);
    }

    applySavedCardOrder();
    relayoutCards(true);
}

void CardPresenter::buildDeveloperPage()
{
    auto addActionBar = [this](QGroupBox *group,
                               const QVector<QPair<QString, QString>> &buttons,
                               const QString &cardId, bool divided) {
        auto *vb = qobject_cast<QVBoxLayout *>(group->layout());
        if (!vb)
            return;
        auto *bar = new QFrame(group);
        bar->setObjectName(QStringLiteral("actionBar"));
        bar->setProperty("hasDivider", divided);
        auto *bl = new QGridLayout(bar);
        bl->setContentsMargins(0, divided ? 8 : 2, 0, 2);
        bl->setHorizontalSpacing(10);
        bl->setVerticalSpacing(10);
        QVector<QWidget *> built;
        built.reserve(buttons.size());
        for (const auto &entry : buttons) {
            auto *btn = new SweepButton(escapeMnemonic(entry.first), bar);
            btn->setProperty("oneshotAction", true);
            btn->setMinimumWidth(0);
            QSizePolicy bsp(QSizePolicy::Ignored, QSizePolicy::Minimum);
            bsp.setHeightForWidth(true);
            btn->setSizePolicy(bsp);
            btn->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
            const QString itemId = entry.second;
            connect(btn, &QPushButton::clicked, this,
                    [this, cardId, itemId] {
                        emit actionRequested(cardId, itemId);
                    });
            built.push_back(btn);
        }
        packCompactActionGrid(bl, built, 3);
        vb->addWidget(bar);
    };

    /* 1. LIVE DIAGNOSTICS & CRASH DUMPS */
    auto *obsGroup =
        new QGroupBox(QStringLiteral("LIVE DIAGNOSTICS && CRASH DUMPS"), this);
    obsGroup->setMinimumWidth(0);
    obsGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    obsGroup->setProperty("cardMode", QStringLiteral("immediate"));
    auto *obsLay = new QVBoxLayout(obsGroup);
    obsLay->setContentsMargins(14, 10, 14, 12);
    addActionBar(
        obsGroup,
        {{QStringLiteral("Real-Time\nObserver"), QStringLiteral("observer")},
         {QStringLiteral("Crash\nCoreDumps"), QStringLiteral("coredumps")}},
        QStringLiteral("live-diagnostics"), false);
    appendLayoutCard(obsGroup, QStringLiteral("live-diagnostics"), false);

    /* 2. DEBUG & UI OVERRIDES */
    auto *ctrlGroup =
        new QGroupBox(QStringLiteral("DEBUG && UI OVERRIDES"), this);
    ctrlGroup->setMinimumWidth(0);
    ctrlGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    ctrlGroup->setProperty("cardMode", QStringLiteral("immediate"));
    auto *ctrlLayout = new QGridLayout(ctrlGroup);
    ctrlLayout->setContentsMargins(14, 10, 14, 12);
    ctrlLayout->setHorizontalSpacing(10);
    ctrlLayout->setVerticalSpacing(10);
    m_devForceUnsupportedToggle = new SweepButton(
        QStringLiteral("Expose Unsupported Options"), ctrlGroup);
    m_devForceUnsupportedToggle->setCheckable(true);
    m_devForceUnsupportedToggle->setProperty("toggleButton", true);
    m_devForceUnsupportedToggle->setMinimumWidth(0);
    {
        QSizePolicy dsp(QSizePolicy::Ignored, QSizePolicy::Minimum);
        dsp.setHeightForWidth(true);
        m_devForceUnsupportedToggle->setSizePolicy(dsp);
    }
    connect(m_devForceUnsupportedToggle, &QPushButton::toggled, this,
            [this](bool enabled) {
                const QString cmd =
                    QStringLiteral("SET_CONFIG FORCE_UNSUPPORTED_DISPLAY %1")
                        .arg(enabled ? 1 : 0);
                if (m_controller->requestCommands(98, {cmd}))
                    (void)m_controller->requestRefresh(CARD_PAGE_DEVELOPER);
            });
    m_devDebugLoggingToggle =
        new SweepButton(QStringLiteral("Debug Logging"), ctrlGroup);
    m_devDebugLoggingToggle->setCheckable(true);
    m_devDebugLoggingToggle->setProperty("toggleButton", true);
    m_devDebugLoggingToggle->setMinimumWidth(0);
    {
        QSizePolicy dsp(QSizePolicy::Ignored, QSizePolicy::Minimum);
        dsp.setHeightForWidth(true);
        m_devDebugLoggingToggle->setSizePolicy(dsp);
    }
    connect(m_devDebugLoggingToggle, &QPushButton::toggled, this,
            [this](bool enabled) {
                const QString cmd =
                    QStringLiteral("SET_CONFIG DEBUG_ENABLE %1")
                        .arg(enabled ? 1 : 0);
                if (m_controller->requestCommands(99, {cmd}))
                    (void)m_controller->requestRefresh(CARD_PAGE_DEVELOPER);
            });
    packPillGrid(ctrlLayout,
                 {m_devForceUnsupportedToggle, m_devDebugLoggingToggle}, 3);
    appendLayoutCard(ctrlGroup, QStringLiteral("debug-ui-overrides"), false);

    /* 3. CLANG-TIDY STATIC ANALYSIS */
    if (const cardSPEC *clang = m_controller->cardById("clang-tidy")) {
        if (CardState *state = buildCard(clang)) {
            addActionBar(state->group,
                         {{QStringLiteral("Analyze and Present Report"),
                           QStringLiteral("analyze-report")}},
                         QStringLiteral("clang-tidy"), true);
            appendLayoutCard(state->group, QStringLiteral("clang-tidy"), false);
        }
    }

    /* 4. CPPCHECK BUG HUNTING */
    if (const cardSPEC *cpp = m_controller->cardById("cppcheck")) {
        if (CardState *state = buildCard(cpp)) {
            for (ItemState *it : state->items) {
                if (!it || !it->toggle)
                    continue;
                const QString id = itemText(it->item->id);
                if (id == QStringLiteral("all"))
                    it->toggle->setText(QStringLiteral("All Cppcheck\nChecks"));
                else if (id == QStringLiteral("warnings"))
                    it->toggle->setText(QStringLiteral("Warning\nMessages"));
                else if (id == QStringLiteral("style"))
                    it->toggle->setText(QStringLiteral("Coding Style\nChecks"));
                else if (id == QStringLiteral("performance"))
                    it->toggle->setText(
                        QStringLiteral("Performance\nSuggestions"));
                else if (id == QStringLiteral("portability"))
                    it->toggle->setText(
                        QStringLiteral("Portability\nWarnings"));
                else if (id == QStringLiteral("information"))
                    it->toggle->setText(
                        QStringLiteral("Informational\nMessages"));
                if (it->toggle->text().contains(QLatin1Char('\n')))
                    it->toggle->setMinimumHeight(46);
            }
            addActionBar(state->group,
                         {{QStringLiteral("Analyze and Present Report"),
                           QStringLiteral("analyze-report")}},
                         QStringLiteral("cppcheck"), true);
            appendLayoutCard(state->group, QStringLiteral("cppcheck"), false);
        }
    }

    /* 5. VALGRIND RUNTIME ANALYSIS */
    if (const cardSPEC *val = m_controller->cardById("valgrind")) {
        if (CardState *state = buildCard(val)) {
            addActionBar(state->group,
                         {{QStringLiteral("Analyze and Present Report"),
                           QStringLiteral("analyze-report")}},
                         QStringLiteral("valgrind"), true);
            appendLayoutCard(state->group, QStringLiteral("valgrind"), false);
        }
    }

    /* 6. JOURNAL MAINTENANCE */
    auto *jmGroup =
        new QGroupBox(QStringLiteral("JOURNAL MAINTENANCE"), this);
    jmGroup->setMinimumWidth(0);
    jmGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    jmGroup->setProperty("cardMode", QStringLiteral("immediate"));
    auto *jmLay = new QVBoxLayout(jmGroup);
    jmLay->setContentsMargins(14, 10, 14, 12);
    addActionBar(
        jmGroup,
        {{QStringLiteral("Archive\nSession"), QStringLiteral("archive-session")},
         {QStringLiteral("Manual\nRotation"), QStringLiteral("manual-rotation")}},
        QStringLiteral("journal-maintenance"), false);
    appendLayoutCard(jmGroup, QStringLiteral("journal-maintenance"), false);

    /* 7. JOURNAL ROTATION SETTINGS & 8. AUDITS */
    if (const cardSPEC *journal = m_controller->cardById("journal-audits")) {
        if (CardState *rot = buildCard(
                journal, QStringLiteral("Journal Rotation Settings"),
                {QStringLiteral("journal-keep"),
                 QStringLiteral("journal-size")})) {
            appendLayoutCard(rot->group, QStringLiteral("journal-rotation"),
                             false);
        }
        if (CardState *aud = buildCard(
                journal, QStringLiteral("Audits"),
                {QStringLiteral("latency-timer"), QStringLiteral("dry-run")})) {
            appendLayoutCard(aud->group, QStringLiteral("audits"), false);
        }
    }

    for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
        if (!card)
            continue;
        const QString id = itemText(card->id);
        if (id == QStringLiteral("clang-tidy") ||
            id == QStringLiteral("cppcheck") ||
            id == QStringLiteral("valgrind") ||
            id == QStringLiteral("journal-audits"))
            continue;
        if (CardState *state = buildCard(card))
            appendLayoutCard(state->group, id, false);
    }

    applySavedCardOrder();
    relayoutCards(true);
}

void CardPresenter::renderProcessRules(const QString &payload)
{
    if (!m_procRulesList)
        return;
    m_procRulesList->clear();
    if (payload.isEmpty() || payload == QStringLiteral("EMPTY") ||
        payload == QStringLiteral("ERR") ||
        payload == QStringLiteral("No process rules")) {
        m_procRulesList->setVisible(false);
        return;
    }
    const QStringList lines =
        payload.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString proc = line.left(eq).trimmed();
        const QString route = line.mid(eq + 1).trimmed();
        const QString label =
            QStringLiteral("%1 -> %2")
                .arg(proc, route.compare(QStringLiteral("frequency"),
                                         Qt::CaseInsensitive) == 0
                               ? QStringLiteral("Frequency CCD (CCD1)")
                               : QStringLiteral("Cache CCD (CCD0)"));
        auto *item = new QListWidgetItem(label, m_procRulesList);
        item->setData(Qt::UserRole, proc);
    }
    m_procRulesList->setVisible(m_procRulesList->count() > 0);
}

void CardPresenter::renderGamesList(const QString &payload)
{
    m_gamesSysEntries.clear();
    m_gamesUsrEntries.clear();
    if (m_gamesUsrList)
        m_gamesUsrList->clear();

    if (!payload.isEmpty() && payload != QStringLiteral("EMPTY") &&
        payload != QStringLiteral("ERR")) {
        const QStringList lines =
            payload.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &raw : lines) {
            const QString line = raw.trimmed();
            if (line.startsWith(QStringLiteral("S:")) && line.size() > 2) {
                m_gamesSysEntries.push_back(line.mid(2).trimmed());
            } else if (line.startsWith(QStringLiteral("U:")) &&
                       line.size() > 2) {
                const QString entry = line.mid(2).trimmed();
                m_gamesUsrEntries.push_back(entry);
                if (m_gamesUsrList)
                    m_gamesUsrList->addItem(entry);
            }
        }
    }

    if (m_gamesSummaryLabel) {
        m_gamesSummaryLabel->setText(
            QStringLiteral("Built-in: %1  •  Custom: %2")
                .arg(m_gamesSysEntries.size())
                .arg(m_gamesUsrEntries.size()));
    }
    if (m_gamesUsrList)
        m_gamesUsrList->setVisible(!m_gamesUsrEntries.isEmpty());
}

void CardPresenter::showGamesListDialog()
{
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    dlg->setWindowTitle(QStringLiteral("Games Trigger List"));
    dlg->resize(520, 440);
    auto *vl = new QVBoxLayout(dlg);
    auto *info = new QLabel(
        QStringLiteral("Built-in: %1  •  Custom: %2")
            .arg(m_gamesSysEntries.size())
            .arg(m_gamesUsrEntries.size()),
        dlg);
    info->setProperty("summaryValue", true);
    vl->addWidget(info);

    auto *view = new QPlainTextEdit(dlg);
    view->setReadOnly(true);
    view->setProperty("monospace", true);
    QString text;
    text += QStringLiteral("Custom Triggers\n");
    if (m_gamesUsrEntries.isEmpty())
        text += QStringLiteral("  (none)\n");
    else
        for (const QString &e : m_gamesUsrEntries)
            text += QStringLiteral("  ") + e + QLatin1Char('\n');
    text += QStringLiteral("\nBuilt-in Triggers\n");
    if (m_gamesSysEntries.isEmpty())
        text += QStringLiteral("  (none)\n");
    else
        for (const QString &e : m_gamesSysEntries)
            text += QStringLiteral("  ") + e + QLatin1Char('\n');
    view->setPlainText(text);
    vl->addWidget(view, 1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
    connect(btns, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    vl->addWidget(btns);
    dlg->show();
}

void CardPresenter::buildProfilePage()
{
    const bool gamesOnly = (m_scope == PageScope::GamesOnly);

    if (!gamesOnly) {
        m_policyConflictCard = new QGroupBox(this);
        m_policyConflictCard->setMinimumWidth(0);
        m_policyConflictCard->setSizePolicy(QSizePolicy::Expanding,
                                            QSizePolicy::Maximum);
        m_policyConflictCard->setProperty("cardMode", QStringLiteral("warning"));
        m_policyConflictCard->setProperty("titleless", true);
        auto *polConfLay = new QVBoxLayout(m_policyConflictCard);
        polConfLay->setContentsMargins(0, 0, 0, 0);
        m_policyConflictLabel = new QLabel(m_policyConflictCard);
        m_policyConflictLabel->setWordWrap(true);
        polConfLay->addWidget(m_policyConflictLabel);
        m_policyConflictCard->setVisible(false);
        appendLayoutCard(m_policyConflictCard,
                         QStringLiteral("policy-conflict-header"), true);

        /* 1. PER-PROCESS WORKLOAD POLICIES */
        if (const cardSPEC *pol = m_controller->cardById("process-policies")) {
            if (CardState *state = buildCard(pol))
                appendLayoutCard(state->group, QStringLiteral("process-policies"),
                                 false);
        }

        /* 2. PROCESS PROFILE */
        auto *procGroup = new QGroupBox(QStringLiteral("PROCESS PROFILE"), this);
        procGroup->setMinimumWidth(0);
        procGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        procGroup->setProperty("cardMode", QStringLiteral("staged"));
        auto *pLay = new QVBoxLayout(procGroup);
        pLay->setContentsMargins(14, 10, 14, 12);
        pLay->setSpacing(8);

        auto *pRow = new QHBoxLayout();
        pRow->setSpacing(8);
        m_procNameEdit = new QLineEdit(procGroup);
        m_procNameEdit->setMinimumWidth(0);
        m_procNameEdit->setPlaceholderText(
            QStringLiteral("Process executable (e.g. blender)"));
        m_procPolicyCombo = new QComboBox(procGroup);
        makeOpaqueComboPopup(m_procPolicyCombo);
        m_procPolicyCombo->setSizeAdjustPolicy(
            QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_procPolicyCombo->setMinimumContentsLength(18);
        m_procPolicyCombo->addItem(QStringLiteral("Cache CCD (CCD0)"),
                                   QStringLiteral("cache"));
        m_procPolicyCombo->addItem(QStringLiteral("Frequency CCD (CCD1)"),
                                   QStringLiteral("frequency"));
        pRow->addWidget(m_procNameEdit, 1);
        pRow->addWidget(m_procPolicyCombo, 0);
        pLay->addLayout(pRow);

        auto *pBtnRow = new QHBoxLayout();
        pBtnRow->setSpacing(8);
        auto *pAdd = new SweepButton(QStringLiteral("Add"), procGroup);
        auto *pRem = new SweepButton(QStringLiteral("Remove Selected"), procGroup);
        pAdd->setMinimumWidth(0);
        pRem->setMinimumWidth(0);
        connect(pAdd, &QPushButton::clicked, this, [this] {
            const QString name = m_procNameEdit ? m_procNameEdit->text().trimmed()
                                                : QString();
            if (!validProfileToken(name))
                return;
            const QString route = m_procPolicyCombo
                                      ? m_procPolicyCombo->currentData().toString()
                                      : QStringLiteral("cache");
            if (m_controller->requestCommands(
                    62, {QStringLiteral("PROC_RULE add %1 %2").arg(name, route)})) {
                m_procNameEdit->clear();
                (void)m_controller->requestRefresh(CARD_PAGE_PROFILE);
            }
        });
        connect(pRem, &QPushButton::clicked, this, [this] {
            if (!m_procRulesList || !m_procRulesList->currentItem())
                return;
            const QString proc =
                m_procRulesList->currentItem()->data(Qt::UserRole).toString();
            if (proc.isEmpty())
                return;
            if (m_controller->requestCommands(
                    63, {QStringLiteral("PROC_RULE remove %1").arg(proc)})) {
                (void)m_controller->requestRefresh(CARD_PAGE_PROFILE);
            }
        });
        pBtnRow->addWidget(pAdd);
        pBtnRow->addWidget(pRem);
        pBtnRow->addStretch(1);
        pLay->addLayout(pBtnRow);

        m_procRulesList = new QListWidget(procGroup);
        m_procRulesList->setProperty("cardList", true);
        m_procRulesList->setMaximumHeight(120);
        m_procRulesList->setVisible(false);
        pLay->addWidget(m_procRulesList);
        appendLayoutCard(procGroup, QStringLiteral("process-profile"), false);
    }

    /* 3. GAMES PROFILE */
    auto *gamesGroup = new QGroupBox(QStringLiteral("GAMES PROFILE"), this);
    gamesGroup->setMinimumWidth(0);
    gamesGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    gamesGroup->setProperty("cardMode", QStringLiteral("staged"));
    auto *gLay = new QVBoxLayout(gamesGroup);
    gLay->setContentsMargins(14, 10, 14, 12);
    gLay->setSpacing(8);

    m_gameNameEdit = new QLineEdit(gamesGroup);
    m_gameNameEdit->setMinimumWidth(0);
    m_gameNameEdit->setPlaceholderText(
        QStringLiteral("Game executable substring (e.g. cyberpunk2077)"));
    gLay->addWidget(m_gameNameEdit);

    auto *gBtnRow = new QHBoxLayout();
    gBtnRow->setSpacing(8);
    auto *gAdd = new SweepButton(QStringLiteral("Add Trigger"), gamesGroup);
    auto *gRem =
        new SweepButton(QStringLiteral("Remove Selected"), gamesGroup);
    gAdd->setMinimumWidth(0);
    gRem->setMinimumWidth(0);
    connect(gAdd, &QPushButton::clicked, this, [this] {
        const QString name =
            m_gameNameEdit ? m_gameNameEdit->text().trimmed() : QString();
        if (!validProfileToken(name))
            return;
        if (m_controller->requestCommands(
                64, {QStringLiteral("GAME_ADD %1").arg(name)})) {
            m_gameNameEdit->clear();
            (void)m_controller->requestRefresh(CARD_PAGE_PROFILE);
        }
    });
    connect(gRem, &QPushButton::clicked, this, [this] {
        if (!m_gamesUsrList || !m_gamesUsrList->currentItem())
            return;
        const QString name = m_gamesUsrList->currentItem()->text().trimmed();
        if (name.isEmpty())
            return;
        if (m_controller->requestCommands(
                65, {QStringLiteral("GAME_REMOVE %1").arg(name)})) {
            (void)m_controller->requestRefresh(CARD_PAGE_PROFILE);
        }
    });
    gBtnRow->addWidget(gAdd);
    gBtnRow->addWidget(gRem);
    gBtnRow->addStretch(1);
    gLay->addLayout(gBtnRow);

    m_gamesUsrList = new QListWidget(gamesGroup);
    m_gamesUsrList->setProperty("cardList", true);
    m_gamesUsrList->setMaximumHeight(120);
    m_gamesUsrList->setVisible(false);
    gLay->addWidget(m_gamesUsrList);

    auto *gBar = new QFrame(gamesGroup);
    gBar->setObjectName(QStringLiteral("actionBar"));
    gBar->setProperty("hasDivider", true);
    auto *gBarLay = new QGridLayout(gBar);
    gBarLay->setContentsMargins(0, 8, 0, 2);
    gBarLay->setHorizontalSpacing(10);
    auto *gListBtn = new SweepButton(QStringLiteral("Games List"), gBar);
    gListBtn->setProperty("popupAction", true);
    gListBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(gListBtn, &QPushButton::clicked, this,
            &CardPresenter::showGamesListDialog);
    packCompactActionGrid(gBarLay, {gListBtn}, 3);
    gLay->addWidget(gBar);

    m_gamesSummaryLabel = new QLabel(
        QStringLiteral("Built-in: 0  •  Custom: 0"),
        gamesGroup);
    m_gamesSummaryLabel->setProperty("rowSubtitle", true);
    m_gamesSummaryLabel->setWordWrap(true);
    gLay->addWidget(m_gamesSummaryLabel);
    appendLayoutCard(gamesGroup, QStringLiteral("games-profile"), gamesOnly);

    if (!gamesOnly) {
        /* 4. PROFILE SNAPSHOT MANAGEMENT */
        auto *mgmtGroup =
            new QGroupBox(QStringLiteral("PROFILE SNAPSHOT MANAGEMENT"), this);
        mgmtGroup->setMinimumWidth(0);
        mgmtGroup->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        mgmtGroup->setProperty("cardMode", QStringLiteral("immediate"));
        auto *mLay = new QGridLayout(mgmtGroup);
        mLay->setContentsMargins(14, 10, 14, 12);
        mLay->setHorizontalSpacing(10);
        auto *mBtn = new SweepButton(QStringLiteral("Management"), mgmtGroup);
        mBtn->setProperty("popupAction", true);
        mBtn->setMinimumWidth(0);
        mBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(mBtn, &QPushButton::clicked, this, [this] {
            emit actionRequested(QStringLiteral("profile-manager"),
                                 QStringLiteral("management"));
        });
        packCompactActionGrid(mLay, {mBtn}, 3);
        appendLayoutCard(mgmtGroup, QStringLiteral("profile-snapshot-management"),
                         false);

        for (const cardSPEC *card : m_controller->cardsForPage(m_page)) {
            if (!card)
                continue;
            const QString id = itemText(card->id);
            if (id == QStringLiteral("process-policies") ||
                id == QStringLiteral("profile-manager") ||
                id == QStringLiteral("games-profile"))
                continue;
            if (CardState *state = buildCard(card))
                appendLayoutCard(state->group, id, false);
        }
    }

    applySavedCardOrder();
    relayoutCards(true);
}

QGroupBox *CardPresenter::buildDashboardCard(
    const QString &title,
    const QVector<QPair<QString, QString>> &rows)
{
    auto *group = new QGroupBox(escapeMnemonic(title.toUpper()), this);
    group->setMinimumWidth(0);
    group->setProperty("dashboardCard", true);
    group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    auto *layout = new QGridLayout(group);
    layout->setContentsMargins(14, 8, 14, 10);
    layout->setHorizontalSpacing(16);
    layout->setVerticalSpacing(4);
    int row = 0;
    for (const auto &entry : rows) {
        auto *label = new QLabel(entry.first + QStringLiteral(":"),
                                 group);
        label->setProperty("summaryLabel", true);
        auto *value = new QLabel(QStringLiteral("N/A"), group);
        value->setProperty("summaryValue", true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setWordWrap(true);
        layout->addWidget(label, row, 0);
        layout->addWidget(value, row, 1);
        m_dashboardLabels.insert(entry.second, label);
        m_dashboardValues.insert(entry.second, value);
        ++row;
        ++m_dashboardItemCount;
    }
    layout->setColumnStretch(1, 1);
    m_dashboardCards.push_back(group);
    return group;
}

bool CardPresenter::buildDashboard()
{
    if (m_page != CARD_PAGE_DASHBOARD)
        return false;

    auto *layout = qobject_cast<QGridLayout *>(QFrame::layout());
    if (!layout)
        return false;

    auto *service = buildDashboardCard(
        QStringLiteral("Service Status"),
        {{QStringLiteral("Service Status"), QStringLiteral("service")},
         {QStringLiteral("IPC Status"), QStringLiteral("ipc")},
         {QStringLiteral("eBPF Health"), QStringLiteral("ebpf")},
         {QStringLiteral("Process Tracked"), QStringLiteral("tracked")},
         {QStringLiteral("Scheduler Mode"), QStringLiteral("scheduler")}});
    auto *hardware = buildDashboardCard(
        QStringLiteral("Hardware Status"),
        {{QStringLiteral("v-Cache Mode"), QStringLiteral("vcache")},
         {QStringLiteral("Boost Mode"), QStringLiteral("boost")},
         {QStringLiteral("CCD State"), QStringLiteral("ccd")},
         {QStringLiteral("CCD0 State"), QStringLiteral("ccd0")},
         {QStringLiteral("CCD1 State"), QStringLiteral("ccd1")}});
    auto *system = buildDashboardCard(
        QStringLiteral("System Profile"),
        {{QStringLiteral("Driver Mode"), QStringLiteral("driver")},
         {QStringLiteral("EPP Profile"), QStringLiteral("epp")},
         {QStringLiteral("Dynamic EPP"), QStringLiteral("dynamicEpp")},
         {QStringLiteral("Governor"), QStringLiteral("governor")},
         {QStringLiteral("SMT Status"), QStringLiteral("smt")},
         {QStringLiteral("Platform"), QStringLiteral("platform")}});
    auto *power = buildDashboardCard(
        QStringLiteral("Power & Current Limits Status"),
        {{QStringLiteral("PPT"), QStringLiteral("ppt")},
         {QStringLiteral("TDC"), QStringLiteral("tdc")},
         {QStringLiteral("EDC"), QStringLiteral("edc")},
         {QStringLiteral("DRAM Speed"), QStringLiteral("memory")},
         {QStringLiteral("CPU Throttled"), QStringLiteral("throttled")},
         {QStringLiteral("AOD Status"), QStringLiteral("aod")}});

    layout->addWidget(service, 0, 0);
    layout->addWidget(hardware, 0, 1);
    layout->addWidget(system, 1, 0);
    layout->addWidget(power, 1, 1);

    m_powerCard = power;
    power->setCursor(Qt::PointingHandCursor);
    power->setToolTip(
        QStringLiteral("Click to view live AOD power telemetry."));
    power->installEventFilter(this);
    for (QLabel *child : power->findChildren<QLabel *>()) {
        child->setCursor(Qt::PointingHandCursor);
        child->installEventFilter(this);
    }

    const QVector<const cardSPEC *> cards =
        m_controller->cardsForPage(CARD_PAGE_DASHBOARD);
    for (const cardSPEC *spec : cards) {
        if (!spec ||
            itemText(spec->id) != QStringLiteral("quick-mode-switcher"))
            continue;
        auto *modeMenu = new QMenu(hardware);
        m_hardwareCard = hardware;
        m_hardwareModeMenu = modeMenu;
        hardware->setCursor(Qt::PointingHandCursor);
        hardware->setToolTip(
            QStringLiteral("Click to switch hardware mode."));
        hardware->installEventFilter(this);
        for (QLabel *child : hardware->findChildren<QLabel *>()) {
            child->setCursor(Qt::PointingHandCursor);
            child->installEventFilter(this);
        }
        for (size_t index = 0; index < spec->item_count; ++index) {
            const cardITEM *item = &spec->items[index];
            const QString id = itemText(item->id);
            const QString label =
                id == QStringLiteral("auto")
                    ? QStringLiteral("Auto/Reset")
                    : itemText(item->label);
            auto *action = modeMenu->addAction(label);
            action->setCheckable(true);
            action->setData(id);
            connect(action, &QAction::triggered, this,
                    [this, item](bool) {
                        MutationRequest request;
                        request.cardId =
                            QStringLiteral("quick-mode-switcher");
                        request.itemId = itemText(item->id);
                        request.value = QStringLiteral("1");
                        request.enabled = true;
                        request.confirmed = true;
                        (void)m_controller->apply({request});
                    });
        }
        break;
    }

    layout->setColumnStretch(0, 1);
    layout->setColumnStretch(1, 1);
    layout->setRowStretch(2, 1);
    updateDashboardSnapshot(m_controller->modelState());
    return true;
}

void CardPresenter::updateDashboardSnapshot(const ModelViewState &model)
{
    if (m_page != CARD_PAGE_DASHBOARD || m_dashboardValues.isEmpty())
        return;
    QString schedulerText = model.scheduler;
    if (model.connected && model.schedExtActive) {
        const QString ops = model.schedExtOps.isEmpty()
                                ? QStringLiteral("active")
                                : model.schedExtOps;
        if (schedulerText == QStringLiteral("ACTIVE")) {
            const QString eng =
                (model.detectionEngine == QStringLiteral("EBPF") ||
                 model.ebpf == QStringLiteral("HEALTHY"))
                    ? QStringLiteral("eBPF")
                    : QStringLiteral("Polling");
            schedulerText = QStringLiteral("ACTIVE (%1 + scx:%2)")
                                .arg(eng, ops);
        } else {
            schedulerText =
                QStringLiteral("%1 (scx:%2)").arg(schedulerText, ops);
        }
    }
    const QHash<QString, QString> values = {
        {QStringLiteral("service"), model.service},
        {QStringLiteral("ipc"), model.ipcStatus},
        {QStringLiteral("ebpf"), model.ebpf},
        {QStringLiteral("tracked"), model.processTracked},
        {QStringLiteral("scheduler"), schedulerText},
        {QStringLiteral("vcache"), model.vcache},
        {QStringLiteral("boost"), model.boost},
        {QStringLiteral("ccd"), model.ccd},
        {QStringLiteral("ccd0"), model.ccd0},
        {QStringLiteral("ccd1"), model.ccd1},
        {QStringLiteral("driver"), model.driver},
        {QStringLiteral("epp"), model.epp},
        {QStringLiteral("dynamicEpp"), model.dynamicEpp},
        {QStringLiteral("governor"), model.governor},
        {QStringLiteral("smt"), model.smt},
        {QStringLiteral("platform"), model.platform},
        {QStringLiteral("ppt"), model.ppt},
        {QStringLiteral("tdc"), model.tdc},
        {QStringLiteral("edc"), model.edc},
        {QStringLiteral("memory"), model.memory},
        {QStringLiteral("throttled"), model.cpuThrottled},
        {QStringLiteral("aod"),
         model.aodSupported ? QStringLiteral("ONLINE")
                            : QStringLiteral("OFFLINE")},
    };
    for (auto iterator = m_dashboardValues.cbegin();
         iterator != m_dashboardValues.cend(); ++iterator) {
        const QString value = values.value(iterator.key());
        const QString next = value.isEmpty() ? QStringLiteral("N/A") : value;
        if (iterator.value()->text() != next)
            iterator.value()->setText(next);
    }
    if (QLabel *dynLabel =
            m_dashboardLabels.value(QStringLiteral("dynamicEpp"))) {
        if (dynLabel->isVisible() != model.dynamicEppVisible)
            dynLabel->setVisible(model.dynamicEppVisible);
    }
    if (QLabel *dynValue =
            m_dashboardValues.value(QStringLiteral("dynamicEpp"))) {
        if (dynValue->isVisible() != model.dynamicEppVisible)
            dynValue->setVisible(model.dynamicEppVisible);
    }
    if (m_hardwareModeMenu) {
        const QString vcache = model.vcache.toUpper();
        for (QAction *action : m_hardwareModeMenu->actions()) {
            const QString id = action->data().toString();
            bool active = false;
            if (id == QStringLiteral("dual"))
                active = vcache.contains(QStringLiteral("DUAL"));
            else if (id == QStringLiteral("cache"))
                active = vcache.contains(QStringLiteral("CACHE")) &&
                         !vcache.contains(QStringLiteral("DUAL"));
            else if (id == QStringLiteral("frequency"))
                active = vcache.contains(QStringLiteral("FREQUENCY"));
            else if (id == QStringLiteral("default"))
                active = vcache.contains(QStringLiteral("DEFAULT"));
            else if (id == QStringLiteral("auto"))
                active = vcache.contains(QStringLiteral("AUTO")) ||
                         vcache.contains(QStringLiteral("CPPC"));
            action->setChecked(active);
        }
    }
}

bool CardPresenter::selectedByScope(const cardSPEC *card) const
{
    if (!card || m_scope == PageScope::All)
        return card != nullptr;
    const QString id = itemText(card->id);
    if (m_scope == PageScope::KernelOnly)
        return id == QStringLiteral("kernel-settings");
    if (m_scope == PageScope::NetworkOnly)
        return id == QStringLiteral("network-settings");
    if (m_scope == PageScope::GamesOnly)
        return id == QStringLiteral("games-profile");
    const bool desktop =
        id == QStringLiteral("interface-theme") ||
        id == QStringLiteral("desktop-options");
    return m_scope == PageScope::DesktopOptions ? desktop : !desktop;
}

CardPresenter::CardState *CardPresenter::buildCard(
    const cardSPEC *card, const QString &titleOverride,
    const QStringList &includeItems, const QStringList &excludeItems)
{
    if (!card)
        return nullptr;
    auto *state = new CardState;
    state->spec = card;
    const QString title =
        titleOverride.isEmpty() ? itemText(card->title) : titleOverride;
    state->group = new QGroupBox(escapeMnemonic(title.toUpper()), this);
    state->group->setMinimumWidth(0);
    state->group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    state->group->setProperty("cardMode", modeName(card->mode));
    state->group->setAccessibleName(title);

    auto *cardLayout = new QVBoxLayout(state->group);
    cardLayout->setContentsMargins(14, 10, 14, 12);
    cardLayout->setSpacing(6);

    const QString specId = itemText(card->id);
    if (specId == QStringLiteral("cpu-dashboard")) {
        auto *liveBtn = new QPushButton(
            QIcon::fromTheme(
                QStringLiteral("utilities-system-monitor"),
                style()->standardIcon(QStyle::SP_ArrowForward)),
            QStringLiteral("Live CPU Stats"), state->group);
        liveBtn->setObjectName(QStringLiteral("cpuLiveStatsBtn"));
        liveBtn->setProperty("liveStatsBadge", true);
        liveBtn->setCursor(Qt::PointingHandCursor);
        liveBtn->setToolTip(
            QStringLiteral("Open live CPU telemetry visualizer"));
        connect(liveBtn, &QPushButton::clicked, this, [this] {
            emit actionRequested(QStringLiteral("cpu-dashboard"),
                                 QStringLiteral("live-cpu-stats"));
        });
        cardLayout->addWidget(liveBtn, 0, Qt::AlignRight);
    }
    if (specId == QStringLiteral("kernel-settings")) {
        m_scxBanner = new QLabel(state->group);
        m_scxBanner->setProperty("warningBadge", true);
        m_scxBanner->setWordWrap(true);
        m_scxBanner->setVisible(false);
        cardLayout->addWidget(m_scxBanner);
    }

    const int maxPillCols = pillColumnsForCard(specId);
    QVector<ItemState *> pendingPills;
    QVector<ItemState *> pendingActions;
    ItemState *sysProfBoost = nullptr;
    ItemState *sysProfSave = nullptr;
    ItemState *sysProfLoad = nullptr;
    int formCount = 0;
    auto flushPills = [&]() {
        if (pendingPills.isEmpty())
            return;
        auto *pillGrid = new QGridLayout();
        pillGrid->setContentsMargins(0, formCount > 0 ? 8 : 2, 0, 2);
        pillGrid->setHorizontalSpacing(10);
        pillGrid->setVerticalSpacing(10);
        QVector<QWidget *> widgets;
        widgets.reserve(pendingPills.size());
        for (ItemState *it : pendingPills)
            widgets.push_back(it->widget);
        packPillGrid(pillGrid, widgets, maxPillCols);
        cardLayout->addLayout(pillGrid);
        state->pillSections.push_back({pillGrid, pendingPills});
        pendingPills.clear();
    };
    auto flushActions = [&]() {
        if (pendingActions.isEmpty())
            return;
        auto *bar = new QFrame(state->group);
        bar->setObjectName(QStringLiteral("actionBar"));
        bar->setProperty("hasDivider",
                         !state->pillSections.isEmpty() || formCount > 0);
        auto *barLayout = new QGridLayout(bar);
        barLayout->setContentsMargins(0, 8, 0, 2);
        barLayout->setHorizontalSpacing(10);
        barLayout->setVerticalSpacing(10);
        QVector<QWidget *> actWidgets;
        actWidgets.reserve(pendingActions.size());
        for (ItemState *act : pendingActions)
            actWidgets.push_back(act->widget);
        packCompactActionGrid(barLayout, actWidgets, 3);
        cardLayout->addWidget(bar);
        pendingActions.clear();
    };
    const bool isSysProfCard = specId == QStringLiteral("system-profile");
    const bool isNetworking =
        specId == QStringLiteral("network-settings");
    const bool deferPillsToBottom =
        specId == QStringLiteral("kernel-settings");
    for (size_t index = 0; index < card->item_count; ++index) {
        const cardITEM *item = &card->items[index];
        const QString itemId = itemText(item->id);
        if (!includeItems.isEmpty() && !includeItems.contains(itemId))
            continue;
        if (!excludeItems.isEmpty() && excludeItems.contains(itemId))
            continue;
        if (isNetworking && itemId == QStringLiteral("server-enabled"))
            flushPills();
        const QString subTitle = subsectionBeforeItem(specId, itemId);
        if (!subTitle.isEmpty()) {
            flushPills();
            auto *subLbl = new QLabel(subTitle, state->group);
            subLbl->setProperty("subsectionTitle", true);
            cardLayout->addWidget(subLbl);
        }
        QWidget *itemWidget =
            buildItem(state, item, static_cast<qsizetype>(index));
        if (!itemWidget)
            continue;
        if (isSysProfCard && itemId == QStringLiteral("boost")) {
            sysProfBoost = state->items.back();
            continue;
        }
        if (isSysProfCard && itemId == QStringLiteral("save-profile")) {
            sysProfSave = state->items.back();
            continue;
        }
        if (isSysProfCard && itemId == QStringLiteral("load-profile")) {
            sysProfLoad = state->items.back();
            continue;
        }
        const bool isSysProfAction =
            isSysProfCard && item->kind == CARD_ITEM_ACTION;
        if (isOneShotActionItem(card, item) || isSysProfAction) {
            pendingActions.push_back(state->items.back());
        } else if (cards_item_is_pill(card, item)) {
            pendingPills.push_back(state->items.back());
        } else {
            if (!deferPillsToBottom)
                flushPills();
            cardLayout->addWidget(itemWidget);
            ++formCount;
        }
    }
    flushPills();
    if (isSysProfCard && (sysProfBoost || sysProfSave || sysProfLoad)) {
        auto *spRow = new QGridLayout();
        spRow->setContentsMargins(0, 8, 0, 2);
        spRow->setHorizontalSpacing(10);
        spRow->setColumnStretch(0, 1);
        spRow->setColumnStretch(1, 1);
        spRow->setColumnStretch(2, 1);
        if (sysProfBoost && sysProfBoost->widget)
            spRow->addWidget(sysProfBoost->widget, 0, 0, 1, 1);
        spRow->addItem(
            new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum),
            0, 1);
        if (sysProfSave || sysProfLoad) {
            auto *subGrid = new QGridLayout();
            subGrid->setContentsMargins(0, 0, 0, 0);
            subGrid->setHorizontalSpacing(8);
            subGrid->setColumnStretch(0, 1);
            subGrid->setColumnStretch(1, 1);
            if (sysProfSave && sysProfSave->widget)
                subGrid->addWidget(sysProfSave->widget, 0, 0, 1, 1);
            if (sysProfLoad && sysProfLoad->widget)
                subGrid->addWidget(sysProfLoad->widget, 0, 1, 1, 1);
            spRow->addLayout(subGrid, 0, 2, 1, 1);
        }
        cardLayout->addLayout(spRow);
    }
    flushActions();
    if (specId == QStringLiteral("load-hysteresis")) {
        auto *bar = new QFrame(state->group);
        bar->setObjectName(QStringLiteral("actionBar"));
        bar->setProperty("hasDivider", true);
        auto *bl = new QGridLayout(bar);
        bl->setContentsMargins(0, 8, 0, 2);
        bl->setHorizontalSpacing(10);
        auto *baseBtn = new SweepButton(QStringLiteral("Baselines"), bar);
        baseBtn->setProperty("popupAction", true);
        baseBtn->setMinimumWidth(0);
        baseBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        baseBtn->setIcon(style()->standardIcon(QStyle::SP_ArrowForward));
        connect(baseBtn, &QPushButton::clicked, this, [this] {
            emit actionRequested(QStringLiteral("load-hysteresis"),
                                 QStringLiteral("baselines"));
        });
        packCompactActionGrid(bl, {baseBtn}, 3);
        cardLayout->addWidget(bar);
    }
    if (specId == QStringLiteral("kernel-settings")) {
        m_scxActionBar = new QFrame(state->group);
        m_scxActionBar->setObjectName(QStringLiteral("actionBar"));
        m_scxActionBar->setProperty("hasDivider", true);
        auto *barLayout = new QGridLayout(m_scxActionBar);
        barLayout->setContentsMargins(0, 8, 0, 2);
        barLayout->setHorizontalSpacing(10);
        m_scxLaunchButton =
            new SweepButton(QStringLiteral("⧉ SCX Manager"), m_scxActionBar);
        m_scxLaunchButton->setProperty("popupAction", true);
        connect(m_scxLaunchButton, &QPushButton::clicked, this, [this] {
            if (!m_scxBinPath.isEmpty())
                QProcess::startDetached(m_scxBinPath, {});
        });
        packCompactActionGrid(barLayout, {m_scxLaunchButton}, 3);
        m_scxActionBar->setVisible(false);
        cardLayout->addWidget(m_scxActionBar);
    }
    if (specId == QStringLiteral("cpu-dashboard")) {
        m_cpuDashCard = state->group;
        makeCardClickable(state->group, this);
    }
    m_cards.push_back(state);
    return state;
}

QWidget *CardPresenter::buildItem(CardState *state, const cardITEM *item,
                                  qsizetype index)
{
    if (!state || !item)
        return nullptr;
    auto *itemState = new ItemState;
    itemState->card = state;
    itemState->item = item;
    itemState->snapshotIndex = index;
    state->items.push_back(itemState);

    const QString cardId = itemText(state->spec->id);
    const QString itemId = itemText(item->id);
    const bool isSysProf = cardId == QStringLiteral("system-profile");
    const bool isSysProfAction =
        isSysProf && item->kind == CARD_ITEM_ACTION;
    const bool isPill = cards_item_is_pill(state->spec, item) != 0;
    const bool isTelemetry = item->kind == CARD_ITEM_TELEMETRY;
    const bool isStacked = item->kind == CARD_ITEM_SLIDER;
    const QString subtitleText = itemSubtitle(cardId, itemId);

    auto *row = new QWidget(state->group);
    itemState->widget = row;
    row->setObjectName(QStringLiteral("cardItem"));
    row->setMinimumWidth(0);
    if (isPill)
        row->setProperty("pillCell", true);
    if (isTelemetry || isSysProfAction)
        row->setProperty("compactRow", true);

    const bool showText = item->kind != CARD_ITEM_TOGGLE &&
                          item->kind != CARD_ITEM_ACTION;
    const bool useInlineGrid =
        !isStacked && !isPill && !isSysProfAction && !isTelemetry && showText;

    QBoxLayout *layout = nullptr;
    QGridLayout *gridLayout = nullptr;
    if (useInlineGrid) {
        gridLayout = new QGridLayout(row);
        gridLayout->setContentsMargins(0, 6, 0, 8);
        gridLayout->setHorizontalSpacing(10);
        gridLayout->setVerticalSpacing(2);
        gridLayout->setColumnStretch(0, 1);
    } else if (isStacked) {
        layout = new QVBoxLayout(row);
        layout->setContentsMargins(0, 6, 0, 8);
        layout->setSpacing(6);
    } else {
        layout = new QHBoxLayout(row);
        if (isPill || isSysProfAction) {
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(0);
        } else if (isTelemetry) {
            layout->setContentsMargins(4, 1, 4, 1);
            layout->setSpacing(12);
        } else {
            layout->setContentsMargins(0, 6, 0, 8);
            layout->setSpacing(10);
        }
    }

    auto *label = new QLabel(
        isTelemetry ? (itemText(item->label) + QLatin1Char(':'))
                    : itemText(item->label),
        row);
    label->setProperty(isTelemetry ? "summaryLabel" : "rowTitle", true);
    label->setWordWrap(!isTelemetry);
    if (!isTelemetry) {
        QSizePolicy lsp(QSizePolicy::Expanding, QSizePolicy::Minimum);
        lsp.setHeightForWidth(true);
        label->setSizePolicy(lsp);
    }
    if (isTelemetry)
        label->setMinimumWidth(196);
    const bool hasSub =
        showText && !subtitleText.isEmpty() && !isPill && !isTelemetry;
    if (useInlineGrid) {
        gridLayout->addWidget(label, 0, 0, Qt::AlignVCenter);
        if (hasSub) {
            auto *sub = new QLabel(subtitleText, row);
            sub->setProperty("rowSubtitle", true);
            sub->setWordWrap(true);
            QSizePolicy ssp(QSizePolicy::Expanding, QSizePolicy::Minimum);
            ssp.setHeightForWidth(true);
            sub->setSizePolicy(ssp);
            gridLayout->addWidget(sub, 1, 0, 1, 2);
        }
    } else if (showText) {
        auto *textLayout = new QVBoxLayout();
        textLayout->setContentsMargins(0, 0, 0, 0);
        textLayout->setSpacing(2);
        textLayout->addWidget(label);

        if (hasSub) {
            auto *sub = new QLabel(subtitleText, row);
            sub->setProperty("rowSubtitle", true);
            sub->setWordWrap(true);
            QSizePolicy ssp(QSizePolicy::Expanding, QSizePolicy::Minimum);
            ssp.setHeightForWidth(true);
            sub->setSizePolicy(ssp);
            textLayout->addWidget(sub);
        }
        if (isStacked)
            layout->addLayout(textLayout);
        else if (isTelemetry)
            layout->addLayout(textLayout, 0);
        else
            layout->addLayout(textLayout, 1);
    } else {
        label->setVisible(false);
    }

    auto addControl = [&](QWidget *w, int stretch = 0,
                          Qt::Alignment align = {}) {
        if (gridLayout) {
            gridLayout->addWidget(w, 0, 1, 1, 1, align);
            if (stretch > 0)
                gridLayout->setColumnStretch(1, stretch);
        } else if (layout) {
            layout->addWidget(w, stretch, align);
        }
    };

    const QString initial = itemText(item->default_value);
    itemState->baseline = initial;
    itemState->value = initial;

    switch (item->kind) {
    case CARD_ITEM_TELEMETRY: {
        auto *value = new QLabel(initial.isEmpty()
                                     ? QStringLiteral("Unavailable")
                                     : initial,
                                 row);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setProperty("telemetryValue", true);
        value->setWordWrap(true);
        layout->addWidget(value, 1);
        itemState->input = nullptr;
        break;
    }
    case CARD_ITEM_TOGGLE: {
        itemState->toggle =
            new SweepButton(escapeMnemonic(itemText(item->label)), row);
        itemState->toggle->setCheckable(true);
        itemState->toggle->setProperty("toggleButton", true);
        itemState->toggle->setMinimumWidth(0);
        QSizePolicy tsp(QSizePolicy::Expanding, QSizePolicy::Minimum);
        tsp.setHeightForWidth(true);
        itemState->toggle->setSizePolicy(tsp);
        itemState->toggle->setChecked(boolValue(initial));
        layout->addWidget(itemState->toggle, 1);
        connect(itemState->toggle, &QPushButton::toggled, this,
                [this, itemState](bool checked) {
                    changed(itemState);
                    if (itemState->card && itemState->item &&
                        itemText(itemState->card->spec->id) ==
                            QStringLiteral("system-profile") &&
                        itemText(itemState->item->id) ==
                            QStringLiteral("dynamic-epp")) {
                        for (ItemState *peer : itemState->card->items) {
                            if (peer && peer->dropdown && peer->item &&
                                itemText(peer->item->id) ==
                                    QStringLiteral("epp")) {
                                peer->dropdown->setEnabled(
                                    peer->enabled && !m_busy && !checked);
                                break;
                            }
                        }
                    }
                });
        break;
    }
    case CARD_ITEM_SLIDER:
    case CARD_ITEM_NUMBER: {
        itemState->number = new QSpinBox(row);
        itemState->number->setMinimumWidth(86);
        const int minimum = item->minimum != 0 || item->maximum != 0
                                ? item->minimum
                                : std::numeric_limits<int>::min();
        const int maximum = item->minimum != 0 || item->maximum != 0
                                ? item->maximum
                                : std::numeric_limits<int>::max();
        itemState->number->setRange(minimum, maximum);
        itemState->number->setSingleStep(item->step > 0 ? item->step : 1);
        itemState->number->setValue(initial.toInt());
        if (item->unit)
            itemState->number->setSuffix(QStringLiteral(" %1")
                                             .arg(itemText(item->unit)));
        if (item->kind == CARD_ITEM_SLIDER) {
            auto *sliderRow = new QWidget(row);
            auto *sh = new QHBoxLayout(sliderRow);
            sh->setContentsMargins(0, 2, 0, 0);
            sh->setSpacing(10);
            itemState->slider = new QSlider(Qt::Horizontal, sliderRow);
            itemState->slider->setRange(minimum, maximum);
            itemState->slider->setSingleStep(
                item->step > 0 ? item->step : 1);
            itemState->slider->setValue(initial.toInt());
            sh->addWidget(itemState->slider, 1);
            sh->addWidget(itemState->number, 0);
            layout->addWidget(sliderRow);
            connect(itemState->slider, &QSlider::valueChanged, this,
                    [itemState](int value) {
                        QSignalBlocker blocker(itemState->number);
                        itemState->number->setValue(value);
                    });
            connect(itemState->slider, &QSlider::sliderReleased, this,
                    [this, itemState] { changed(itemState); });
            connect(itemState->number, &QSpinBox::valueChanged, this,
                    [itemState](int value) {
                        QSignalBlocker blocker(itemState->slider);
                        itemState->slider->setValue(value);
                    });
        } else {
            addControl(itemState->number, 0, Qt::AlignVCenter);
        }
        connect(itemState->number, &QSpinBox::valueChanged, this,
                [this, itemState](int) { changed(itemState); });
        connect(itemState->number, &QSpinBox::editingFinished, this,
                [this, itemState] { changed(itemState); });
        break;
    }
    case CARD_ITEM_DROPDOWN:
        if (cardId == QStringLiteral("process-policies") &&
            itemId == QStringLiteral("default-policy")) {
            itemState->dropdown = new CompactLabelComboBox(row);
        } else {
            itemState->dropdown = new QComboBox(row);
        }
        makeOpaqueComboPopup(itemState->dropdown);
        itemState->dropdown->setMinimumWidth(140);
        itemState->dropdown->setMaximumWidth(210);
        itemState->dropdown->setSizePolicy(QSizePolicy::Maximum,
                                           QSizePolicy::Fixed);
        itemState->dropdown->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        if (localThemeItem(state->spec, item) &&
            itemText(item->id) == QStringLiteral("color")) {
            for (qsizetype optionIndex = 0;
                 optionIndex < colorLabels().size(); ++optionIndex)
                itemState->dropdown->addItem(
                    colorLabels().at(optionIndex),
                    colorValues().at(optionIndex));
        } else if (localThemeItem(state->spec, item) &&
                   itemText(item->id) == QStringLiteral("font")) {
            for (qsizetype optionIndex = 0;
                 optionIndex < fontLabels().size(); ++optionIndex)
                itemState->dropdown->addItem(
                    fontLabels().at(optionIndex),
                    fontValues().at(optionIndex));
        } else if (localGpuItem(state->spec, item) &&
                   itemText(item->id) == QStringLiteral("gpu-selector")) {
            if (m_gpus.isEmpty()) {
                itemState->dropdown->addItem(
                    QStringLiteral("No supported AMD GPU detected"),
                    QStringLiteral("none"));
            } else {
                for (qsizetype gi = 0; gi < m_gpus.size(); ++gi) {
                    itemState->dropdown->addItem(
                        itemText(m_gpus.at(gi).label),
                        QString::number(gi));
                }
                if (m_selectedGpu < static_cast<unsigned>(m_gpus.size()))
                    itemState->dropdown->setCurrentIndex(
                        static_cast<int>(m_selectedGpu));
            }
            connect(itemState->dropdown, &QComboBox::currentIndexChanged, this,
                    [this](int idx) {
                        if (idx >= 0 && idx < m_gpus.size()) {
                            m_selectedGpu = static_cast<unsigned>(idx);
                            updateGpuTelemetry();
                        }
                    });
            addControl(itemState->dropdown, 0, Qt::AlignVCenter);
            break;
        } else {
            for (size_t optionIndex = 0; optionIndex < item->option_count;
                 ++optionIndex) {
                itemState->dropdown->addItem(
                    itemText(item->options[optionIndex].label),
                    itemText(item->options[optionIndex].value));
            }
        }
        if (itemState->dropdown->count() == 0 && !initial.isEmpty())
            itemState->dropdown->addItem(initial, initial);
        int selectedIndex;
        selectedIndex = itemState->dropdown->findData(initial);
        if (selectedIndex >= 0)
            itemState->dropdown->setCurrentIndex(selectedIndex);
        connect(itemState->dropdown, &QComboBox::currentIndexChanged, this,
                [this, itemState](int) { changed(itemState); });
        addControl(itemState->dropdown, 0, Qt::AlignVCenter);
        break;
    case CARD_ITEM_INPUT:
        itemState->input = new QLineEdit(initial, row);
        itemState->input->setMinimumWidth(110);
        itemState->input->setClearButtonEnabled(true);
        connect(itemState->input, &QLineEdit::editingFinished, this,
                [this, itemState] { changed(itemState); });
        addControl(itemState->input, 1, Qt::AlignVCenter);
        break;
    case CARD_ITEM_ACTION: {
        itemState->action =
            new SweepButton(escapeMnemonic(itemText(item->label)), row);
        itemState->action->setMinimumWidth(0);
        const bool isProfileCta =
            isSysProf && (itemId == QStringLiteral("save-profile") ||
                          itemId == QStringLiteral("load-profile"));
        const bool isDanger =
            state->spec->mode == CARD_MODE_DANGER ||
            itemText(item->id) == QStringLiteral("emergency-override");
        const bool isMode =
            itemText(state->spec->id) == QStringLiteral("hardware-modes");
        const bool isPrimary = item->launcher_id != nullptr;
        const bool isOneShot = isOneShotActionItem(state->spec, item) &&
                               !isPrimary;
        itemState->action->setProperty("dangerAction", isDanger);
        itemState->action->setProperty("modeButton", isMode);
        itemState->action->setProperty("primaryAction", isPrimary && !isDanger);
        itemState->action->setProperty("oneshotAction", isOneShot);
        itemState->action->setProperty(
            "popupAction", !isProfileCta && !isDanger && !isMode &&
                               !isPrimary && !isOneShot);
        if (isOneShot)
            itemState->action->setIcon(
                style()->standardIcon(QStyle::SP_MediaPlay));
        else if (!isProfileCta && !isDanger && !isMode && !isPrimary)
            itemState->action->setIcon(
                style()->standardIcon(QStyle::SP_ArrowForward));
        if (isDanger) {
            itemState->action->setMinimumWidth(200);
            itemState->action->setMaximumWidth(360);
        }
        QSizePolicy asp(isSysProfAction ? QSizePolicy::Fixed
                                        : QSizePolicy::Expanding,
                        isSysProfAction ? QSizePolicy::Fixed
                                        : QSizePolicy::Minimum);
        asp.setHeightForWidth(!isSysProfAction);
        itemState->action->setSizePolicy(asp);
        connect(itemState->action, &QPushButton::clicked, this,
                [this, itemState] {
                    const QString cardId =
                        itemText(itemState->card->spec->id);
                    const QString itemId =
                        itemText(itemState->item->id);
                    const bool opensDialog =
                        cardId == QStringLiteral("profile-manager") ||
                        (cardId == QStringLiteral("system-profile") &&
                         (itemId == QStringLiteral("floor-frequency") ||
                          itemId == QStringLiteral("save-profile") ||
                          itemId == QStringLiteral("load-profile"))) ||
                        (cardId == QStringLiteral("journal-audits") &&
                         itemId == QStringLiteral("dry-run"));
                    if (opensDialog ||
                        (!itemState->item->apply_command &&
                         !itemState->item->button_id &&
                         !itemState->item->launcher_id)) {
                        emit actionRequested(
                            cardId, itemId);
                        return;
                    }
                    itemState->actionQueued = true;
                    itemState->value = QStringLiteral("1");
                    setItemDirty(itemState, true);
                    if (itemState->card->spec->mode ==
                            CARD_MODE_IMMEDIATE ||
                        itemState->card->spec->mode ==
                            CARD_MODE_CURRENT) {
                        submitImmediate(itemState);
                    }
                });
        layout->addWidget(itemState->action, 1);
        break;
    }
    case CARD_ITEM_TOPOLOGY:
        if (itemText(state->spec->id) ==
                QStringLiteral("irq-affinity-topology") &&
            itemText(item->id) == QStringLiteral("topology-map")) {
            itemState->action =
                new SweepButton(QStringLiteral("View Topology Map"), row);
            itemState->action->setProperty("popupAction", true);
            connect(itemState->action, &QPushButton::clicked, this,
                    [this, itemState] {
                        emit actionRequested(
                            itemText(itemState->card->spec->id),
                            itemText(itemState->item->id));
                    });
            addControl(itemState->action, 0, Qt::AlignRight | Qt::AlignVCenter);
            break;
        }
        [[fallthrough]];
    case CARD_ITEM_LOG:
        itemState->text = new QPlainTextEdit(initial, row);
        itemState->text->setReadOnly(true);
        itemState->text->setMaximumBlockCount(1000);
        itemState->text->setMinimumHeight(
            item->kind == CARD_ITEM_TOPOLOGY ? 88 : 112);
        itemState->text->setProperty("monospace", true);
        addControl(itemState->text, 1);
        break;
    case CARD_ITEM_COUNT:
        break;
    }

    if (localThemeItem(state->spec, item)) {
        const ThemePreferences prefs = loadThemePreferences();
        const QString val = localThemeValue(prefs, itemText(item->id));
        itemState->visible = true;
        itemState->enabled = true;
        itemState->baseline = val;
        itemState->value = val;
        setControlValue(itemState, val);
        row->setEnabled(true);
    } else if (localGpuItem(state->spec, item)) {
        itemState->visible = true;
        itemState->enabled =
            itemText(item->id) == QStringLiteral("gpu-selector")
                ? !m_gpus.isEmpty()
                : true;
        row->setEnabled(itemState->enabled);
    } else {
        row->setEnabled(false);
    }
    return row;
}

void CardPresenter::updateGpuTelemetry()
{
    if (m_page != CARD_PAGE_GPU)
        return;
    gpuSAMPLE sample{};
    const gpuDEVICE *selected =
        (!m_gpus.isEmpty() &&
         m_selectedGpu < static_cast<unsigned>(m_gpus.size()))
            ? &m_gpus.at(static_cast<qsizetype>(m_selectedGpu))
            : nullptr;
    if (m_gpuMetaLabel) {
        if (selected) {
            m_gpuMetaLabel->setText(
                QStringLiteral("%1  •  PCI %2")
                    .arg(itemText(selected->card_name),
                         itemText(selected->pci_slot)));
            m_gpuMetaLabel->setVisible(true);
        } else {
            m_gpuMetaLabel->setVisible(false);
        }
    }
    gpu_telemetry_sample(selected, &sample);

    for (CardState *card : m_cards) {
        if (!card->spec ||
            itemText(card->spec->id) != QStringLiteral("gpu-dashboard"))
            continue;
        for (ItemState *item : card->items) {
            const QString id = itemText(item->item->id);
            if (id == QStringLiteral("gpu-load"))
                setControlValue(item, itemText(sample.load));
            else if (id == QStringLiteral("gpu-clocks"))
                setControlValue(item, itemText(sample.clocks));
            else if (id == QStringLiteral("gpu-memory"))
                setControlValue(item, itemText(sample.memory));
            else if (id == QStringLiteral("gpu-power"))
                setControlValue(item, itemText(sample.power));
            else if (id == QStringLiteral("gpu-temperature"))
                setControlValue(item, itemText(sample.temperatures));
            else if (id == QStringLiteral("gpu-fan"))
                setControlValue(item, itemText(sample.fan));
        }
    }
}

QString CardPresenter::controlValue(const ItemState *state) const
{
    if (!state)
        return {};
    if (state->toggle)
        return state->toggle->isChecked()
                   ? (state->item->value_on
                          ? itemText(state->item->value_on)
                          : QStringLiteral("1"))
                   : (state->item->value_off
                          ? itemText(state->item->value_off)
                          : QStringLiteral("0"));
    if (state->dropdown)
        return state->dropdown->currentData().toString();
    if (state->number)
        return QString::number(state->number->value());
    if (state->input)
        return state->input->text();
    if (state->actionQueued)
        return QStringLiteral("1");
    return state->value;
}

void CardPresenter::setControlValue(ItemState *state, const QString &value)
{
    if (!state)
        return;
    state->value = value;
    QSignalBlocker widgetBlocker(state->widget);
    if (state->toggle) {
        const bool checked = boolValue(value);
        if (state->toggle->isChecked() != checked) {
            QSignalBlocker blocker(state->toggle);
            state->toggle->setChecked(checked);
        }
    } else if (state->dropdown) {
        QSignalBlocker blocker(state->dropdown);
        int index = state->dropdown->findData(value);
        if (index < 0 && !value.isEmpty()) {
            state->dropdown->addItem(value, value);
            index = state->dropdown->count() - 1;
        }
        if (index >= 0 && state->dropdown->currentIndex() != index)
            state->dropdown->setCurrentIndex(index);
    } else if (state->number) {
        const bool ok = !value.isEmpty();
        const int target = ok ? value.toInt() : state->number->minimum();
        if (state->number->value() != target) {
            QSignalBlocker numberBlocker(state->number);
            state->number->setValue(target);
        }
        if (state->slider && state->slider->value() != state->number->value()) {
            QSignalBlocker sliderBlocker(state->slider);
            state->slider->setValue(state->number->value());
        }
    } else if (state->input) {
        if (state->input->text() != value) {
            QSignalBlocker blocker(state->input);
            state->input->setText(value);
        }
    } else if (state->text) {
        if (state->text->toPlainText() != value)
            state->text->setPlainText(value);
    } else if (state->widget && !state->action) {
        const QList<QLabel *> labels =
            state->widget->findChildren<QLabel *>();
        const QString formatted = unitValue(state->item, value);
        if (labels.size() > 1 && labels.last()->text() != formatted)
            labels.last()->setText(formatted);
    }
}

void CardPresenter::setItemDirty(ItemState *state, bool dirty)
{
    if (!state)
        return;
    if (state->dirty == dirty)
        return;
    state->dirty = dirty;
    state->widget->setProperty("dirty", dirty);
    state->widget->style()->unpolish(state->widget);
    state->widget->style()->polish(state->widget);
    emit dirtyChanged(dirtyCount());
}

void CardPresenter::changed(ItemState *state)
{
    if (!state)
        return;
    state->value = controlValue(state);
    setItemDirty(state, state->value != state->baseline);
    if (state->dirty &&
        state->card->spec->mode == CARD_MODE_IMMEDIATE &&
        !m_busy)
        submitImmediate(state);
}

void CardPresenter::submitImmediate(ItemState *state)
{
    if (!state || m_busy)
        return;
    if (!confirmRequest(state)) {
        state->value = state->baseline;
        state->actionQueued = false;
        setControlValue(state, state->baseline);
        setItemDirty(state, false);
        return;
    }
    const bool queued =
        m_controller->apply({requestFor(state)});
    if (!queued)
        state->widget->setToolTip(QStringLiteral(
            "A worker request is already active; use Apply when it finishes."));
}

QVector<MutationRequest> CardPresenter::pendingRequests() const
{
    QVector<MutationRequest> requests;
    for (const CardState *card : m_cards) {
        for (const ItemState *item : card->items) {
            if (!item->dirty)
                continue;
            if (localThemeItem(card->spec, item->item))
                continue;
            if (!confirmRequest(item))
                return {};
            requests.push_back(requestFor(item));
        }
    }
    return requests;
}

MutationRequest CardPresenter::requestFor(const ItemState *state) const
{
    MutationRequest request;
    if (!state)
        return request;
    request.cardId = itemText(state->card->spec->id);
    request.itemId = itemText(state->item->id);
    request.value = state->value;
    request.enabled = boolValue(state->value);
    request.confirmed = true;
    if (state->item->kind == CARD_ITEM_ACTION)
        request.value = QStringLiteral("1");
    return request;
}

bool CardPresenter::confirmRequest(const ItemState *state) const
{
    if (!state || !state->item)
        return false;
    const buttonSPEC *button =
        state->item->button_id ? button_find(state->item->button_id) : nullptr;
    const bool requiresConfirmation =
        state->card->spec->mode == CARD_MODE_DANGER ||
        (button && button->confirm_required);
    if (!requiresConfirmation)
        return true;
    return QMessageBox::question(
               const_cast<CardPresenter *>(this),
               QStringLiteral("Confirm change"),
               QStringLiteral("Apply %1?").arg(
                   itemText(state->item->label)),
               QMessageBox::Apply | QMessageBox::Cancel,
               QMessageBox::Cancel) == QMessageBox::Apply;
}

void CardPresenter::setInteractionsEnabled(bool enabled)
{
    if (m_devModeToggle && m_devModeToggle->isEnabled() != enabled)
        m_devModeToggle->setEnabled(enabled);
    for (CardState *card : m_cards) {
        for (ItemState *item : card->items) {
            const bool next = enabled && item->enabled;
            if (item->widget->isEnabled() != next)
                item->widget->setEnabled(next);
        }
    }
}

PageWidget::PageWidget(Controller *controller, cardPAGE page, PageScope scope,
                       QWidget *parent)
    : QWidget(parent)
    , m_presenter(new CardPresenter(controller, page, scope, this))
{
    static constexpr int kMaxContentWidth = 1360;
    setObjectName(QStringLiteral("pageRoot"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 16, 24, 20);
    layout->setSpacing(14);
    if (page == CARD_PAGE_DASHBOARD) {
        m_hero = new QFrame(this);
        m_hero->setObjectName(QStringLiteral("pageHero"));
        m_hero->setMaximumWidth(kMaxContentWidth);
        auto *heroLayout = new QVBoxLayout(m_hero);
        heroLayout->setContentsMargins(8, 4, 8, 4);
        auto *artwork = new QLabel(m_hero);
        artwork->setObjectName(QStringLiteral("heroArtwork"));
        artwork->setAlignment(Qt::AlignCenter);
        QPixmap pixmap(QStringLiteral(":/org/x3d-toggle/brand/hero.png"));
        if (pixmap.isNull())
            pixmap.load(QStringLiteral("/usr/share/x3d-toggle/hero.png"));
        artwork->setPixmap(pixmap.scaled(220, 140, Qt::KeepAspectRatio,
                                         Qt::SmoothTransformation));
        heroLayout->addWidget(artwork, 1);
        auto *heroWrap = new QHBoxLayout();
        heroWrap->setContentsMargins(0, 0, 0, 0);
        heroWrap->addWidget(m_hero, 1);
        layout->addLayout(heroWrap);
    }
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *scrollHost = new QWidget(scroll);
    scrollHost->setObjectName(QStringLiteral("pageScrollHost"));
    auto *hostLayout = new QHBoxLayout(scrollHost);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    hostLayout->setSpacing(0);
    m_presenter->setMaximumWidth(kMaxContentWidth);
    m_presenter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    hostLayout->addWidget(m_presenter, 1);
    scroll->setWidget(scrollHost);
    layout->addWidget(scroll);
    connect(m_presenter, &CardPresenter::dirtyChanged, this,
            &PageWidget::dirtyChanged);
    connect(m_presenter, &CardPresenter::actionRequested, this,
            &PageWidget::actionRequested);
    connect(m_presenter, &CardPresenter::interfacePreferencesApplied, this,
            &PageWidget::interfacePreferencesApplied);
    connect(m_presenter, &CardPresenter::ycruncherStateChanged, this,
            &PageWidget::ycruncherStateChanged);
}

bool PageWidget::hasDirty() const noexcept
{
    return m_presenter->hasDirty();
}

int PageWidget::dirtyCount() const
{
    return m_presenter->dirtyCount();
}

bool PageWidget::apply()
{
    return m_presenter->apply();
}

void PageWidget::cancel()
{
    m_presenter->cancel();
}

void PageWidget::defaultValues()
{
    m_presenter->defaultValues();
}

bool PageWidget::setItemValue(const QString &cardId, const QString &itemId,
                              const QString &value)
{
    return m_presenter->setItemValue(cardId, itemId, value);
}

CardPresenter *PageWidget::presenter() const noexcept
{
    return m_presenter;
}

cardPAGE PageWidget::page() const noexcept
{
    return m_presenter->page();
}

void PageWidget::setPageTitle(const QString &title)
{
    if (m_presenter->page() == CARD_PAGE_DASHBOARD || title.isEmpty())
        return;
    if (!m_pageTitle) {
        m_pageTitle = new QLabel(title.toUpper(), this);
        m_pageTitle->setProperty("pageTitle", true);
        m_pageTitle->setMaximumWidth(1360);
        if (auto *layout = qobject_cast<QVBoxLayout *>(QWidget::layout())) {
            auto *titleWrap = new QHBoxLayout();
            titleWrap->setContentsMargins(0, 0, 0, 0);
            titleWrap->addWidget(m_pageTitle, 1);
            layout->insertLayout(0, titleWrap);
        }
    } else {
        m_pageTitle->setText(title.toUpper());
    }
}
