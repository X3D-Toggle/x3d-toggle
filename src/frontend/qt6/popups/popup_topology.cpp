#include "popup_topology.hpp"

#include "../lib/widgets.hpp"
#include "error.h"
#include "libc.h"

#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kOpPrefcoreRanks = 214;
constexpr int kOpApplyTopology = 215;

QSet<int> parseMask(const QString &mask, int maximum)
{
    QSet<int> result;
    const QString trimmed = mask.trimmed();
    if (trimmed.isEmpty() ||
        trimmed.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0) {
        return result;
    }
    const QStringList groups =
        trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (QString group : groups) {
        group = group.trimmed();
        const qsizetype dash = group.indexOf(QLatin1Char('-'));
        bool firstOk = false;
        bool lastOk = false;
        int first = 0;
        int last = 0;
        if (dash >= 0) {
            first = group.left(dash).toInt(&firstOk);
            last = group.mid(dash + 1).toInt(&lastOk);
        } else {
            first = last = group.toInt(&firstOk);
            lastOk = firstOk;
        }
        if (!firstOk || !lastOk || first < 0 || last < first)
            continue;
        const int boundedLast = std::min(last, maximum - 1);
        for (int core = first; core <= boundedLast; ++core)
            result.insert(core);
    }
    return result;
}

QString formatPrefcoreRanks(const QString &response)
{
    static const QString kUnsupported = QStringLiteral(
        "amd_pstate_prefcore_ranking: Not exposed on active kernel");
    if (response.isEmpty())
        return kUnsupported;

    const qsizetype supPos = response.indexOf(QStringLiteral("SUPPORTED="));
    const qsizetype ranksPos = response.indexOf(QStringLiteral("RANKS="));
    if (supPos < 0 || ranksPos < 0)
        return kUnsupported;

    const QString supTail = response.mid(supPos + 10);
    const qsizetype supEnd = supTail.indexOf(QLatin1Char('|'));
    const int supported =
        (supEnd >= 0 ? supTail.left(supEnd) : supTail).trimmed().toInt();
    if (supported == 0)
        return kUnsupported;

    QString ranksStr = response.mid(ranksPos + 6);
    const qsizetype bar = ranksStr.indexOf(QLatin1Char('|'));
    if (bar >= 0)
        ranksStr = ranksStr.left(bar);

    const QStringList parts =
        ranksStr.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return kUnsupported;

    QString out;
    const int limit = std::min<int>(static_cast<int>(parts.size()), 64);
    for (int i = 0; i < limit; ++i) {
        const int rank = parts.at(i).trimmed().toInt();
        out += QStringLiteral("C%1: %2")
                   .arg(i, 2, 10, QLatin1Char('0'))
                   .arg(rank, 3, 10, QLatin1Char(' '));
        if (i + 1 < limit)
            out += ((i + 1) % 4 == 0) ? QStringLiteral("\n")
                                      : QStringLiteral("   ");
    }
    return out.isEmpty() ? kUnsupported : out;
}

} // namespace

