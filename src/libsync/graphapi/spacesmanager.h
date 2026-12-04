/*
 * Copyright (C) by Hannah von Reth <hannah.vonreth@owncloud.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * for more details.
 */

#pragma once

#include "opencloudsynclib.h"

#include "libsync/accountfwd.h"
#include "libsync/graphapi/space.h"

#include <OAIDrive.h>

#include <algorithm>

#include <QFuture>

class QTimer;

namespace OCC {
namespace GraphApi {

    class OPENCLOUD_SYNC_EXPORT SpacesManager : public QObject
    {
        Q_OBJECT

    public:
        SpacesManager(Account *parent);

        Space *space(const QString &id) const;

        QVector<Space *> spaces() const;

        Account *account() const;

        /**
         * Only relevant during bootstraping or when disconnected
         */
        void checkReady();

        /** Rilegge subito gli spazi (ESCO Docs: dopo aver creato una cartella in SolGest). */
        void refresh();

        /**
         * ESCO Docs: vero se l'ultima lettura di /me/drives è riuscita. Solo allora uno spazio che manca
         * dall'elenco è davvero sparito (e non una lettura fallita o non ancora fatta).
         */
        bool lastRefreshSucceeded() const { return _lastRefreshOk; }

    Q_SIGNALS:
        void spaceChanged(Space *space) const;
        void updated();
        void ready() const;

    private:
        Account *_account;
        QTimer *_refreshTimer;
        QMap<QString, Space *> _spacesMap;
        bool _ready = false;
        bool _lastRefreshOk = false;
    };

}
}
