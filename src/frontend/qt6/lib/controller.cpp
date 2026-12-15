#include "controller.hpp"

#include "buttons.h"
#include "card_loader.h"
#include "error.h"
#include "ipc_proto.h"
#include "libc.h"

#include <QMetaType>
#include <QtGlobal>

#include <array>

namespace {

QString textOf(const char *value)
{
    return QString::fromUtf8(value ? value : "");
}

ModelViewState modelView(const modelSTATE &model, int error)
{
    ModelViewState view;
    view.connected = model.connected != 0;
    view.error = error;
    view.capabilities = model.capabilities;
    view.advancedEnabled = model.advanced_enabled != 0;
    view.developerEnabled = model.dev_enabled != 0;
    view.forceUnsupported = model.force_unsupported != 0;
    view.service = textOf(model.service);
    view.runtimeState = textOf(model.runtime_state);
    view.ipcStatus = textOf(model.ipc_status);
    view.ebpf = textOf(model.ebpf);
    view.processTracked = textOf(model.det_tracked);
    view.detectionEngine = textOf(model.detection_engine);
    view.detectionReason = textOf(model.detection_reason);
    view.scheduler = textOf(model.scheduler);
    view.vcache = textOf(model.vcache);
    view.boost = textOf(model.boost);
    view.ccd = textOf(model.ccd);
    view.ccd0 = textOf(model.ccd0);
    view.ccd1 = textOf(model.ccd1);
    view.driver = textOf(model.driver);
    view.epp = textOf(model.epp);
    view.dynamicEpp = textOf(model_dynamic_epp_label(&model));
    view.dynamicEppVisible = model_dynamic_epp_visible(&model) != 0;
    view.governor = textOf(model.governor);
    view.smt = textOf(model.smt);
    view.platform = textOf(model.platform);
    view.cpuLoad = textOf(model.cpu_load);
    view.cpuClocks = textOf(model.cpu_clocks);
    view.cpuTemperature = textOf(model.cpu_temperature);
    view.ppt = textOf(model.ppt);
    view.tdc = textOf(model.tdc);
    view.edc = textOf(model.edc);
    view.memory = textOf(model.mem);
    view.cpuThrottled = textOf(model.cpu_throttled);
    view.cacheMask = textOf(model.cache_mask);
    view.frequencyMask = textOf(model.frequency_mask);
    view.ccd1Start = model.ccd1_start;
    view.totalCores = model.total_cores;
    view.aodSupported = model.aod_supported != 0;
    view.irqbalanceActive = model.irqbalance_active != 0;
    view.ananicyCppActive = model.ananicy_cpp_active != 0;
    view.gamemodeReniceActive = model.gamemode_renice_active != 0;
    view.schedExtSupported = model.sched_ext_supported != 0;
    view.schedExtActive = model.sched_ext_active != 0;
    view.schedExtPartial = model.sched_ext_partial != 0;
    view.schedExtOps = textOf(model.sched_ext_ops);
    view.policyValid = model.policy.valid != 0;
    view.policyStale = model.policy.stale != 0;
    view.floorValid = model.floor.valid != 0;
    view.desktopValid = model.desktop.valid != 0;
    view.hystStartStop = model.policy.hyst_start_stop;
    view.hystBearing = model.policy.hyst_bearing;
    view.hystUpThreshold = model.policy.hyst_up_threshold;
    view.hystDownThreshold = model.policy.hyst_down_threshold;
    view.hystCooldownS = model.policy.hyst_cooldown_s;
    view.hystSampleMs = model.policy.hyst_sample_ms;
    view.loadEstimate = model.policy.load_estimate;
    view.networkPreset = textOf(model.policy.net_preset);
    view.networkQdisc = textOf(model.policy.net_qdisc);
    view.networkCongestion = textOf(model.policy.net_congestion);
    view.networkFastopen = textOf(model.policy.net_fastopen);
    view.networkSlowStartIdle = textOf(model.policy.net_slow_start_idle);
    view.networkEcn = textOf(model.policy.net_ecn);
    view.networkKeepaliveTime = textOf(model.policy.net_keepalive_time);
    view.networkKeepaliveIntvl =
        textOf(model.policy.net_keepalive_intvl);
    view.networkKeepaliveProbes =
        textOf(model.policy.net_keepalive_probes);
    view.pcieAspm = textOf(model.policy.pcie_aspm);
    view.dynamicEppEnabled = model.policy.dynamic_epp != 0;
    view.dmaLatencyEnabled = model.policy.dma_latency_guard != 0;
    view.bootEnabled = model.policy.boot_enabled != 0;
    view.bootKnown = model.policy.boot_known != 0;
    view.latencyTimerEnabled = model.policy.latency_timer_enabled != 0;
    view.switchLatencyNs = model.policy.latency_ns;
    view.switchLatencySamples = model.policy.latency_samples;
    view.switchLatencyResult = model.policy.latency_last_result;
    view.pinnedEnabled = model.desktop.pinned != 0;
    view.plasmoidEnabled = model.desktop.plasmoid != 0;
    view.sniEnabled = model.desktop.sni != 0;
    view.sniStyle = model.desktop.sni_style;
    view.sniThemeMode = model.desktop.sni_theme_mode;
    view.sniBadge = model.desktop.sni_badge != 0;
    view.sniTooltip = model.desktop.sni_tooltip != 0;
    for (size_t index = 0; index < model.floor.count; ++index) {
        view.floorCores.push_back(model.floor.core[index]);
        view.floorFrequencies.push_back(model.floor.khz[index]);
    }
    return view;
}

int pageIndex(int value)
{
    if (value < CARD_PAGE_DASHBOARD || value >= CARD_PAGE_COUNT)
        return CARD_PAGE_DASHBOARD;
    return value;
}

} // namespace

