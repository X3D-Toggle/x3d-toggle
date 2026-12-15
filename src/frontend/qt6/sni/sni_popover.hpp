#pragma once

#include "../lib/controller.hpp"
#include "sni_core.h"

#include <QFrame>
#include <QHash>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QVector>

class QComboBox;
class QEvent;
class QHideEvent;
class QLabel;
class QMenu;
class QMouseEvent;
class QPushButton;
class QResizeEvent;
class QScrollArea;
class QShowEvent;
class QSlider;
class QStackedWidget;
class QTabBar;
class QTimer;
class QToolButton;
class QWidget;

class SniPopover final : public QFrame {
    Q_OBJECT

public:
    explicit SniPopover(Controller *controller, QWidget *parent = nullptr);
    ~SniPopover() override;

    void setTrayGeometry(const QRect &rect);
    void toggleVisible();
    void syncState(const ModelViewState &model, const QVector<CardViewState> &cards,
                   const QString &irqPayload = {});

    bool isPinned() const noexcept { return m_pinned; }
    void setPinned(bool pinned);
    sniTHEME_MODE themeMode() const noexcept { return m_themeMode; }
    void setThemeMode(sniTHEME_MODE mode);
    bool isPollingActive() const noexcept;
    bool isAdvancedTabVisible() const;
    bool isIrqExpanded() const noexcept;
    int activeTabIndex() const noexcept;
    void setActiveTab(int index);
    sniPANEL_EDGE panelEdge() const noexcept { return m_panelEdge; }
    int childPopupOpenCount() const noexcept { return m_childPopupOpenCount; }
    void notifyChildPopupOpened();
    void notifyChildPopupClosed();

    QSlider *sliderFor(sniSLIDER_ID id) const;
    QToolButton *irqExpanderButton() const noexcept { return m_irqHeaderBtn; }
    QWidget *irqExpanderBody() const noexcept { return m_irqBody; }
    QToolButton *moreMenuButton() const noexcept { return m_moreBtn; }
    QMenu *moreMenu() const noexcept { return m_moreMenu; }
    QPoint computeMoreMenuLocalPos() const;
    void showMoreMenu();

signals:
    void configureRequested();
    void openDocsRequested();
    void openSniStyleRequested();
    void openDryRunRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onPollTick();
    void onCommandsCompleted(int operationId,
                             const QVector<CommandResult> &results);

private:
    struct SliderRow {
        sniSLIDER_ID id;
        QSlider *slider{nullptr};
        QLabel *valueLabel{nullptr};
        QTimer *debounce{nullptr};
        int lastCommitted{0};
    };

    void buildUi();
    void applyCurrentThemeMode();
    sniPANEL_GEOMETRY detectPanelGeometry() const;
    void configureAnchoring();
    void syncLayerDesiredSize();
    void positionFallback();
    Qt::Edges hitTestResizeEdges(const QPoint &pos) const;
    void updateResizeCursor(Qt::Edges edges);
    void registerPopupGuard(QComboBox *combo);
    void registerMenuGuard(QMenu *menu);
    QWidget *buildSettingsTab();
    QWidget *buildAdvancedTab();
    QWidget *buildSliderControl(sniSLIDER_ID id);
    void commitSlider(sniSLIDER_ID id, int value);
    void dispatchCommand(const QString &cmd, int opId = 130);
    void dispatchCommands(const QStringList &cmds, int opId = 130);
    void updateIrqHeaderText();
    void updateStatusLine();
    void tryDismiss();

    Controller *m_controller{nullptr};
    QTimer *m_pollTimer{nullptr};

    /* Header */
    QToolButton *m_moreBtn{nullptr};
    QMenu *m_moreMenu{nullptr};
    QToolButton *m_configureBtn{nullptr};
    QToolButton *m_pinBtn{nullptr};

    /* Native QTabBar */
    QTabBar *m_tabBar{nullptr};
    QStackedWidget *m_stack{nullptr};
    QScrollArea *m_settingsScroll{nullptr};
    QScrollArea *m_advancedScroll{nullptr};

    /* Compact master & live status row */
    QPushButton *m_masterToggle{nullptr};
    QLabel *m_statusSummary{nullptr};
    QString m_svcText{QStringLiteral("Offline")};
    QString m_hwText{QStringLiteral("Unknown")};
    QString m_irqText{QStringLiteral("Disabled")};

    /* Tab 1 controls */
    QComboBox *m_ddDetection{nullptr};
    QComboBox *m_ddFallback{nullptr};
    QComboBox *m_ddState{nullptr};
    QPushButton *m_tbWatchMode{nullptr};
    QPushButton *m_tbEbpf{nullptr};
    QComboBox *m_ddDriver{nullptr};
    QComboBox *m_ddGovernor{nullptr};
    QComboBox *m_ddEpp{nullptr};
    QPushButton *m_tbPbo{nullptr};
    QComboBox *m_ddRunPolicy{nullptr};
    QComboBox *m_ddProcessProfile{nullptr};

    /* Tab 2 controls */
    QToolButton *m_irqHeaderBtn{nullptr};
    QWidget *m_irqBody{nullptr};
    QComboBox *m_ddAffinityLevel{nullptr};
    QPushButton *m_tbIrqEnable{nullptr};
    QPushButton *m_tbIrqNvme{nullptr};
    QPushButton *m_tbIrqNic{nullptr};
    QPushButton *m_tbIrqGpu{nullptr};
    QPushButton *m_tbIrqUsb{nullptr};
    QPushButton *m_tbIrqAudio{nullptr};

    /* Footer */
    QPushButton *m_btnWake{nullptr};
    QPushButton *m_btnSleep{nullptr};
    QPushButton *m_btnAutostart{nullptr};
    QPushButton *m_tbSystemdUnit{nullptr};

    QHash<int, SliderRow> m_sliders;
    QRect m_trayGeometry;
    sniPANEL_GEOMETRY m_panelGeom{};
    sniPANEL_EDGE m_panelEdge{SNI_PANEL_TOP};
    sniTHEME_MODE m_themeMode{SNI_THEME_SYSTEM};
    bool m_hasSyncedThemeMode{false};
    bool m_pinned{false};
    bool m_syncing{false};
    bool m_irqActive{false};
    bool m_advancedVisible{false};
    bool m_layerShellConfigured{false};
    int m_childPopupOpenCount{0};

    /* Interactive scalable resizing state */
    Qt::Edges m_resizeEdges{};
    QPoint m_resizeStartGlobal;
    QSize m_resizeStartSize;
};
