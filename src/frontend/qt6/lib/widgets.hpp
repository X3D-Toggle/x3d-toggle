#pragma once

#include "controller.hpp"
#include "gpu_telemetry.h"
#include "theme.hpp"

#include <QFrame>
#include <QHash>
#include <QPair>
#include <QPoint>
#include <QPushButton>
#include <QWidget>

class QComboBox;
class QEnterEvent;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPaintEvent;
class QResizeEvent;
class QVariantAnimation;

class SweepButton final : public QPushButton {
    Q_OBJECT

public:
    explicit SweepButton(QWidget *parent = nullptr);
    explicit SweepButton(const QString &text, QWidget *parent = nullptr);

    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void initSweep();
    QString displayText() const;
    int minOuterHeight() const;
    QColor resolveTextColor() const;

    QVariantAnimation *m_anim{nullptr};
    qreal m_sweep{-0.35};
    bool m_sweeping{false};
};

enum class PageScope {
    All,
    ExtrasGeneral,
    DesktopOptions,
    KernelOnly,
    NetworkOnly,
    GamesOnly
};

class CardPresenter final : public QFrame {
    Q_OBJECT

public:
    explicit CardPresenter(Controller *controller, cardPAGE page,
                           PageScope scope = PageScope::All,
                           QWidget *parent = nullptr);

    bool hasDirty() const noexcept;
    int dirtyCount() const;
    bool apply();
    void cancel();
    void defaultValues();
    bool setItemValue(const QString &cardId, const QString &itemId,
                      const QString &value);
    int cardWidgetCount() const;
    int itemWidgetCount() const;
    bool rendersKind(cardITEM_KIND kind) const;
    cardPAGE page() const noexcept;
    const gpuDEVICE *selectedGpu() const noexcept;
    void refreshLayout();

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void dirtyChanged(int count);
    void actionRequested(const QString &cardId, const QString &itemId);
    void interfacePreferencesApplied(int refreshIntervalMs);
    void ycruncherStateChanged();

private slots:
    void updateSnapshot(int page, int error, const ModelViewState &model,
                        const QVector<CardViewState> &cards);
    void updateMutations(const QVector<MutationResult> &results);
    void updateBusy(bool busy);

private:
    struct ItemState;
    struct CardState;

    void buildCards();
    bool buildDashboard();
    void buildGpuPage();
    void buildThreadPage();
    void buildDeveloperPage();
    void buildProfilePage();
    void renderIrqBanner(const QString &payload);
    void renderProcessRules(const QString &payload);
    void renderGamesList(const QString &payload);
    void showGamesListDialog();
    QGroupBox *buildDashboardCard(
        const QString &title,
        const QVector<QPair<QString, QString>> &rows);
    void updateDashboardSnapshot(const ModelViewState &model);
    void updateGpuTelemetry();
    bool selectedByScope(const cardSPEC *card) const;
    CardState *buildCard(const cardSPEC *card,
                         const QString &titleOverride = {},
                         const QStringList &includeItems = {},
                         const QStringList &excludeItems = {});
    QWidget *buildItem(CardState *state, const cardITEM *item,
                       qsizetype index);
    void appendLayoutCard(QWidget *widget, const QString &cardId,
                          bool fullWidth);
    void applySavedCardOrder();
    void materializeColumns(int effCols);
    void setDropZonesDragActive(bool active);
    void persistCardOrder() const;
    void relayoutCards(bool force = false);
    QString controlValue(const ItemState *state) const;
    void setControlValue(ItemState *state, const QString &value);
    void setItemDirty(ItemState *state, bool dirty);
    void changed(ItemState *state);
    void submitImmediate(ItemState *state);
    QVector<MutationRequest> pendingRequests() const;
    MutationRequest requestFor(const ItemState *state) const;
    bool confirmRequest(const ItemState *state) const;
    void setInteractionsEnabled(bool enabled);
    bool applyLocalThemePreferences();

    struct LayoutEntry {
        QWidget *widget{nullptr};
        QString cardId;
        bool fullWidth{false};
        int column{-1};
    };

