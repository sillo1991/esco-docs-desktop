// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>
// SPDX-FileCopyrightText: Jocelyn Turcotte <jturcotte@woboq.com>

#pragma once


namespace OCC {


namespace NavigationPaneHelper {
    void removeLegacyCloudStorageRegistry();

    /**
     * Tiene una sola voce nel pannello di navigazione di Esplora file per ogni account, che punta alla
     * radice di sincronizzazione (come OneDrive). Le voci degli account rimossi vengono cancellate.
     * Le voci che Windows crea per le sync root dei singoli spazi le nasconde il plugin cfapi.
     */
    void updateNavigationPane();
};

}
