#include "pg_ycruncher.hpp"

#include "theme.hpp"
#include "widgets.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSizePolicy>
#include <QSocketNotifier>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString escapeMnemonic(QString text)
{
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

bool isVisibilityTrigger(ycFIELD_ID id)
{
    return id == YC_FIELD_MODE || id == YC_FIELD_MEM_UNIT ||
           id == YC_FIELD_THREADS_AUTO || id == YC_FIELD_AFFINITY_MODE ||
           id == YC_FIELD_CUSTOM_CONST || id == YC_FIELD_CUSTOM_STORAGE;
}

void splitMetricDisplay(const char *raw, QString &primary, QString &detail)
{
    primary = QStringLiteral("--");
    detail.clear();
    if (!raw || !raw[0])
        return;
    const QString text = QString::fromUtf8(raw).trimmed();
    if (text.isEmpty() || text == QStringLiteral("--"))
        return;

    const qsizetype parenPos = text.indexOf(QLatin1Char('('));
    if (parenPos > 0) {
        primary = text.left(parenPos).trimmed();
        QString inner = text.mid(parenPos + 1).trimmed();
        if (inner.endsWith(QLatin1Char(')')))
            inner.chop(1);
        detail = inner.trimmed();
        return;
    }

    const qsizetype plusPos = text.indexOf(QLatin1Char('+'));
    if (plusPos > 0) {
        primary = text.left(plusPos).trimmed();
        detail = text.mid(plusPos).simplified();
        return;
    }

    primary = text;
}

} // namespace

YcruncherPage::YcruncherPage(QWidget *parent)
    : QWidget(parent)
{
    m_fieldKinds.fill(FieldKind::None);
    buildUi();

    ycFACADE_OPS ops{};
    ops.on_binary_changed = &YcruncherPage::cbBinary;
    ops.on_telemetry_changed = &YcruncherPage::cbTelemetry;
    ops.on_log_output = &YcruncherPage::cbLog;
    ops.on_config_changed = &YcruncherPage::cbConfig;
    ops.on_watches_changed = &YcruncherPage::cbWatches;
    ops.on_notify = nullptr;
    yc_facade_init(&m_facade, &ops, this);
}

YcruncherPage::~YcruncherPage()
{
    if (m_watchedWindow)
        m_watchedWindow->removeEventFilter(this);
    rebindWatches(-1, -1);
    yc_facade_shutdown(&m_facade);
}

bool YcruncherPage::isAvailable()
{
    return yc_facade_is_available(&m_facade);
}

void YcruncherPage::reloadState()
{
    yc_facade_reload_state(&m_facade);
}

void YcruncherPage::refreshLayout()
{
    syncWindowMaximizedState(true);
}

void YcruncherPage::syncTopologyMasks(const QString &cacheMask,
                                      const QString &freqMask)
{
    yc_facade_sync_topology(&m_facade, cacheMask.toUtf8().constData(),
                            freqMask.toUtf8().constData());
}

void YcruncherPage::cbBinary(const ycBINARY_VIEW *v, void *ctx)
{
    if (auto *self = static_cast<YcruncherPage *>(ctx); self && v)
        self->renderBinary(*v);
}

void YcruncherPage::cbTelemetry(const ycTELEMETRY_VIEW *v, void *ctx)
{
    if (auto *self = static_cast<YcruncherPage *>(ctx); self && v)
        self->renderTelemetry(*v);
}

void YcruncherPage::cbLog(const char *text, size_t len, bool clearFirst,
                          void *ctx)
{
    if (auto *self = static_cast<YcruncherPage *>(ctx))
        self->renderLog(text, len, clearFirst);
}

void YcruncherPage::cbConfig(const ycCONFIG *cfg, const ycVISIBILITY_VIEW *v,
                             void *ctx)
{
    if (auto *self = static_cast<YcruncherPage *>(ctx); self && cfg && v)
        self->renderConfig(*cfg, *v);
}

void YcruncherPage::cbWatches(int pipeFd, int auxFd, void *ctx)
{
    if (auto *self = static_cast<YcruncherPage *>(ctx))
        self->rebindWatches(pipeFd, auxFd);
}

QComboBox *YcruncherPage::makeCombo(ycOPT_GROUP group, QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->setMinimumWidth(140);
    combo->setMaximumWidth(268);
    combo->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    styleComboBoxPopup(combo);
    size_t count = 0;
    const char *const *labels = yc_facade_options(group, &count);
    for (size_t i = 0; i < count; ++i)
        combo->addItem(QString::fromUtf8(labels[i]));
    return combo;
}

QPushButton *YcruncherPage::makeActionButton(const ycACTION_DESC &act,
                                             QWidget *parent)
{
    auto *btn = new SweepButton(escapeMnemonic(QString::fromUtf8(act.label)),
                                parent);
    btn->setMinimumWidth(0);
    if (act.style == YC_BTN_ACTION)
        btn->setProperty("oneshotAction", true);
    else if (act.style == YC_BTN_DANGER)
        btn->setProperty("dangerAction", true);
    if (act.id > YC_ACT_NONE && act.id < YC_ACT_COUNT)
        m_actions[act.id] = btn;
    const ycACTION_ID id = act.id;
    connect(btn, &QPushButton::clicked, this, [this, id] {
        dispatchAction(id);
    });
    return btn;
}

void YcruncherPage::registerField(ycFIELD_ID id, QWidget *widget,
                                  FieldKind kind)
{
    if (id > YC_FIELD_NONE && id < YC_FIELD_COUNT) {
        m_fields[id] = widget;
        m_fieldKinds[id] = kind;
    }
}