class ControllerWorker final : public QObject {
    Q_OBJECT

public:
    ControllerWorker(modelSTATE *model, cardREGISTRY *registry,
                     QObject *parent = nullptr)
        : QObject(parent)
        , m_model(model)
        , m_registry(registry)
    {
        desktop_session_init(&m_desktopSession);
    }

    ~ControllerWorker() override
    {
        desktop_session_shutdown(&m_desktopSession);
    }

signals:
    void refreshFinished(int page, int error, const ModelViewState &model,
                         const QVector<CardViewState> &cards);
    void mutationsFinished(const QVector<MutationResult> &results);
    void commandsFinished(int operationId,
                          const QVector<CommandResult> &results);
    void desktopIntegrationFinished(int error);

public slots:
    void refresh(int requestedPage, bool fullRefresh)
    {
        const cardPAGE page = static_cast<cardPAGE>(pageIndex(requestedPage));
        const unsigned flags =
            fullRefresh ? MODEL_REFRESH_FULL : MODEL_REFRESH_LIVE;
        const int refreshError = model_refresh_tiered(m_model, flags);
        const ModelViewState model = modelView(*m_model, refreshError);
        QVector<CardViewState> cardStates;

        const bool isSettingsPage =
            page == CARD_PAGE_THREAD || page == CARD_PAGE_SERVICE ||
            page == CARD_PAGE_PROFILE || page == CARD_PAGE_ADVANCED ||
            page == CARD_PAGE_DEVELOPER;

        if (refreshError == ERR_SUCCESS) {
            if (!fullRefresh && isSettingsPage && m_hasCachedCards[page]) {
                cardStates = m_cachedCards[page];
            } else {
                auto appendCardState = [&](const cardSPEC *card) {
                    if (!card)
                        return;
                    CardViewState state;
                    state.id = textOf(card->id);
                    state.items.reserve(static_cast<qsizetype>(card->item_count));

                    std::array<cardVALUE, CARD_MAX_VALUES> values{};
                    size_t valueCount = 0;
                    const int populateError =
                        cards_populate(card, m_model, values.data(),
                                       values.size(), &valueCount);
                    for (size_t itemIndex = 0; itemIndex < card->item_count;
                         ++itemIndex) {
                        ItemViewState item;
                        item.id = textOf(card->items[itemIndex].id);
                        if (populateError == ERR_SUCCESS &&
                            itemIndex < valueCount) {
                            item.value = textOf(values[itemIndex].text);
                            item.valid = values[itemIndex].valid != 0;
                            item.visible = values[itemIndex].visible != 0;
                            item.enabled = values[itemIndex].enabled != 0;
                        }
                        state.items.push_back(item);
                    }
                    cardStates.push_back(state);
                };

                const int count = cards_page_count(m_registry, page);
                if (count > 0)
                    cardStates.reserve(count +
                                       (page == CARD_PAGE_SERVICE ? 1 : 0));

                for (int index = 0; index < count; ++index) {
                    appendCardState(cards_page_at(m_registry, page,
                                                  static_cast<size_t>(index)));
                }
                if (page == CARD_PAGE_SERVICE) {
                    appendCardState(cards_find(m_registry, "desktop-options"));
                }
                m_cachedCards[page] = cardStates;
                m_hasCachedCards[page] = true;
            }
        } else {
            m_hasCachedCards.fill(false);
        }

        if (m_model->desktop.valid &&
            (m_model->desktop.plasmoid != 0 || m_model->desktop.sni != 0 ||
             m_desktopSignature != 0)) {
            const unsigned signature =
                static_cast<unsigned>(m_model->desktop.plasmoid != 0) |
                (static_cast<unsigned>(m_model->desktop.sni != 0) << 1) |
                (static_cast<unsigned>(m_model->desktop.sni_style & 3) << 2) |
                (static_cast<unsigned>(m_model->desktop.sni_theme_mode != 0)
                 << 4);
            if (signature != m_desktopSignature ||
                m_model->desktop.sni != 0) {
                m_desktopSignature = signature;
                emit desktopIntegrationFinished(
                    desktop_session_apply(&m_desktopSession,
                                          &m_model->desktop));
            }
        }
        emit refreshFinished(requestedPage, refreshError, model, cardStates);
    }

