#pragma once

#include "cards.h"
#include "model.h"
#include "desktop_session.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVector>

struct ModelViewState {
    bool connected{false};
    int error{0};
    quint64 capabilities{0};
    bool advancedEnabled{false};
    bool developerEnabled{false};
    bool forceUnsupported{false};
    QString service;
    QString runtimeState;
    QString ipcStatus;
    QString ebpf;
    QString processTracked;
    QString detectionEngine;
    QString detectionReason;
    QString scheduler;
    QString vcache;
    QString boost;
    QString ccd;
    QString ccd0;
    QString ccd1;
    QString driver;
    QString epp;
    QString dynamicEpp;
    bool dynamicEppVisible{false};
    QString governor;
    QString smt;
    QString platform;
    QString cpuLoad;
    QString cpuClocks;
    QString cpuTemperature;
    QString ppt;
    QString tdc;
    QString edc;
    QString memory;
    QString cpuThrottled;
    QString cacheMask;
    QString frequencyMask;
    int ccd1Start{0};
    int totalCores{0};
    bool aodSupported{false};
    bool irqbalanceActive{false};
    bool ananicyCppActive{false};
    bool gamemodeReniceActive{false};
    bool schedExtSupported{false};
    bool schedExtActive{false};
    bool schedExtPartial{false};
    QString schedExtOps;
    bool policyValid{false};
    bool policyStale{false};
    bool floorValid{false};
    bool desktopValid{false};
    int hystStartStop{0};
    double hystBearing{0.0};
    int hystUpThreshold{0};
    int hystDownThreshold{0};
    int hystCooldownS{0};
    int hystSampleMs{0};
    double loadEstimate{0.0};
    QString networkPreset;
    QString networkQdisc;
    QString networkCongestion;
    QString networkFastopen;
    QString networkSlowStartIdle;
    QString networkEcn;
    QString networkKeepaliveTime;
    QString networkKeepaliveIntvl;
    QString networkKeepaliveProbes;
    QString pcieAspm;
    bool dynamicEppEnabled{false};
    bool dmaLatencyEnabled{false};
    bool bootEnabled{false};
    bool bootKnown{false};
    bool latencyTimerEnabled{false};
    qint64 switchLatencyNs{0};
    quint64 switchLatencySamples{0};
    int switchLatencyResult{0};
    bool pinnedEnabled{false};
    bool plasmoidEnabled{false};
    bool sniEnabled{false};
    int sniStyle{0};
    int sniThemeMode{0};
    bool sniBadge{false};
    bool sniTooltip{false};
    QVector<int> floorCores;
    QVector<int> floorFrequencies;
};

struct ItemViewState {
    QString id;
    QString value;
    bool valid{false};
    bool visible{false};
    bool enabled{false};
};

struct CardViewState {
    QString id;
    QVector<ItemViewState> items;
};

struct MutationRequest {
    QString cardId;
    QString itemId;
    QString value;
    bool enabled{false};
    bool confirmed{false};
};

struct MutationResult {
    MutationRequest request;
    int error{0};
};

struct CommandResult {
    int operationId{0};
    QString command;
    QString response;
    int error{0};
};

Q_DECLARE_METATYPE(ModelViewState)
Q_DECLARE_METATYPE(ItemViewState)
Q_DECLARE_METATYPE(CardViewState)
Q_DECLARE_METATYPE(MutationRequest)
Q_DECLARE_METATYPE(MutationResult)
Q_DECLARE_METATYPE(CommandResult)

class ControllerWorker;

class Controller final : public QObject {
    Q_OBJECT

public:
    explicit Controller(QObject *parent = nullptr);
    Controller(modelREQUEST request, void *requestContext, bool loadDropins,
               QObject *parent = nullptr);
    ~Controller() override;

    qsizetype cardCount() const;
    QVector<const cardSPEC *> cardsForPage(cardPAGE page) const;
    const cardSPEC *cardById(const char *id) const;
    const ModelViewState &modelState() const noexcept;
    const QStringList &cardDiagnostics() const noexcept;
    bool busy() const noexcept;
    bool usesLiveSocket() const noexcept { return m_usesLiveSocket; }

    static QString errorMessage(int error);
    bool requestRefresh(cardPAGE page);
    bool requestLiveRefresh(cardPAGE page);
    bool apply(const QVector<MutationRequest> &requests);
    bool requestCommands(int operationId, const QStringList &commands);

signals:
    void busyChanged(bool busy);
    void refreshCompleted(int page, int error,
                          const ModelViewState &model,
                          const QVector<CardViewState> &cards);
    void mutationsCompleted(const QVector<MutationResult> &results);
    void commandsCompleted(int operationId,
                           const QVector<CommandResult> &results);
    void desktopIntegrationCompleted(int error);

private slots:
    void finishRefresh(int page, int error, const ModelViewState &model,
                       const QVector<CardViewState> &cards);
    void finishMutations(const QVector<MutationResult> &results);
    void finishCommands(int operationId,
                        const QVector<CommandResult> &results);
    void finishDesktopIntegration(int error);

private:
    void initialize(modelREQUEST request, void *requestContext,
                    bool loadDropins);
    void setBusy(bool active);
    void startNextQueued();

    QThread m_thread;
    ControllerWorker *m_worker{nullptr};
    modelSTATE m_model{};
    cardREGISTRY m_registry{};
    ModelViewState m_modelState;
    QStringList m_cardDiagnostics;
    bool m_busy{false};
    bool m_workerActive{false};
    bool m_initialized{false};
    bool m_usesLiveSocket{true};
    bool m_refreshQueued{false};
    int m_queuedPage{CARD_PAGE_DASHBOARD};
    bool m_queuedFullRefresh{true};
    bool m_mutationsQueued{false};
    QVector<MutationRequest> m_queuedMutations;
    bool m_commandsQueued{false};
    int m_queuedCommandOp{0};
    QStringList m_queuedCommands;

signals:
    void runRefresh(int page, bool fullRefresh);
    void runMutations(const QVector<MutationRequest> &requests);
    void runCommands(int operationId, const QStringList &commands);
};