QWidget *YcruncherPage::makeFormRow(const char *title, const char *subtitle,
                                    QWidget *control, bool stacked,
                                    QWidget *parent)
{
    auto *row = new QWidget(parent);
    row->setObjectName(QStringLiteral("cardItem"));

    if (stacked) {
        auto *lay = new QVBoxLayout(row);
        lay->setContentsMargins(0, 6, 0, 8);
        lay->setSpacing(4);

        auto *titleLbl =
            new QLabel(QString::fromUtf8(title ? title : ""), row);
        titleLbl->setProperty("rowTitle", true);
        titleLbl->setWordWrap(true);
        lay->addWidget(titleLbl);

        if (subtitle && subtitle[0]) {
            auto *subLbl = new QLabel(QString::fromUtf8(subtitle), row);
            subLbl->setProperty("rowSubtitle", true);
            subLbl->setWordWrap(true);
            lay->addWidget(subLbl);
        }
        if (control) {
            lay->addSpacing(2);
            lay->addWidget(control);
        }
    } else {
        auto *textLay = new QVBoxLayout();
        textLay->setContentsMargins(0, 0, 0, 0);
        textLay->setSpacing(2);

        auto *titleLbl =
            new QLabel(QString::fromUtf8(title ? title : ""), row);
        titleLbl->setProperty("rowTitle", true);
        titleLbl->setWordWrap(true);
        textLay->addWidget(titleLbl);

        if (subtitle && subtitle[0]) {
            auto *subLbl = new QLabel(QString::fromUtf8(subtitle), row);
            subLbl->setProperty("rowSubtitle", true);
            subLbl->setWordWrap(true);
            textLay->addWidget(subLbl);
        }

        auto *lay = new QHBoxLayout(row);
        lay->setContentsMargins(0, 6, 0, 8);
        lay->setSpacing(12);
        lay->addLayout(textLay, 1);
        if (control)
            lay->addWidget(control, 0, Qt::AlignVCenter);
    }
    return row;
}