    void mutate(const QVector<MutationRequest> &requests)
    {
        QVector<MutationResult> results;
        results.reserve(requests.size());

        for (const MutationRequest &request : requests) {
            const QByteArray cardId = request.cardId.toUtf8();
            const QByteArray itemId = request.itemId.toUtf8();
            const QByteArray value = request.value.toUtf8();
            const cardSPEC *card = cards_find(m_registry, cardId.constData());
            const cardITEM *item = nullptr;
            if (card) {
                for (size_t index = 0; index < card->item_count; ++index) {
                    if (strcmp(card->items[index].id, itemId.constData()) == 0) {
                        item = &card->items[index];
                        break;
                    }
                }
            }

            int result = ERR_INVALID_ARGS;
            if (item) {
                if (item->button_id) {
                    const buttonSPEC *button = button_find(item->button_id);
                    result = button_execute(button, m_model,
                                            request.enabled ? 1 : 0,
                                            request.confirmed ? 1 : 0);
                } else {
                    result = cards_apply_item(card, item, m_model,
                                              value.constData(),
                                              request.confirmed ? 1 : 0);
                }
            }

            results.push_back({request, result});
            if (result != ERR_SUCCESS)
                break;
        }
        model_invalidate_cache(m_model);
        m_hasCachedCards.fill(false);

        emit mutationsFinished(results);
    }

    void runCommands(int operationId, const QStringList &commands)
    {
        QVector<CommandResult> results;
        results.reserve(commands.size());
        bool mutated = false;
        for (const QString &command : commands) {
            char response[IPC_RESPONSE_MAX] = {};
            const QByteArray bytes = command.toUtf8();
            const int error =
                model_send(m_model, bytes.constData(), response,
                           sizeof(response));
            if (error == ERR_SUCCESS) {
                const IpcCommandSpec *spec = ipc_command_spec(bytes.constData());
                if (spec && spec->privilege != IPC_PRIV_READ)
                    mutated = true;
            }
            results.push_back({operationId, command,
                               QString::fromUtf8(response), error});
            if (error != ERR_SUCCESS)
                break;
        }
        if (mutated) {
            model_invalidate_cache(m_model);
            m_hasCachedCards.fill(false);
        }
        emit commandsFinished(operationId, results);
    }

private:
    modelSTATE *m_model;
    cardREGISTRY *m_registry;
    desktopSESSION m_desktopSession{};
    unsigned m_desktopSignature{0xFFFFFFFFU};
    std::array<QVector<CardViewState>, CARD_PAGE_COUNT> m_cachedCards{};
    std::array<bool, CARD_PAGE_COUNT> m_hasCachedCards{};
};

#include "controller.moc"

Controller::Controller(QObject *parent)
    : QObject(parent)
{
    initialize(nullptr, nullptr, true);
}

Controller::Controller(modelREQUEST request, void *requestContext,
                       bool loadDropins, QObject *parent)
    : QObject(parent)
{
    initialize(request, requestContext, loadDropins);
}

