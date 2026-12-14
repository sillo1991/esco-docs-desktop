// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 ESCO Energia

#include "gui/solgest/solgestreport.h"

#include "accountstate.h"
#include "common/version.h"
#include "folder.h"
#include "folderman.h"
#include "libsync/account.h"
#include "libsync/configfile.h"
#include "libsync/networkjobs/jsonjob.h"
#include "libsync/progressdispatcher.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QSysInfo>
#include <QUuid>

#include <algorithm>

using namespace Qt::Literals::StringLiterals;

Q_LOGGING_CATEGORY(lcSolgestReport, "gui.solgest.report", QtInfoMsg)

namespace OCC::Solgest {

namespace {
    bool hasError(const FolderReport &f)
    {
        return f.errors > 0 || f.status == SyncResult::Error || f.status == SyncResult::SetupError;
    }

    // i testi liberi arrivano dal sistema: si accorciano qui, il server rifiuta quelli troppo lunghi
    QString clip(const QString &text, int max)
    {
        return text.size() <= max ? text : text.left(max);
    }
}

OverallState overallState(bool connected, const QList<FolderReport> &folders)
{
    if (!connected) {
        return OverallState::Offline;
    }
    if (std::ranges::any_of(folders, hasError)) {
        return OverallState::Errors;
    }
    if (std::ranges::any_of(folders, [](const FolderReport &f) { return f.status == SyncResult::SyncRunning || f.pending > 0; })) {
        return OverallState::Syncing;
    }
    if (!folders.isEmpty() && std::ranges::all_of(folders, [](const FolderReport &f) { return f.paused; })) {
        return OverallState::Paused;
    }
    return OverallState::UpToDate;
}

QString stateCode(OverallState state)
{
    switch (state) {
    case OverallState::UpToDate:
        return u"up_to_date"_s;
    case OverallState::Syncing:
        return u"syncing"_s;
    case OverallState::Errors:
        return u"errors"_s;
    case OverallState::Paused:
        return u"paused"_s;
    case OverallState::Offline:
        return u"offline"_s;
    }
    Q_UNREACHABLE();
}

QJsonObject buildReport(const DeviceInfo &device, bool connected, const QList<FolderReport> &folders)
{
    qint64 pending = 0;
    qint64 errors = 0;
    int namesLeft = maxErrorFiles;
    QDateTime lastSuccess;
    QJsonArray spaces;
    for (const auto &f : folders) {
        const qint64 folderErrors = hasError(f) ? std::max(f.errors, 1) : 0;
        pending += std::max<qint64>(f.pending, 0);
        errors += folderErrors;
        if (f.lastSuccess.isValid() && (!lastSuccess.isValid() || f.lastSuccess > lastSuccess)) {
            lastSuccess = f.lastSuccess;
        }
        if ((f.pending <= 0 && folderErrors == 0) || f.spaceId.isEmpty() || spaces.size() >= maxReportedSpaces) {
            continue;
        }
        QJsonObject space{{u"space"_s, f.spaceId}};
        if (f.pending > 0) {
            space.insert(u"pending"_s, f.pending);
        }
        if (folderErrors > 0) {
            space.insert(u"errors"_s, folderErrors);
            QJsonArray names;
            for (const auto &name : f.errorFiles) {
                if (names.size() >= maxErrorFilesPerSpace || namesLeft <= 0) {
                    break;
                }
                names.append(clip(name, 200));
                --namesLeft;
            }
            if (!names.isEmpty()) {
                space.insert(u"error_files"_s, names);
            }
        }
        spaces.append(space);
    }
    QJsonObject report{
        {u"device_id"_s, device.deviceId},
        {u"name"_s, clip(device.name, 64)},
        {u"client_version"_s, clip(device.clientVersion, 32)},
        {u"os"_s, clip(device.os, 64)},
        {u"state"_s, stateCode(overallState(connected, folders))},
        {u"pending"_s, pending},
        {u"errors"_s, errors},
        {u"spaces"_s, spaces},
    };
    if (lastSuccess.isValid()) {
        report.insert(u"last_sync_at"_s, lastSuccess.toUTC().toString(Qt::ISODate));
    }
    return report;
}

QByteArray reportSignature(const QJsonObject &report)
{
    QJsonObject copy = report;
    copy.remove(u"last_sync_at"_s);
    return QCryptographicHash::hash(QJsonDocument(copy).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
}

qint64 ReportThrottle::delayFor(qint64 nowMs, const QByteArray &signature) const
{
    // il primo rapporto parte subito: l'attesa dopo un cambio la mette già changed(); ripeterla qui a ogni giro
    // del timer lo rimandava per sempre e nel sito nessun PC risultava collegato
    if (_lastSentMs < 0) {
        return 0;
    }
    const qint64 since = nowMs - _lastSentMs;
    if (signature != _lastSignature) {
        return std::max<qint64>(0, minIntervalMs - since);
    }
    return std::max<qint64>(0, heartbeatMs - since);
}

void ReportThrottle::sent(qint64 nowMs, const QByteArray &signature)
{
    _lastSentMs = nowMs;
    _lastSignature = signature;
}

} // namespace OCC::Solgest

namespace OCC {

using namespace Solgest;

SolgestSyncReporter::SolgestSyncReporter(AccountState *accountState)
    : QObject(accountState)
    , _accountState(accountState)
{
    _timer.setSingleShot(true);
    connect(&_timer, &QTimer::timeout, this, &SolgestSyncReporter::sendIfDue);

    auto *folders = FolderMan::instance();
    connect(folders, &FolderMan::folderSyncStateChange, this, &SolgestSyncReporter::changed);
    connect(folders, &FolderMan::folderListChanged, this, &SolgestSyncReporter::changed);
    connect(folders, &FolderMan::folderRemoved, this, [this](Folder *f) { _pending.remove(f); });
    connect(ProgressDispatcher::instance(), &ProgressDispatcher::progressInfo, this, [this](Folder *folder, const ProgressInfo &progress) {
        if (folder->accountState() != _accountState) {
            return;
        }
        const qint64 left = progress.isUpdatingEstimates() ? std::max<qint64>(0, progress.totalFiles() - progress.completedFiles()) : 0;
        if (_pending.value(folder, -1) != left) {
            _pending.insert(folder, left);
            changed();
        }
    });
    connect(accountState, &AccountState::isConnectedChanged, this, &SolgestSyncReporter::changed);
    changed();
}

void SolgestSyncReporter::changed()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!_accountState || !_accountState->isConnected()) {
        return;
    }
    const QJsonObject report = buildReport(deviceInfo(), true, collect());
    const qint64 delay = std::min(std::max(_throttle.delayFor(now, reportSignature(report)), ReportThrottle::debounceMs), ReportThrottle::heartbeatMs);
    // un invio già in programma prima non si rimanda: durante una sincronizzazione lunga i cambi arrivano di
    // continuo e un'attesa che riparte a ogni cambio non manderebbe mai niente
    if (_timer.isActive() && _timer.remainingTime() <= delay) {
        return;
    }
    _timer.start(static_cast<int>(delay));
}