QWidget *YcruncherPage::buildRowWidget(const ycROW_DESC &r, QWidget *parent)
{
    const int maxVal =
        r.dynamic_max_cpus ? static_cast<int>(yc_logical_cpu_count()) : r.max_val;
    const int stepVal = r.step_val > 0 ? r.step_val : 1;

    switch (r.kind) {
    case YC_ROW_DROPDOWN: {
        auto *cb = makeCombo(r.opt_group, parent);
        registerField(r.field_a, cb, FieldKind::Dropdown);
        if (isVisibilityTrigger(r.field_a)) {
            connect(cb, &QComboBox::currentIndexChanged, this,
                    &YcruncherPage::onControlChanged);
        }
        return makeFormRow(r.title, r.subtitle, cb, false, parent);
    }
    case YC_ROW_CHECKBOX: {
        auto *chk = new QCheckBox(
            escapeMnemonic(QString::fromUtf8(r.label_a ? r.label_a : "")),
            parent);
        registerField(r.field_a, chk, FieldKind::Checkbox);
        if (isVisibilityTrigger(r.field_a)) {
            connect(chk, &QCheckBox::toggled, this,
                    &YcruncherPage::onControlChanged);
        }
        return makeFormRow(r.title, r.subtitle, chk, true, parent);
    }
    case YC_ROW_NUMBER: {
        auto *sp = new QSpinBox(parent);
        sp->setRange(r.min_val, maxVal);
        sp->setSingleStep(stepVal);
        registerField(r.field_a, sp, FieldKind::Number);
        QWidget *row = makeFormRow(r.title, r.subtitle, sp, false, parent);
        if (r.field_a == YC_FIELD_CUSTOM_SQRT_RADICAND)
            m_sqrtRow = row;
        return row;
    }
    case YC_ROW_ENTRY: {
        auto *ent = new QLineEdit(parent);
        ent->setMinimumWidth(0);
        ent->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (r.label_a)
            ent->setPlaceholderText(QString::fromUtf8(r.label_a));
        registerField(r.field_a, ent, FieldKind::Entry);
        return makeFormRow(r.title, r.subtitle, ent, true, parent);
    }
    case YC_ROW_NUM_DROPDOWN: {
        auto *box = new QWidget(parent);
        auto *hl = new QHBoxLayout(box);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(8);
        auto *sp = new QSpinBox(box);
        sp->setRange(r.min_val, maxVal);
        sp->setSingleStep(stepVal);
        sp->setFixedWidth(88);
        auto *cb = makeCombo(r.opt_group, box);
        cb->setMinimumWidth(120);
        cb->setMaximumWidth(224);
        registerField(r.field_a, sp, FieldKind::Number);
        registerField(r.field_b, cb, FieldKind::Dropdown);
        if (isVisibilityTrigger(r.field_b)) {
            connect(cb, &QComboBox::currentIndexChanged, this,
                    &YcruncherPage::onControlChanged);
        }
        hl->addWidget(sp);
        hl->addWidget(cb);
        return makeFormRow(r.title, r.subtitle, box, false, parent);
    }
    case YC_ROW_CHECK_NUMBER: {
        auto *box = new QWidget(parent);
        auto *hl = new QHBoxLayout(box);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(10);
        auto *chk =
            new QCheckBox(QString::fromUtf8(r.label_a ? r.label_a : ""), box);
        auto *sp = new QSpinBox(box);
        sp->setRange(r.min_val, maxVal);
        sp->setSingleStep(stepVal);
        sp->setValue(maxVal);
        sp->setFixedWidth(96);
        registerField(r.field_a, chk, FieldKind::Checkbox);
        registerField(r.field_b, sp, FieldKind::Number);
        if (isVisibilityTrigger(r.field_a)) {
            connect(chk, &QCheckBox::toggled, this,
                    &YcruncherPage::onControlChanged);
        }
        hl->addWidget(chk, 0);
        hl->addWidget(sp, 0);
        hl->addStretch(1);
        return makeFormRow(r.title, r.subtitle, box, true, parent);
    }
    case YC_ROW_DROPDOWN_ENTRY: {
        auto *row = new QWidget(parent);
        row->setObjectName(QStringLiteral("cardItem"));
        auto *outer = new QVBoxLayout(row);
        outer->setContentsMargins(0, 6, 0, 8);
        outer->setSpacing(6);

        auto *topWidget = new QWidget(row);
        auto *top = new QHBoxLayout(topWidget);
        top->setContentsMargins(0, 0, 0, 0);
        top->setSpacing(12);
        auto *titleLbl =
            new QLabel(QString::fromUtf8(r.title ? r.title : ""), topWidget);
        titleLbl->setProperty("rowTitle", true);
        titleLbl->setWordWrap(true);
        auto *cb = makeCombo(r.opt_group, topWidget);
        cb->setMaximumWidth(248);
        top->addWidget(titleLbl, 1);
        top->addWidget(cb, 0, Qt::AlignVCenter);
        outer->addWidget(topWidget);

        if (r.subtitle && r.subtitle[0]) {
            auto *subLbl = new QLabel(QString::fromUtf8(r.subtitle), row);
            subLbl->setProperty("rowSubtitle", true);
            subLbl->setWordWrap(true);
            outer->addWidget(subLbl);
        }

        auto *ent = new QLineEdit(row);
        ent->setMinimumWidth(0);
        ent->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (r.label_b)
            ent->setPlaceholderText(QString::fromUtf8(r.label_b));
        registerField(r.field_a, cb, FieldKind::Dropdown);
        registerField(r.field_b, ent, FieldKind::Entry);
        if (isVisibilityTrigger(r.field_a)) {
            connect(cb, &QComboBox::currentIndexChanged, this,
                    &YcruncherPage::onControlChanged);
        }
        outer->addWidget(ent);
        return row;
    }
    case YC_ROW_DUAL_CHECKBOX: {
        auto *box = new QWidget(parent);
        auto *hl = new QHBoxLayout(box);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(12);
        auto *ca =
            new QCheckBox(QString::fromUtf8(r.label_a ? r.label_a : ""), box);
        auto *cb =
            new QCheckBox(QString::fromUtf8(r.label_b ? r.label_b : ""), box);
        registerField(r.field_a, ca, FieldKind::Checkbox);
        registerField(r.field_b, cb, FieldKind::Checkbox);
        hl->addWidget(ca);
        hl->addWidget(cb);
        hl->addStretch(1);
        return makeFormRow(r.title, r.subtitle, box, true, parent);
    }
    case YC_ROW_FILE_PICKER: {
        auto *box = new QWidget(parent);
        auto *hl = new QHBoxLayout(box);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(8);
        auto *ent = new QLineEdit(box);
        ent->setMinimumWidth(0);
        if (r.label_a)
            ent->setPlaceholderText(QString::fromUtf8(r.label_a));
        ycACTION_DESC browseAct{r.action_id, "Browse...", YC_BTN_NORMAL};
        auto *btn = makeActionButton(browseAct, box);
        registerField(r.field_a, ent, FieldKind::Entry);
        hl->addWidget(ent, 1);
        hl->addWidget(btn);
        return makeFormRow(r.title, r.subtitle, box, true, parent);
    }
    case YC_ROW_INLINE_ACTION: {
        ycACTION_DESC inlineAct{r.action_id, r.label_a ? r.label_a : "",
                                YC_BTN_ACTION};
        auto *btn = makeActionButton(inlineAct, parent);
        return makeFormRow(r.title, r.subtitle, btn, false, parent);
    }
    case YC_ROW_SWAP_LIST: {
        auto *box = new QWidget(parent);
        auto *vl = new QVBoxLayout(box);
        vl->setContentsMargins(0, 6, 0, 4);
        vl->setSpacing(8);

        auto *sub = new QLabel(QString::fromUtf8(r.title), box);
        sub->setProperty("subsectionTitle", true);
        vl->addWidget(sub);

        m_swapList = new QListWidget(box);
        m_swapList->setProperty("cardList", true);
        m_swapList->setMinimumHeight(100);
        m_swapList->setMaximumHeight(120);
        vl->addWidget(m_swapList);

        auto *bar = new QFrame(box);
        bar->setObjectName(QStringLiteral("actionBar"));
        auto *bl = new QHBoxLayout(bar);
        bl->setContentsMargins(0, 2, 0, 0);
        bl->setSpacing(8);
        const ycACTION_DESC addAct{YC_ACT_SWAP_ADD, "Add Directory",
                                   YC_BTN_NORMAL};
        const ycACTION_DESC rmAct{YC_ACT_SWAP_REMOVE, "Remove Directory",
                                  YC_BTN_NORMAL};
        bl->addWidget(makeActionButton(addAct, bar));
        bl->addWidget(makeActionButton(rmAct, bar));
        bl->addStretch(1);
        vl->addWidget(bar);

        m_swapGroup = box;
        return box;
    }
    case YC_ROW_STRESS_SUITE: {
        auto *box = new QWidget(parent);
        auto *vl = new QVBoxLayout(box);
        vl->setContentsMargins(0, 6, 0, 4);
        vl->setSpacing(8);

        auto *sub = new QLabel(QString::fromUtf8(r.title), box);
        sub->setProperty("subsectionTitle", true);
        vl->addWidget(sub);

        auto *bar = new QFrame(box);
        bar->setObjectName(QStringLiteral("actionBar"));
        auto *bl = new QGridLayout(bar);
        bl->setContentsMargins(0, 2, 0, 4);
        bl->setHorizontalSpacing(8);
        bl->setVerticalSpacing(6);
        size_t presetCount = 0;
        const ycACTION_DESC *presets = yc_facade_stress_presets(&presetCount);
        for (size_t i = 0; i < presetCount; ++i) {
            bl->addWidget(makeActionButton(presets[i], bar),
                          static_cast<int>(i / 3), static_cast<int>(i % 3));
        }
        bl->setColumnStretch(0, 1);
        bl->setColumnStretch(1, 1);
        bl->setColumnStretch(2, 1);
        vl->addWidget(bar);

        auto *grid = new QGridLayout();
        grid->setContentsMargins(0, 2, 0, 2);
        grid->setHorizontalSpacing(16);
        grid->setVerticalSpacing(6);
        for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX;
             ++i) {
            m_stressChecks[i] =
                new QCheckBox(QString::fromUtf8(yc_stress_test_label(i)), box);
            grid->addWidget(m_stressChecks[i], static_cast<int>(i / 2),
                            static_cast<int>(i % 2));
        }
        vl->addLayout(grid);
        return box;
    }
    default:
        return nullptr;
    }
}