Controller::~Controller()
{
    if (m_thread.isRunning()) {
        m_thread.quit();
        m_thread.wait();
    }
    delete m_worker;
    m_worker = nullptr;
    if (m_initialized) {
        cards_shutdown(&m_registry);
        memset(&m_model, 0, sizeof(m_model));
    }
}

void Controller::initialize(modelREQUEST request, void *requestContext,
                            bool loadDropins)
{
    qRegisterMetaType<ModelViewState>();
    qRegisterMetaType<ItemViewState>();
    qRegisterMetaType<CardViewState>();
    qRegisterMetaType<MutationRequest>();
    qRegisterMetaType<MutationResult>();
    qRegisterMetaType<CommandResult>();
    qRegisterMetaType<QVector<MutationResult>>();
    qRegisterMetaType<QVector<CommandResult>>();
    qRegisterMetaType<QVector<CardViewState>>();

    cards_init(&m_registry);
    m_usesLiveSocket = (request == nullptr);
    model_init(&m_model, request, requestContext);
    if (loadDropins) {
        cardLOAD_REPORT report{};
        (void)card_loader_load_default(&m_registry, &report);
        for (size_t index = 0; index < report.diagnostic_count; ++index) {
            const cardLOAD_DIAGNOSTIC *diagnostic =
                card_loader_diagnostic_at(&report, index);
            if (!diagnostic)
                continue;
            m_cardDiagnostics.push_back(
                QStringLiteral("%1: %2")
                    .arg(textOf(diagnostic->path),
                         textOf(diagnostic->message)));
        }
    }

    m_modelState = modelView(m_model, m_model.last_error);
    m_worker = new ControllerWorker(&m_model, &m_registry);
    m_worker->moveToThread(&m_thread);
    m_thread.setObjectName(QStringLiteral("frontend-worker"));

    connect(this, &Controller::runRefresh, m_worker,
            &ControllerWorker::refresh, Qt::QueuedConnection);
    connect(this, &Controller::runMutations, m_worker,
            &ControllerWorker::mutate, Qt::QueuedConnection);
    connect(this, &Controller::runCommands, m_worker,
            &ControllerWorker::runCommands, Qt::QueuedConnection);
    connect(m_worker, &ControllerWorker::refreshFinished, this,
            &Controller::finishRefresh, Qt::QueuedConnection);
    connect(m_worker, &ControllerWorker::mutationsFinished, this,
            &Controller::finishMutations, Qt::QueuedConnection);
    connect(m_worker, &ControllerWorker::commandsFinished, this,
            &Controller::finishCommands, Qt::QueuedConnection);
    connect(m_worker, &ControllerWorker::desktopIntegrationFinished, this,
            &Controller::finishDesktopIntegration, Qt::QueuedConnection);
    m_initialized = true;
    m_thread.start(QThread::LowPriority);
}

qsizetype Controller::cardCount() const
{
    return static_cast<qsizetype>(cards_count(&m_registry));
}

QVector<const cardSPEC *> Controller::cardsForPage(cardPAGE page) const
{
    QVector<const cardSPEC *> cards;
    const int count = cards_page_count(&m_registry, page);
    if (count <= 0)
        return cards;
    cards.reserve(count);
    for (int index = 0; index < count; ++index) {
        const cardSPEC *card =
            cards_page_at(&m_registry, page, static_cast<size_t>(index));
        if (card)
            cards.push_back(card);
    }
    return cards;
}

const cardSPEC *Controller::cardById(const char *id) const
{
    return cards_find(&m_registry, id);
}

const ModelViewState &Controller::modelState() const noexcept
{
    return m_modelState;
}

const QStringList &Controller::cardDiagnostics() const noexcept
{
    return m_cardDiagnostics;
}

bool Controller::busy() const noexcept
{
    return m_busy;
}

QString Controller::errorMessage(int error)
{
    switch (error) {
    case ERR_SUCCESS:
        return QStringLiteral("Completed");
    case ERR_PERMISSION:
        return QStringLiteral("Permission denied");
    case ERR_POLKIT:
        return QStringLiteral("Authorization failed or was canceled");
    case ERR_TIMEOUT:
        return QStringLiteral("The request timed out");
    case ERR_UNCERTAIN:
        return QStringLiteral(
            "The result is uncertain; the change was not replayed");
    case ERR_SOCKET:
    case ERR_OFFLINE:
        return QStringLiteral("The service is offline");
    case ERR_UNSUPPORTED:
        return QStringLiteral("This action is not available yet");
    case ERR_IPC_VERSION:
        return QStringLiteral("The service protocol is incompatible");
    case ERR_SYNTAX:
        return QStringLiteral("The requested value is invalid");
    case ERR_LONG:
        return QStringLiteral("The requested value is too long");
    case ERR_MEM:
        return QStringLiteral("Not enough memory");
    default:
        return QStringLiteral("The operation failed (code %1)").arg(error);
    }
}