    Controller *m_controller;
    cardPAGE m_page;
    PageScope m_scope;
    QVector<CardState *> m_cards;
    QVector<LayoutEntry> m_layoutCards;
    QVector<QFrame *> m_dropZones;
    QWidget *m_dragSource{nullptr};
    QPoint m_dragStartPos;
    bool m_repositionEnabled{true};
    bool m_hasCustomLayout{false};
    QVector<QGroupBox *> m_dashboardCards;
    QGroupBox *m_hardwareCard{nullptr};
    QGroupBox *m_powerCard{nullptr};
    QGroupBox *m_cpuDashCard{nullptr};
    QGroupBox *m_gpuDashCard{nullptr};
    QComboBox *m_gpuSelector{nullptr};
    QLabel *m_gpuMetaLabel{nullptr};
    QPushButton *m_gpuLactButton{nullptr};
    QPushButton *m_gpuCoreCtrlButton{nullptr};
    QLabel *m_gpuNoToolsLabel{nullptr};
    QVector<QLabel *> m_irqCells;
    QLabel *m_topoMaskSummary{nullptr};
    QLineEdit *m_procNameEdit{nullptr};
    QComboBox *m_procPolicyCombo{nullptr};
    QListWidget *m_procRulesList{nullptr};
    QLabel *m_gamesSummaryLabel{nullptr};
    QLineEdit *m_gameNameEdit{nullptr};
    QListWidget *m_gamesUsrList{nullptr};
    QStringList m_gamesSysEntries;
    QStringList m_gamesUsrEntries;
    QMenu *m_hardwareModeMenu{nullptr};
    QHash<QString, QLabel *> m_dashboardLabels;
    QHash<QString, QLabel *> m_dashboardValues;
    QPushButton *m_devModeToggle{nullptr};
    QPushButton *m_ycEnableToggle{nullptr};
    QPushButton *m_serviceBootToggle{nullptr};
    QPushButton *m_serviceAutostartToggle{nullptr};
    QPushButton *m_serviceAdvToggle{nullptr};
    QGroupBox *m_ycBinaryCard{nullptr};
    QPushButton *m_devForceUnsupportedToggle{nullptr};
    QPushButton *m_devDebugLoggingToggle{nullptr};
    QGroupBox *m_conflictsCard{nullptr};
    QLabel *m_conflictsLabel{nullptr};
    QGroupBox *m_irqConflictCard{nullptr};
    QLabel *m_irqConflictLabel{nullptr};
    QGroupBox *m_policyConflictCard{nullptr};
    QLabel *m_policyConflictLabel{nullptr};
    QLabel *m_scxBanner{nullptr};
    QFrame *m_scxActionBar{nullptr};
    QPushButton *m_scxLaunchButton{nullptr};
    QGroupBox *m_aboutFooter{nullptr};
    QLabel *m_aboutHoverHint{nullptr};
    QLineEdit *m_ycPathEdit{nullptr};
    QLabel *m_ycStatusLabel{nullptr};
    bool m_scxProbed{false};
    QString m_scxBinPath;
    QString m_scxBtnLabel;
    QVector<gpuDEVICE> m_gpus;
    unsigned m_selectedGpu{0};
    int m_dashboardItemCount{0};
    int m_gridColumns{2};
    bool m_busy{false};
};

class PageWidget : public QWidget {
    Q_OBJECT

public:
    explicit PageWidget(Controller *controller, cardPAGE page,
                        PageScope scope = PageScope::All,
                        QWidget *parent = nullptr);

    bool hasDirty() const noexcept;
    int dirtyCount() const;
    bool apply();
    void cancel();
    void defaultValues();
    bool setItemValue(const QString &cardId, const QString &itemId,
                      const QString &value);
    CardPresenter *presenter() const noexcept;
    cardPAGE page() const noexcept;
    void setPageTitle(const QString &title);

signals:
    void dirtyChanged(int count);
    void actionRequested(const QString &cardId, const QString &itemId);
    void interfacePreferencesApplied(int refreshIntervalMs);
    void ycruncherStateChanged();

private:
    CardPresenter *m_presenter;
    QLabel *m_pageTitle{nullptr};
    QWidget *m_hero{nullptr};
};