QGroupBox *YcruncherPage::buildCard(const ycCARD_DESC &cd, QWidget *parent)
{
    auto *card =
        new QGroupBox(escapeMnemonic(QString::fromUtf8(cd.title)), parent);
    card->setMinimumWidth(0);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    if (cd.style == YC_CARD_STYLE_CURRENT)
        card->setProperty("cardMode", QStringLiteral("current"));
    auto *lay = new QVBoxLayout(card);
    lay->setSpacing(6);

    if (cd.id == YC_CARD_TELEMETRY) {
        m_telemetryLayout = lay;
        m_statusBadge = new QLabel(QStringLiteral("IDLE"), card);
        m_statusBadge->setProperty("statusBadge", true);
        m_statusBadge->setProperty("statusKind", QStringLiteral("idle"));
        m_statusBadge->setWordWrap(true);

        m_progressBar = new QProgressBar(card);
        m_progressBar->setRange(0, 1000);
        m_progressBar->setValue(0);
        m_progressBar->setFormat(QStringLiteral("Idle"));

        m_progressMeta = new QLabel(card);
        m_progressMeta->setProperty("muted", true);
        m_progressMeta->setWordWrap(true);

        auto *tilesWrap = new QWidget(card);
        tilesWrap->setObjectName(QStringLiteral("ycMetricTiles"));
        auto *tilesGrid = new QGridLayout(tilesWrap);
        tilesGrid->setContentsMargins(0, 4, 0, 2);
        tilesGrid->setHorizontalSpacing(8);
        tilesGrid->setVerticalSpacing(8);
        static const char *const kTileTitles[4] = {
            "COMPUTE", "WALL", "EFFICIENCY", "PEAK RAM"};
        for (int i = 0; i < 4; ++i) {
            auto *tile = new QFrame(tilesWrap);
            tile->setProperty("metricTile", true);
            tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            auto *tl = new QVBoxLayout(tile);
            tl->setContentsMargins(10, 8, 10, 8);
            tl->setSpacing(2);
            auto *lbl = new QLabel(QString::fromLatin1(kTileTitles[i]), tile);
            lbl->setProperty("metricLabel", true);
            auto *val = new QLabel(QStringLiteral("--"), tile);
            val->setProperty("metricValue", true);
            val->setTextInteractionFlags(Qt::TextSelectableByMouse);
            auto *det = new QLabel(tile);
            det->setProperty("metricDetail", true);
            det->setTextInteractionFlags(Qt::TextSelectableByMouse);
            det->setVisible(false);
            tl->addWidget(lbl);
            tl->addWidget(val);
            tl->addWidget(det);
            tilesGrid->addWidget(tile, i / 2, i % 2);
            m_metricTiles[static_cast<size_t>(i)] = {tile, lbl, val, det};
        }
        tilesGrid->setColumnStretch(0, 1);
        tilesGrid->setColumnStretch(1, 1);

        m_summaryMeta = new QLabel(card);
        m_summaryMeta->setProperty("muted", true);
        m_summaryMeta->setWordWrap(true);
        m_summaryMeta->setTextInteractionFlags(Qt::TextSelectableByMouse);

        m_logToggle = new QToolButton(card);
        m_logToggle->setObjectName(QStringLiteral("ycRawLogToggle"));
        m_logToggle->setProperty("disclosureButton", true);
        m_logToggle->setCheckable(true);
        m_logToggle->setChecked(false);
        m_logToggle->setArrowType(Qt::RightArrow);
        m_logToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_logToggle->setText(QStringLiteral("Raw Output Log"));
        m_logToggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        m_logView = new QPlainTextEdit(card);
        m_logView->setObjectName(QStringLiteral("ycRawLogView"));
        m_logView->setReadOnly(true);
        m_logView->setProperty("monospace", true);
        m_logView->setMinimumHeight(200);
        m_logView->setVisible(false);

        m_telemetryTailSpacer = new QWidget(card);
        m_telemetryTailSpacer->setSizePolicy(QSizePolicy::Ignored,
                                             QSizePolicy::Expanding);

        connect(m_logToggle, &QToolButton::toggled, this, [this](bool open) {
            m_logToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            m_logView->setVisible(open);
            m_telemetryTailSpacer->setVisible(!open);
            if (m_telemetryLayout) {
                m_telemetryLayout->setStretchFactor(m_logView, open ? 1 : 0);
                m_telemetryLayout->setStretchFactor(m_telemetryTailSpacer,
                                                    open ? 0 : 1);
            }
        });

        lay->addWidget(m_statusBadge);
        lay->addWidget(m_progressBar);
        lay->addWidget(m_progressMeta);
        lay->addWidget(tilesWrap);
        lay->addWidget(m_summaryMeta);
        lay->addWidget(m_logToggle);
        lay->addWidget(m_logView, 0);
        lay->addWidget(m_telemetryTailSpacer, 1);
        return card;
    }

    if (cd.id == YC_CARD_ENGINE) {
        lay->setContentsMargins(16, 10, 16, 12);
        lay->setSpacing(6);
        card->setProperty("footerCard", true);
        m_binaryBadge = new QLabel(card);
        m_binaryBadge->setProperty("summaryValue", true);
        m_binaryBadge->setWordWrap(true);
        m_binaryBadge->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lay->addWidget(m_binaryBadge);

        m_disclaimerLabel =
            new QLabel(QString::fromUtf8(yc_license_disclaimer()), card);
        m_disclaimerLabel->setObjectName(QStringLiteral("ycDisclaimerLabel"));
        m_disclaimerLabel->setProperty("rowSubtitle", true);
        m_disclaimerLabel->setWordWrap(true);
        m_disclaimerLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lay->addWidget(m_disclaimerLabel);
        return card;
    }

    for (size_t i = 0; i < cd.row_count; ++i) {
        if (QWidget *row = buildRowWidget(cd.rows[i], card))
            lay->addWidget(row);
    }
    lay->addStretch(1);

    if (cd.action_count > 0) {
        auto *bar = new QFrame(card);
        bar->setObjectName(QStringLiteral("actionBar"));
        bar->setProperty("hasDivider", true);
        auto *gl = new QGridLayout(bar);
        gl->setContentsMargins(0, 10, 0, 0);
        gl->setHorizontalSpacing(8);
        gl->setVerticalSpacing(8);
        for (size_t i = 0; i < cd.action_count; ++i) {
            gl->addWidget(makeActionButton(cd.actions[i], bar),
                          static_cast<int>(i / 3), static_cast<int>(i % 3), 1,
                          1);
        }
        for (int c = 0; c < 3; ++c)
            gl->setColumnStretch(c, 1);
        if (cd.action_count < 3) {
            for (int c = static_cast<int>(cd.action_count); c < 3; ++c) {
                gl->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding,
                                            QSizePolicy::Minimum),
                            0, c);
            }
        }
        lay->addWidget(bar);
    }

    return card;
}