bool Controller::requestRefresh(cardPAGE page)
{
    if (!m_initialized || page < CARD_PAGE_DASHBOARD ||
        page >= CARD_PAGE_COUNT)
        return false;
    if (m_workerActive) {
        m_queuedPage = static_cast<int>(page);
        m_queuedFullRefresh = true;
        m_refreshQueued = true;
        return true;
    }
    m_workerActive = true;
    emit runRefresh(static_cast<int>(page), true);
    return true;
}

bool Controller::requestLiveRefresh(cardPAGE page)
{
    if (!m_initialized || page < CARD_PAGE_DASHBOARD ||
        page >= CARD_PAGE_COUNT)
        return false;
    if (m_workerActive) {
        m_queuedPage = static_cast<int>(page);
        if (!m_refreshQueued)
            m_queuedFullRefresh = false;
        m_refreshQueued = true;
        return true;
    }
    m_workerActive = true;
    emit runRefresh(static_cast<int>(page), false);
    return true;
}

bool Controller::apply(const QVector<MutationRequest> &requests)
{
    if (!m_initialized || m_busy || requests.isEmpty() ||
        requests.size() > 64)
        return false;
    setBusy(true);
    if (m_workerActive) {
        m_queuedMutations = requests;
        m_mutationsQueued = true;
        return true;
    }
    m_workerActive = true;
    emit runMutations(requests);
    return true;
}

bool Controller::requestCommands(int operationId,
                                 const QStringList &commands)
{
    if (!m_initialized || m_busy || commands.isEmpty() || commands.size() > 64)
        return false;
    for (const QString &command : commands) {
        if (command.isEmpty() ||
            command.toUtf8().size() >= static_cast<int>(IPC_FRAME_MAX))
            return false;
    }
    setBusy(true);
    if (m_workerActive) {
        m_queuedCommandOp = operationId;
        m_queuedCommands = commands;
        m_commandsQueued = true;
        return true;
    }
    m_workerActive = true;
    emit runCommands(operationId, commands);
    return true;
}

void Controller::finishRefresh(int page, int error,
                               const ModelViewState &model,
                               const QVector<CardViewState> &cards)
{
    m_modelState = model;
    m_workerActive = false;
    emit refreshCompleted(page, error, model, cards);
    startNextQueued();
}

void Controller::finishMutations(
    const QVector<MutationResult> &results)
{
    m_workerActive = false;
    setBusy(false);
    emit mutationsCompleted(results);
    startNextQueued();
}

void Controller::finishCommands(int operationId,
                                const QVector<CommandResult> &results)
{
    m_workerActive = false;
    setBusy(false);
    emit commandsCompleted(operationId, results);
    startNextQueued();
}

void Controller::finishDesktopIntegration(int error)
{
    emit desktopIntegrationCompleted(error);
}

void Controller::setBusy(bool active)
{
    if (m_busy == active)
        return;
    m_busy = active;
    emit busyChanged(active);
}

void Controller::startNextQueued()
{
    if (m_workerActive)
        return;
    if (m_mutationsQueued) {
        m_mutationsQueued = false;
        const QVector<MutationRequest> requests = m_queuedMutations;
        m_queuedMutations.clear();
        m_workerActive = true;
        emit runMutations(requests);
        return;
    }
    if (m_commandsQueued) {
        m_commandsQueued = false;
        const int op = m_queuedCommandOp;
        const QStringList cmds = m_queuedCommands;
        m_queuedCommands.clear();
        m_workerActive = true;
        emit runCommands(op, cmds);
        return;
    }
    if (m_refreshQueued) {
        const int page = m_queuedPage;
        const bool full = m_queuedFullRefresh;
        m_refreshQueued = false;
        m_queuedFullRefresh = false;
        m_workerActive = true;
        emit runRefresh(page, full);
    }
}
