#pragma once

#include "../lib/controller.hpp"
#include "sni_core.h"

#include <QHash>
#include <QObject>
#include <QSystemTrayIcon>
#include <QVector>

#include <functional>

class QAction;
class QByteArray;
class QMenu;
class QSocketNotifier;
class QTimer;
class SniPopover;
class SniWindowManager;

class SniController final : public QObject {
    Q_OBJECT

public:
    explicit SniController(Controller *controller, QObject *parent = nullptr);
    ~SniController() override;

    void setEnabled(bool enabled);
    bool isActive() const noexcept { return m_active; }
    void syncState(const ModelViewState &model,
                   const QVector<CardViewState> &cards);
    bool applyStatusEventLine(const QByteArray &line);
    void togglePopover();
    void hideAll();
    void triggerMenuAction(sniMENU_ID id);

    void setEmergencyConfirmHandler(std::function<bool()> handler);

    SniPopover *popover() const noexcept { return m_popover; }
    SniWindowManager *windowManager() const noexcept { return m_windows; }
    QMenu *contextMenu() const noexcept { return m_menu; }
    QAction *menuAction(sniMENU_ID id) const;
    QSystemTrayIcon *trayIcon() const noexcept { return m_tray; }
    static QString resolveTrayIconName(const ModelViewState &model);

signals:
    void launchUxRequested();
    void exitRequested();
    void openDocsRequested();
    void openSniStyleRequested();
    void openDryRunRequested();

private slots:
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void onStatusReadable();

private:
    void buildContextMenu();
    QIcon resolveTrayIcon(const ModelViewState &model) const;
    QIcon resolveTrayIconByName(const QString &iconName) const;
    void applyTrayVisuals(const QString &iconName, const QString &toolTip);
    void startStatusSubscription();
    void stopStatusSubscription();
    void handleEmergencyOverride();

    Controller *m_controller{nullptr};
    QSystemTrayIcon *m_tray{nullptr};
    QMenu *m_menu{nullptr};
    SniPopover *m_popover{nullptr};
    SniWindowManager *m_windows{nullptr};
    QHash<int, QAction *> m_actions;
    std::function<bool()> m_confirmEmergency;
    sniSTATE m_sniState{};
    QString m_lastIconName;
    QString m_lastToolTip;
    int m_subFd{-1};
    QSocketNotifier *m_subNotifier{nullptr};
    QTimer *m_subReconnectTimer{nullptr};
    QByteArray m_subBuffer;
    bool m_active{false};
    bool m_developerEnabled{false};
};