void YcruncherPage::buildUi()
{
    setObjectName(QStringLiteral("pageRoot"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 20);
    outer->setSpacing(14);

    auto *title = new QLabel(QStringLiteral("Y-CRUNCHER"), this);
    title->setProperty("pageTitle", true);
    outer->addWidget(title);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_content = new QWidget(scroll);
    m_content->setObjectName(QStringLiteral("cardPresenter"));
    m_gridLayout = new QGridLayout(m_content);
    m_gridLayout->setContentsMargins(0, 0, 4, 8);
    m_gridLayout->setHorizontalSpacing(12);
    m_gridLayout->setVerticalSpacing(12);

    size_t cardCount = 0;
    const ycCARD_DESC *cards = yc_facade_layout_cards(&cardCount);
    for (size_t i = 0; i < cardCount; ++i) {
        QGroupBox *card = buildCard(cards[i], m_content);
        m_cards[cards[i].id] = card;
        if (!card)
            continue;
        if (cards[i].id == YC_CARD_ENGINE) {
            m_engineFooter = card;
            continue;
        }
        const QString id =
            (cards[i].card_id && cards[i].card_id[0])
                ? QString::fromUtf8(cards[i].card_id)
                : QStringLiteral("yc-card-%1").arg(i);
        card->setAcceptDrops(true);
        card->installEventFilter(this);
        m_layoutCards.push_back({card, id, cards[i].mode_filter, -1});
    }

    applySavedCardOrder();
    relayoutCards(true);

    scroll->setWidget(m_content);
    outer->addWidget(scroll, 1);
}

void YcruncherPage::applySavedCardOrder()
{
    if (m_layoutCards.isEmpty())
        return;
    const QString saved = loadCardOrder(QStringLiteral("ycruncher"));
    if (saved.isEmpty())
        return;
    if (saved.contains(QLatin1Char('|'))) {
        const QStringList colSpecs = saved.split(QLatin1Char('|'));
        qsizetype insertAt = 0;
        for (int c = 0; c < colSpecs.size() && c < 4; ++c) {
            const QStringList ids =
                colSpecs.at(c).split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &id : ids) {
                for (qsizetype i = insertAt; i < m_layoutCards.size(); ++i) {
                    if (m_layoutCards.at(i).cardId == id) {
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
            if (entry.column >= 0)
                counts[std::min(entry.column, cols - 1)]++;
        }
        for (LayoutEntry &entry : m_layoutCards) {
            if (entry.column < 0) {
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
            for (qsizetype i = insertAt; i < m_layoutCards.size(); ++i) {
                if (m_layoutCards.at(i).cardId == id) {
                    if (i != insertAt)
                        m_layoutCards.move(i, insertAt);
                    ++insertAt;
                    break;
                }
            }
        }
    }
}

void YcruncherPage::materializeColumns(int effCols)
{
    const int cols = std::clamp(effCols, 1, 4);
    int visIdx = 0;
    int activeModeCol = cols > 1 ? 1 : 0;
    for (LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget)
            continue;
        if (m_hasCustomLayout && entry.column >= 0) {
            entry.column = std::clamp(entry.column, 0, cols - 1);
            if (entry.modeFilter >= 0 && !entry.widget->isHidden())
                activeModeCol = entry.column;
        } else if (!entry.widget->isHidden()) {
            entry.column = visIdx % cols;
            if (entry.modeFilter >= 0)
                activeModeCol = entry.column;
            ++visIdx;
        }
    }
    for (LayoutEntry &entry : m_layoutCards) {
        if (entry.widget && entry.column < 0)
            entry.column = (entry.modeFilter >= 0) ? activeModeCol : 0;
    }
    m_hasCustomLayout = true;
}

void YcruncherPage::attachWindowWatcher()
{
    QWidget *win = window();
    if (win == this)
        win = nullptr;
    if (m_watchedWindow == win)
        return;
    if (m_watchedWindow)
        m_watchedWindow->removeEventFilter(this);
    m_watchedWindow = win;
    if (m_watchedWindow)
        m_watchedWindow->installEventFilter(this);
}

void YcruncherPage::syncWindowMaximizedState(bool forceRelayout)
{
    attachWindowWatcher();
    const bool maximized =
        m_watchedWindow &&
        (m_watchedWindow->isMaximized() || m_watchedWindow->isFullScreen());
    if (maximized != m_windowMaximized || forceRelayout) {
        m_windowMaximized = maximized;
        relayoutCards(true);
    }
}

void YcruncherPage::setDropZonesDragActive(bool active)
{
    m_dragActive = active;
    for (QFrame *zone : m_dropZones) {
        if (!zone)
            continue;
        if (m_windowMaximized)
            zone->setFixedHeight(active ? 32 : 0);
        zone->setProperty("dragActive", active);
        if (!active)
            zone->setProperty("dropTarget", false);
        zone->style()->unpolish(zone);
        zone->style()->polish(zone);
    }
}

void YcruncherPage::persistCardOrder() const
{
    const int effCols = std::clamp(m_gridColumns, 1, 4);
    QVector<QStringList> buckets(effCols);
    int visIdx = 0;
    bool anyId = false;
    for (const LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget || entry.cardId.isEmpty())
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
    (void)saveCardOrder(QStringLiteral("ycruncher"),
                        parts.join(QLatin1Char('|')));
}

void YcruncherPage::relayoutCards(bool force)
{
    if (!m_content || !m_gridLayout)
        return;

    const ThemePreferences prefs = loadThemePreferences();
    m_repositionEnabled = prefs.cardReposition;
    const int configured = std::clamp(prefs.cardColumns, 1, 4);
    const int targetCols = (width() > 0 && width() < 608) ? 1 : configured;
    for (const LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget)
            continue;
        entry.widget->setAcceptDrops(m_repositionEnabled);
        entry.widget->unsetCursor();
    }
    if (!force && targetCols == m_gridColumns)
        return;
    m_gridColumns = targetCols;

    /* Preserve all cards (including hidden mode-filtered cards) before
       deleting temporary column host widgets. */
    for (const LayoutEntry &entry : m_layoutCards) {
        if (entry.widget && entry.widget->parentWidget() != m_content) {
            const bool wasHidden = entry.widget->isHidden();
            entry.widget->setParent(m_content);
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
    clearLayout(m_gridLayout, clearLayout);

    const int effCols = std::clamp(targetCols, 1, 4);
    const int spacing = effCols >= 3 ? 10 : 12;
    m_gridLayout->setHorizontalSpacing(spacing);
    m_gridLayout->setVerticalSpacing(spacing);

    for (int c = 0; c < 4; ++c)
        m_gridLayout->setColumnStretch(c, c < effCols ? 1 : 0);

    QVector<QVBoxLayout *> cols;
    cols.reserve(effCols);
    for (int c = 0; c < effCols; ++c) {
        auto *colHost = new QWidget(m_content);
        colHost->setProperty("colHost", true);
        colHost->setSizePolicy(
            QSizePolicy::Ignored,
            m_windowMaximized ? QSizePolicy::Expanding : QSizePolicy::Preferred);
        auto *colBox = new QVBoxLayout(colHost);
        colBox->setContentsMargins(0, 0, 0, 0);
        colBox->setSpacing(spacing);
        m_gridLayout->addWidget(colHost, 0, c, 1, 1);
        colHost->show();
        cols.push_back(colBox);
    }

    QVector<QVector<QWidget *>> colWidgets(effCols);
    int visIdx = 0;
    for (const LayoutEntry &entry : m_layoutCards) {
        if (!entry.widget || entry.widget->isHidden())
            continue;
        int col = 0;
        if (m_hasCustomLayout && entry.column >= 0) {
            col = std::clamp(entry.column, 0, effCols - 1);
        } else {
            col = visIdx % effCols;
            ++visIdx;
        }
        colWidgets[col].push_back(entry.widget);
    }

    QWidget *telemetryCard = m_cards[YC_CARD_TELEMETRY];
    for (int c = 0; c < effCols; ++c) {
        const auto &cardsInCol = colWidgets.at(c);
        QWidget *expandTarget = nullptr;
        if (m_windowMaximized && !cardsInCol.isEmpty()) {
            if (telemetryCard && cardsInCol.contains(telemetryCard))
                expandTarget = telemetryCard;
            else
                expandTarget = cardsInCol.last();
        }
        for (QWidget *w : cardsInCol) {
            if (w == expandTarget) {
                w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
                cols.at(c)->addWidget(w, 1);
            } else {
                w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
                cols.at(c)->addWidget(w, 0, Qt::AlignTop);
            }
            w->show();
        }
    }

    for (int c = 0; c < effCols; ++c) {
        auto *zone = new QFrame(m_content);
        zone->setObjectName(QStringLiteral("cardDropZone"));
        zone->setProperty("dropColumn", c);
        zone->setAcceptDrops(m_repositionEnabled);
        if (m_windowMaximized) {
            zone->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            zone->setFixedHeight(m_dragActive ? 32 : 0);
        } else {
            zone->setMinimumHeight(0);
            zone->setMaximumHeight(QWIDGETSIZE_MAX);
            zone->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        }
        zone->installEventFilter(this);
        m_dropZones.push_back(zone);
        cols.at(c)->addWidget(zone, m_windowMaximized ? 0 : 1);
        zone->show();
    }
    m_gridLayout->setRowStretch(0, 1);
    if (m_engineFooter) {
        m_gridLayout->addWidget(m_engineFooter, 1, 0, 1, effCols, Qt::AlignTop);
        m_gridLayout->setRowStretch(1, 0);
        m_engineFooter->show();
    }
}

void YcruncherPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    syncWindowMaximizedState(false);
    relayoutCards(false);
}

void YcruncherPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    syncWindowMaximizedState(false);
}

void YcruncherPage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event && (event->type() == QEvent::ParentChange ||
                  event->type() == QEvent::WindowStateChange)) {
        syncWindowMaximizedState(false);
    }
}