void SolgestSyncReporter::sendIfDue()
{
    if (!_accountState || !_accountState->isConnected() || _sending) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QJsonObject report = buildReport(deviceInfo(), true, collect());
    const QByteArray signature = reportSignature(report);
    if (const qint64 delay = _throttle.delayFor(now, signature); delay > 0) {
        _timer.start(static_cast<int>(delay));
        return;
    }
    _sending = true;
    // anche se la richiesta fallisce si aspetta il giro dopo: niente raffiche verso il server
    _throttle.sent(now, signature);
    auto account = _accountState->account();
    auto *job = new JsonJob(account, account->url(), u"/api/docs/devices/report"_s, "POST", report, QNetworkRequest{}, this);
    connect(job, &JsonJob::finishedSignal, this, [this, job] {
        _sending = false;
        const int status = job->httpStatusCode();
        // 404: server senza la rotta (versione vecchia); 429: troppo presto, va bene il giro dopo
        if (status != 204 && status != 404 && status != 429) {
            qCWarning(lcSolgestReport) << u"Rapporto di sincronizzazione non accettato:" << status << job->errorString();
        }
        _timer.start(static_cast<int>(ReportThrottle::heartbeatMs));
    });
    job->start();
}

QList<FolderReport> SolgestSyncReporter::collect() const
{
    QList<FolderReport> out;
    for (auto *f : FolderMan::instance()->folders()) {
        if (f->accountState() != _accountState) {
            continue;
        }
        const SyncResult result = f->syncResult();
        FolderReport r;
        r.spaceId = f->spaceId();
        r.status = result.status();
        r.paused = f->isSyncPaused();
        r.pending = result.status() == SyncResult::SyncRunning ? _pending.value(f, 0) : 0;
        r.errors = result.numErrorItems();
        if (const auto &item = result.firstItemError()) {
            r.errorFiles.append(item->destination());
        }
        if (result.status() == SyncResult::Success || result.status() == SyncResult::Problem) {
            r.lastSuccess = result.syncTime();
        }
        out.append(r);
    }
    return out;
}

DeviceInfo SolgestSyncReporter::deviceInfo()
{
    auto settings = ConfigFile::makeQSettings();
    QString id = settings.value("Solgest/deviceId"_L1).toString();
    if (QUuid::fromString(id).isNull()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue("Solgest/deviceId"_L1, id);
    }
    return DeviceInfo{id, QSysInfo::machineHostName(), Version::versionWithBuildNumber().toString(), QSysInfo::prettyProductName()};
}

} // namespace OCC
