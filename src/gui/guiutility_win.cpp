/*
 * Copyright (C) by Erik Verbruggen <erik@verbruggen.consulting>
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

#include "application.h"
#include "guiutility.h"
#include "libsync/theme.h"

#include <QCoreApplication>

// windows.h mus be included before appmodel.h
#include <windows.h>

#include <appmodel.h>

namespace OCC {

void Utility::startShellIntegration()
{
}

QString Utility::socketApiSocketPath()
{
    // nome legato al marchio, così non si scontra con un client OpenCloud installato sullo stesso PC
    return QStringLiteral(R"(\\.\pipe\%1-%2)").arg(Theme::instance()->appName(), qEnvironmentVariable("USERNAME"));
}

bool Utility::isInstalledByStore()
{
    uint32_t length = 0;
    return GetCurrentPackageFamilyName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
}

} // namespace OCC