bool YcruncherPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_watchedWindow && event &&
        event->type() == QEvent::WindowStateChange) {
        syncWindowMaximizedState(false);
        return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && m_dragSource) {
            m_dragSource->unsetCursor();
            m_dragSource = nullptr;
        }
    }

    if (m_repositionEnabled) {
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
                    m_layoutCards.move(srcIdx, m_layoutCards.size() - 1);
                    relayoutCards(true);
                    persistCardOrder();
                    de->acceptProposedAction();
                    return true;
                }
            }
            return QWidget::eventFilter(watched, event);
        }

        auto *card = qobject_cast<QWidget *>(watched);
        qsizetype cardIndex = -1;
        for (qsizetype i = 0; card && i < m_layoutCards.size(); ++i) {
            if (m_layoutCards.at(i).widget == card) {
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
    return QWidget::eventFilter(watched, event);
}

void YcruncherPage::dispatchAction(ycACTION_ID action)
{
    char dir[YC_PATH_MAX] = {0};
    switch (action) {
    case YC_ACT_START:
        pushUiConfig();
        (void)yc_facade_start_run(&m_facade);
        break;
    case YC_ACT_ABORT:
        yc_facade_abort(&m_facade);
        break;
    case YC_ACT_EXPORT_CFG: {
        pushUiConfig();
        (void)yc_facade_log_dir(&m_facade, dir, sizeof(dir));
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("Export y-cruncher .cfg Profile"),
            QString::fromUtf8(dir));
        if (!path.isEmpty())
            (void)yc_facade_export_cfg(&m_facade, path.toUtf8().constData());
        break;
    }
    case YC_ACT_LOAD_CFG: {
        (void)yc_facade_log_dir(&m_facade, dir, sizeof(dir));
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("Load y-cruncher .cfg Profile"),
            QString::fromUtf8(dir));
        if (!path.isEmpty())
            (void)yc_facade_load_cfg(&m_facade, path.toUtf8().constData());
        break;
    }
    case YC_ACT_OPEN_LOGS:
        if (yc_facade_log_dir(&m_facade, dir, sizeof(dir)))
            QDesktopServices::openUrl(
                QUrl::fromLocalFile(QString::fromUtf8(dir)));
        break;
    case YC_ACT_SWAP_ADD: {
        const QString p = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Add RAID-0 Swap Directory"));
        if (!p.isEmpty())
            (void)yc_facade_swap_add(&m_facade, p.toUtf8().constData());
        break;
    }
    case YC_ACT_SWAP_REMOVE:
        if (m_swapList)
            (void)yc_facade_swap_remove(&m_facade, m_swapList->currentRow());
        break;
    case YC_ACT_PRESET_ALL:
        yc_facade_apply_preset(&m_facade, YC_PRESET_ALL);
        break;
    case YC_ACT_PRESET_NONE:
        yc_facade_apply_preset(&m_facade, YC_PRESET_NONE);
        break;
    case YC_ACT_PRESET_IMC:
        yc_facade_apply_preset(&m_facade, YC_PRESET_IMC);
        break;
    case YC_ACT_PRESET_VDROOP:
        yc_facade_apply_preset(&m_facade, YC_PRESET_VDROOP);
        break;
    case YC_ACT_VERIFY_BROWSE: {
        const QString p = QFileDialog::getOpenFileName(
            this, QStringLiteral("Select Validation / Digit File"));
        if (!p.isEmpty()) {
            if (auto *ent =
                    qobject_cast<QLineEdit *>(m_fields[YC_FIELD_VERIFY_PATH]))
                ent->setText(p);
        }
        break;
    }
    case YC_ACT_QUERY_HW:
        pushUiConfig();
        (void)yc_facade_query_hw(&m_facade);
        break;
    case YC_ACT_IO_BROWSE: {
        const QString p = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Select Swap Disk I/O Directory"));
        if (!p.isEmpty()) {
            if (auto *ent = qobject_cast<QLineEdit *>(m_fields[YC_FIELD_IO_DIR]))
                ent->setText(p);
        }
        break;
    }
    case YC_ACT_RUN_IOBENCH:
        pushUiConfig();
        (void)yc_facade_run_iobench(&m_facade);
        break;
    default:
        break;
    }
}