TopologyDialog::TopologyDialog(Controller *controller, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
{
    setWindowTitle(QStringLiteral("Topology Pin / Bind Map"));
    setMinimumSize(640, 520);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *content = new QWidget(scroll);
    auto *body = new QVBoxLayout(content);
    body->setContentsMargins(0, 0, 4, 0);
    body->setSpacing(12);

    /* 1. Live CPPC Preferred-Core Ranking card (matches GTK4 popup_topology.c) */
    auto *rankCard = new QGroupBox(
        QStringLiteral("AMD_PSTATE_PREFCORE_RANKING (LIVE CPPC RANK PER CORE)"),
        content);
    rankCard->setProperty("cardMode", QStringLiteral("current"));
    auto *rankLay = new QVBoxLayout(rankCard);
    rankLay->setContentsMargins(12, 8, 12, 10);
    m_prefcoreLabel = new QLabel(
        QStringLiteral("Probing CPPC preferred-core rankings..."), rankCard);
    m_prefcoreLabel->setProperty("summaryValue", true);
    m_prefcoreLabel->setWordWrap(true);
    m_prefcoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rankLay->addWidget(m_prefcoreLabel);
    body->addWidget(rankCard);

    /* 2. Interactive 8-column Core Pin Map card */
    auto *pinCard = new QGroupBox(
        QStringLiteral("CORE PIN MAP (ACTIVE = CACHE / PRIMARY SET)"), content);
    pinCard->setProperty("cardMode", QStringLiteral("current"));
    auto *pinLay = new QVBoxLayout(pinCard);
    pinLay->setContentsMargins(12, 8, 12, 12);
    pinLay->setSpacing(10);

    m_summaryLabel = new QLabel(pinCard);
    m_summaryLabel->setObjectName(QStringLiteral("topologySummary"));
    m_summaryLabel->setProperty("rowSubtitle", true);
    m_summaryLabel->setWordWrap(true);
    pinLay->addWidget(m_summaryLabel);

    const ModelViewState &initModel = m_controller->modelState();
    int total = initModel.totalCores;
    if (total <= 0) {
        const long nproc = ::sysconf(_SC_NPROCESSORS_ONLN);
        total = nproc > 0 ? static_cast<int>(nproc) : 16;
    }
    total = std::clamp(total, 1, 64);

    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);
    m_coreButtons.reserve(total);
    for (int i = 0; i < total; ++i) {
        auto *btn = new SweepButton(QStringLiteral("C%1").arg(i), pinCard);
        btn->setCheckable(true);
        btn->setProperty("toggleButton", true);
        btn->setMinimumWidth(0);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        connect(btn, &QPushButton::toggled, this,
                &TopologyDialog::onCoreToggled);
        grid->addWidget(btn, i / 8, i % 8);
        m_coreButtons.push_back(btn);
    }
    for (int c = 0; c < 8; ++c)
        grid->setColumnStretch(c, 1);
    pinLay->addLayout(grid);
    body->addWidget(pinCard);
    body->addStretch(1);

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    /* Footer bar */
    auto *footer = new QHBoxLayout();
    footer->addStretch(1);
    auto *closeBtn = new SweepButton(QStringLiteral("Close Window"), this);
    closeBtn->setProperty("primaryAction", true);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    connect(m_controller, &Controller::commandsCompleted, this,
            &TopologyDialog::onCommandsCompleted);
    connect(m_controller, &Controller::refreshCompleted, this,
            [this](int page, int, const ModelViewState &,
                   const QVector<CardViewState> &) {
                if (static_cast<cardPAGE>(page) == CARD_PAGE_THREAD)
                    updateTopology();
            });

    updateTopology();
    pollPrefcoreRanks();

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(1000);
    connect(m_pollTimer, &QTimer::timeout, this,
            &TopologyDialog::pollPrefcoreRanks);
    m_pollTimer->start();
}

TopologyDialog::~TopologyDialog()
{
    if (m_pollTimer)
        m_pollTimer->stop();
}

void TopologyDialog::pollPrefcoreRanks()
{
    if (!m_controller || m_controller->busy())
        return;
    (void)m_controller->requestCommands(
        kOpPrefcoreRanks, {QStringLiteral("PREFCORE_RANKS")});
}

void TopologyDialog::onCoreToggled()
{
    if (m_syncing || !m_controller)
        return;
    QStringList selected;
    for (int i = 0; i < m_coreButtons.size(); ++i) {
        if (m_coreButtons.at(i)->isChecked())
            selected.push_back(QString::number(i));
    }
    const QString cacheMask =
        selected.isEmpty() ? QStringLiteral("none")
                           : selected.join(QLatin1Char(','));
    const ModelViewState &model = m_controller->modelState();
    const QString freqMask =
        model.frequencyMask.trimmed().isEmpty()
            ? QStringLiteral("none")
            : model.frequencyMask.trimmed();
    const QString cmd =
        QStringLiteral("SET_AFFINITY_CONFIG %1 %2").arg(cacheMask, freqMask);
    (void)m_controller->requestCommands(kOpApplyTopology, {cmd});
}

void TopologyDialog::onCommandsCompleted(int operation,
                                         const QVector<CommandResult> &results)
{
    if (operation == kOpPrefcoreRanks) {
        if (!m_prefcoreLabel)
            return;
        if (results.isEmpty() || results.first().error != ERR_SUCCESS) {
            m_prefcoreLabel->setText(QStringLiteral(
                "amd_pstate_prefcore_ranking: Not exposed on active kernel"));
            return;
        }
        m_prefcoreLabel->setText(formatPrefcoreRanks(results.first().response));
        return;
    }
    if (operation == kOpApplyTopology && m_controller) {
        (void)m_controller->requestRefresh(CARD_PAGE_THREAD);
    }
}

void TopologyDialog::updateTopology()
{
    if (!m_controller)
        return;
    const ModelViewState &model = m_controller->modelState();
    if (m_summaryLabel) {
        m_summaryLabel->setText(
            QStringLiteral("Cache Mask: %1   |   Frequency Mask: %2   |   "
                           "Total Threads: %3")
                .arg(model.cacheMask.isEmpty() ? QStringLiteral("N/A")
                                               : model.cacheMask,
                     model.frequencyMask.isEmpty() ? QStringLiteral("N/A")
                                                   : model.frequencyMask)
                .arg(model.totalCores > 0 ? model.totalCores
                                          : static_cast<int>(m_coreButtons.size())));
    }
    const QSet<int> cache =
        parseMask(model.cacheMask, static_cast<int>(m_coreButtons.size()));
    m_syncing = true;
    for (int i = 0; i < m_coreButtons.size(); ++i)
        m_coreButtons.at(i)->setChecked(cache.contains(i));
    m_syncing = false;
}
