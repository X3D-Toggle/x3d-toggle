#pragma once

#include "ycruncher_facade.h"

#include <QPoint>
#include <QPointer>
#include <QVector>
#include <QWidget>
#include <array>

class QCheckBox;
class QComboBox;
class QFrame;
class QGridLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSocketNotifier;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

class YcruncherPage final : public QWidget {
    Q_OBJECT

public:
    explicit YcruncherPage(QWidget *parent = nullptr);
    ~YcruncherPage() override;

    bool isAvailable();
    void reloadState();
    void refreshLayout();
    void syncTopologyMasks(const QString &cacheMask, const QString &freqMask);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private slots:
    void onSocketReadable();
    void onControlChanged();

private:
    enum class FieldKind {
        None,
        Dropdown,
        Checkbox,
        Number,
        Entry
    };

    struct LayoutEntry {
        QWidget *widget{nullptr};
        QString cardId;
        int modeFilter{-1};
        int column{-1};
    };

    void buildUi();
    void attachWindowWatcher();
    void syncWindowMaximizedState(bool forceRelayout = false);
    void applySavedCardOrder();
    void materializeColumns(int effCols);
    void persistCardOrder() const;
    void setDropZonesDragActive(bool active);
    void relayoutCards(bool force);
    QComboBox *makeCombo(ycOPT_GROUP group, QWidget *parent);
    QPushButton *makeActionButton(const ycACTION_DESC &act, QWidget *parent);
    QWidget *makeFormRow(const char *title, const char *subtitle,
                         QWidget *control, bool stacked, QWidget *parent);
    QWidget *buildRowWidget(const ycROW_DESC &row, QWidget *parent);
    QGroupBox *buildCard(const ycCARD_DESC &card, QWidget *parent);
    void registerField(ycFIELD_ID id, QWidget *widget, FieldKind kind);
    void dispatchAction(ycACTION_ID action);
    void pushUiConfig();
    void applyVisibility(const ycVISIBILITY_VIEW &vis);
    void renderBinary(const ycBINARY_VIEW &view);
    void renderTelemetry(const ycTELEMETRY_VIEW &view);
    void renderLog(const char *text, size_t len, bool clearFirst);
    void renderConfig(const ycCONFIG &cfg, const ycVISIBILITY_VIEW &vis);
    void rebindWatches(int pipeFd, int auxFd);

    static void cbBinary(const ycBINARY_VIEW *v, void *ctx);
    static void cbTelemetry(const ycTELEMETRY_VIEW *v, void *ctx);
    static void cbLog(const char *text, size_t len, bool clearFirst, void *ctx);
    static void cbConfig(const ycCONFIG *cfg, const ycVISIBILITY_VIEW *v,
                         void *ctx);
    static void cbWatches(int pipeFd, int auxFd, void *ctx);

    ycFACADE m_facade{};
    QSocketNotifier *m_pipeNotifier{nullptr};
    QSocketNotifier *m_auxNotifier{nullptr};
    bool m_syncing{false};

    QWidget *m_content{nullptr};
    QGridLayout *m_gridLayout{nullptr};
    QVector<LayoutEntry> m_layoutCards;
    QVector<QFrame *> m_dropZones;
    QWidget *m_dragSource{nullptr};
    QPoint m_dragStartPos;
    QPointer<QWidget> m_watchedWindow;
    int m_gridColumns{0};
    bool m_repositionEnabled{true};
    bool m_hasCustomLayout{false};
    bool m_windowMaximized{false};
    bool m_dragActive{false};

    std::array<QGroupBox *, YC_CARD_COUNT> m_cards{};
    QGroupBox *m_engineFooter{nullptr};
    std::array<QWidget *, YC_FIELD_COUNT> m_fields{};
    std::array<FieldKind, YC_FIELD_COUNT> m_fieldKinds{};
    std::array<QPushButton *, YC_ACT_COUNT> m_actions{};

    QWidget *m_sqrtRow{nullptr};
    QWidget *m_swapGroup{nullptr};
    QListWidget *m_swapList{nullptr};
    std::array<QCheckBox *, YC_STRESS_MAX> m_stressChecks{};

    struct MetricTile {
        QFrame *frame{nullptr};
        QLabel *label{nullptr};
        QLabel *value{nullptr};
        QLabel *detail{nullptr};
    };

    uint64_t m_manualMemLimit{4};
    bool m_memAutoActive{true};
    QLabel *m_statusBadge{nullptr};
    QProgressBar *m_progressBar{nullptr};
    QLabel *m_progressMeta{nullptr};
    std::array<MetricTile, 4> m_metricTiles{};
    QLabel *m_summaryMeta{nullptr};
    QToolButton *m_logToggle{nullptr};
    QPlainTextEdit *m_logView{nullptr};
    QWidget *m_telemetryTailSpacer{nullptr};
    QVBoxLayout *m_telemetryLayout{nullptr};
    QLabel *m_binaryBadge{nullptr};
    QLabel *m_disclaimerLabel{nullptr};
};