void YcruncherPage::applyVisibility(const ycVISIBILITY_VIEW &v)
{
    bool visibilityChanged = false;
    size_t cardCount = 0;
    const ycCARD_DESC *cards = yc_facade_layout_cards(&cardCount);
    for (size_t i = 0; i < cardCount; ++i) {
        if (cards[i].mode_filter >= 0 && m_cards[cards[i].id]) {
            const bool shouldShow =
                cards[i].mode_filter == static_cast<int>(v.active_mode);
            if (m_cards[cards[i].id]->isHidden() == shouldShow) {
                m_cards[cards[i].id]->setVisible(shouldShow);
                visibilityChanged = true;
            }
        }
    }
    if (auto *sp = qobject_cast<QSpinBox *>(m_fields[YC_FIELD_MEM_LIMIT])) {
        QSignalBlocker blocker(sp);
        if (!v.mem_limit_enabled) {
            if (!m_memAutoActive)
                m_manualMemLimit = static_cast<uint64_t>(std::max(1, sp->value()));
            m_memAutoActive = true;
            sp->setSuffix(QStringLiteral(" GiB"));
            sp->setValue(static_cast<int>(v.auto_mem_gib));
            sp->setReadOnly(true);
            sp->setEnabled(false);
        } else {
            sp->setEnabled(true);
            sp->setReadOnly(false);
            sp->setSuffix(QString());
            if (m_memAutoActive) {
                sp->setValue(
                    static_cast<int>(m_manualMemLimit > 0 ? m_manualMemLimit : 4));
                m_memAutoActive = false;
            }
        }
    }
    if (m_fields[YC_FIELD_THREADS_COUNT])
        m_fields[YC_FIELD_THREADS_COUNT]->setEnabled(v.thread_spin_enabled);
    if (m_fields[YC_FIELD_AFFINITY_MASK])
        m_fields[YC_FIELD_AFFINITY_MASK]->setEnabled(v.affinity_mask_enabled);
    if (m_sqrtRow)
        m_sqrtRow->setVisible(v.sqrt_radicand_visible);
    if (m_swapGroup)
        m_swapGroup->setVisible(v.swap_paths_visible);
    if (visibilityChanged)
        relayoutCards(true);
}

void YcruncherPage::renderBinary(const ycBINARY_VIEW &view)
{
    if (m_binaryBadge)
        m_binaryBadge->setText(QString::fromUtf8(view.badge_text));
}

void YcruncherPage::renderTelemetry(const ycTELEMETRY_VIEW &v)
{
    if (m_actions[YC_ACT_START])
        m_actions[YC_ACT_START]->setEnabled(!v.running);
    if (m_actions[YC_ACT_ABORT])
        m_actions[YC_ACT_ABORT]->setEnabled(v.running);

    if (m_statusBadge) {
        m_statusBadge->setText(QString::fromUtf8(v.status_badge));
        QString kind = QStringLiteral("idle");
        if (v.status == YC_STATUS_PASS)
            kind = QStringLiteral("pass");
        else if (v.status == YC_STATUS_FAIL)
            kind = QStringLiteral("fail");
        else if (v.status == YC_STATUS_RUNNING)
            kind = QStringLiteral("running");
        if (m_statusBadge->property("statusKind").toString() != kind) {
            m_statusBadge->setProperty("statusKind", kind);
            m_statusBadge->style()->unpolish(m_statusBadge);
            m_statusBadge->style()->polish(m_statusBadge);
            m_statusBadge->update();
        }
    }

    if (m_progressBar) {
        const double clamped = std::clamp(v.progress_fraction, 0.0, 1.0);
        m_progressBar->setValue(static_cast<int>(clamped * 1000.0 + 0.5));
        m_progressBar->setFormat(QString::fromUtf8(v.progress_text));
    }

    if (m_progressMeta)
        m_progressMeta->setText(QString::fromUtf8(v.meta_text));

    for (size_t i = 0; i < m_metricTiles.size(); ++i) {
        const auto &tile = m_metricTiles[i];
        if (tile.label && v.tile_labels[i][0])
            tile.label->setText(QString::fromUtf8(v.tile_labels[i]));
        QString primary;
        QString detail;
        splitMetricDisplay(v.tile_values[i], primary, detail);
        if (tile.value)
            tile.value->setText(primary);
        if (tile.detail) {
            tile.detail->setText(detail);
            tile.detail->setVisible(!detail.isEmpty());
        }
    }

    if (m_summaryMeta) {
        const QString checksum = QString::fromUtf8(v.result_values[5]).trimmed();
        const QString hw = QString::fromUtf8(v.hw_inline_summary).trimmed();
        QStringList lines;
        if (!checksum.isEmpty() && checksum != QStringLiteral("--"))
            lines.push_back(QStringLiteral("Validation: %1").arg(checksum));
        if (!hw.isEmpty())
            lines.push_back(hw);
        m_summaryMeta->setText(lines.join(QLatin1Char('\n')));
        m_summaryMeta->setVisible(!lines.isEmpty());
    }
}

void YcruncherPage::renderLog(const char *text, size_t len, bool clearFirst)
{
    if (!m_logView)
        return;
    if (clearFirst)
        m_logView->clear();
    if (text && len > 0) {
        m_logView->moveCursor(QTextCursor::End);
        m_logView->insertPlainText(
            QString::fromUtf8(text, static_cast<qsizetype>(len)));
        if (auto *sb = m_logView->verticalScrollBar())
            sb->setValue(sb->maximum());
    }
}

void YcruncherPage::renderConfig(const ycCONFIG &c, const ycVISIBILITY_VIEW &v)
{
    m_syncing = true;
    for (int f = YC_FIELD_NONE + 1; f < YC_FIELD_COUNT; ++f) {
        QWidget *w = m_fields[f];
        if (!w)
            continue;
        switch (m_fieldKinds[f]) {
        case FieldKind::Dropdown:
            if (auto *cb = qobject_cast<QComboBox *>(w)) {
                cb->setCurrentIndex(
                    yc_facade_get_field_int(&c, static_cast<ycFIELD_ID>(f)));
            }
            break;
        case FieldKind::Checkbox:
            if (auto *chk = qobject_cast<QCheckBox *>(w)) {
                chk->setChecked(
                    yc_facade_get_field_bool(&c, static_cast<ycFIELD_ID>(f)));
            }
            break;
        case FieldKind::Number:
            if (auto *sp = qobject_cast<QSpinBox *>(w)) {
                sp->setValue(
                    yc_facade_get_field_int(&c, static_cast<ycFIELD_ID>(f)));
            }
            break;
        case FieldKind::Entry:
            if (auto *ent = qobject_cast<QLineEdit *>(w)) {
                char buf[YC_PATH_MAX] = {0};
                yc_facade_get_field_text(&c, static_cast<ycFIELD_ID>(f), buf,
                                         sizeof(buf));
                ent->setText(QString::fromUtf8(buf));
            }
            break;
        default:
            break;
        }
    }

    if (m_swapList) {
        m_swapList->clear();
        for (size_t i = 0; i < c.swap_dir_count; ++i)
            m_swapList->addItem(QString::fromUtf8(c.swap_dirs[i]));
    }

    for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX; ++i) {
        if (m_stressChecks[i])
            m_stressChecks[i]->setChecked((c.stress_tests_mask & (1u << i)) !=
                                          0);
    }

    m_manualMemLimit = c.mem_limit_value > 0 ? c.mem_limit_value : 4;
    m_memAutoActive = (c.mem_unit == YC_MEM_AUTO);
    applyVisibility(v);
    m_syncing = false;
}

void YcruncherPage::pushUiConfig()
{
    ycCONFIG c = *yc_facade_config(&m_facade);
    if (auto *unitCb = qobject_cast<QComboBox *>(m_fields[YC_FIELD_MEM_UNIT])) {
        yc_facade_set_field_int(&c, YC_FIELD_MEM_UNIT, unitCb->currentIndex());
    }
    for (int f = YC_FIELD_NONE + 1; f < YC_FIELD_COUNT; ++f) {
        if (f == YC_FIELD_MEM_UNIT)
            continue;
        if (f == YC_FIELD_MEM_LIMIT && c.mem_unit == YC_MEM_AUTO) {
            c.mem_limit_value = m_manualMemLimit > 0 ? m_manualMemLimit : 4;
            continue;
        }
        QWidget *w = m_fields[f];
        if (!w)
            continue;
        switch (m_fieldKinds[f]) {
        case FieldKind::Dropdown:
            if (auto *cb = qobject_cast<QComboBox *>(w)) {
                yc_facade_set_field_int(&c, static_cast<ycFIELD_ID>(f),
                                        cb->currentIndex());
            }
            break;
        case FieldKind::Checkbox:
            if (auto *chk = qobject_cast<QCheckBox *>(w)) {
                yc_facade_set_field_bool(&c, static_cast<ycFIELD_ID>(f),
                                         chk->isChecked());
            }
            break;
        case FieldKind::Number:
            if (auto *sp = qobject_cast<QSpinBox *>(w)) {
                yc_facade_set_field_int(&c, static_cast<ycFIELD_ID>(f),
                                        sp->value());
                if (f == YC_FIELD_MEM_LIMIT && sp->value() > 0)
                    m_manualMemLimit = static_cast<uint64_t>(sp->value());
            }
            break;
        case FieldKind::Entry:
            if (auto *ent = qobject_cast<QLineEdit *>(w)) {
                yc_facade_set_field_text(&c, static_cast<ycFIELD_ID>(f),
                                         ent->text().toUtf8().constData());
            }
            break;
        default:
            break;
        }
    }

    c.stress_tests_mask = 0;
    for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX; ++i) {
        if (m_stressChecks[i] && m_stressChecks[i]->isChecked())
            c.stress_tests_mask |= (1u << i);
    }

    yc_facade_set_config(&m_facade, &c);
}

void YcruncherPage::onControlChanged()
{
    if (m_syncing)
        return;
    pushUiConfig();
    ycVISIBILITY_VIEW vis{};
    yc_facade_compute_visibility(yc_facade_config(&m_facade), &vis);
    applyVisibility(vis);
}

void YcruncherPage::rebindWatches(int pipeFd, int auxFd)
{
    delete m_pipeNotifier;
    m_pipeNotifier = nullptr;
    delete m_auxNotifier;
    m_auxNotifier = nullptr;
    if (pipeFd >= 0) {
        m_pipeNotifier =
            new QSocketNotifier(pipeFd, QSocketNotifier::Read, this);
        connect(m_pipeNotifier, &QSocketNotifier::activated, this,
                &YcruncherPage::onSocketReadable);
    }
    if (auxFd >= 0) {
        m_auxNotifier = new QSocketNotifier(auxFd, QSocketNotifier::Read, this);
        connect(m_auxNotifier, &QSocketNotifier::activated, this,
                &YcruncherPage::onSocketReadable);
    }
}

void YcruncherPage::onSocketReadable()
{
    (void)yc_facade_handle_io(&m_facade);
}
