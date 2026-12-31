/*
 * Tux Manager - Linux system monitor
 * Copyright (C) 2026 Petr Bena <petr@bena.rocks>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "servicehelper.h"
#include "../logger.h"

#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QProcess>
#include <QStandardPaths>
#include <pwd.h>
#include <unistd.h>

using namespace OS;

namespace
{
    struct sd_bus;
    struct sd_bus_message;
    struct sd_bus_error
    {
        const char *name;
        const char *message;
        int _need_free;
    };

    using FnSdBusOpenSystem = int (*)(sd_bus **);
    using FnSdBusUnref = sd_bus *(*)(sd_bus *);
    using FnSdBusCallMethod = int (*)(sd_bus *, const char *, const char *, const char *,
                                      const char *, sd_bus_error *, sd_bus_message **,
                                      const char *, ...);
    using FnSdBusMessageNewMethodCall = int (*)(sd_bus *, sd_bus_message **, const char *, const char *, const char *, const char *);
    using FnSdBusMessageAppend = int (*)(sd_bus_message *, const char *, ...);
    using FnSdBusMessageSetAllowInteractiveAuthorization = int (*)(sd_bus_message *, int);
    using FnSdBusCall = int (*)(sd_bus *, sd_bus_message *, uint64_t, sd_bus_error *, sd_bus_message **);
    using FnSdBusErrorFree = void (*)(sd_bus_error *);
    using FnSdBusMessageUnref = sd_bus_message *(*)(sd_bus_message *);
    using FnSdBusMessageEnterContainer = int (*)(sd_bus_message *, char, const char *);
    using FnSdBusMessageExitContainer = int (*)(sd_bus_message *);
    using FnSdBusMessageRead = int (*)(sd_bus_message *, const char *, ...);

    using FnSdBusGetPropertyString = int (*)(sd_bus *, const char *, const char *, const char *,
                                             const char *, sd_bus_error *, char **);

    void *g_sdLib = nullptr;
    FnSdBusOpenSystem pSdBusOpenUser = nullptr;
    FnSdBusGetPropertyString pSdBusGetPropertyString = nullptr;
    FnSdBusOpenSystem pSdBusOpenSystem = nullptr;
    FnSdBusUnref pSdBusUnref = nullptr;
    FnSdBusCallMethod pSdBusCallMethod = nullptr;
    FnSdBusMessageNewMethodCall pSdBusMessageNewMethodCall = nullptr;
    FnSdBusMessageAppend pSdBusMessageAppend = nullptr;
    FnSdBusMessageSetAllowInteractiveAuthorization pSdBusMessageSetAllowInteractiveAuthorization = nullptr;
    FnSdBusCall pSdBusCall = nullptr;
    FnSdBusErrorFree pSdBusErrorFree = nullptr;
    FnSdBusMessageUnref pSdBusMessageUnref = nullptr;

    // Leaves enough time to type a password, the default would be 25 seconds
    constexpr uint64_t MANAGE_TIMEOUT_USEC = 5ULL * 60ULL * 1000ULL * 1000ULL;

    // The list is read and units are managed on different threads
    QMutex g_sdLibMutex;
    FnSdBusMessageEnterContainer pSdBusMessageEnterContainer = nullptr;
    FnSdBusMessageExitContainer pSdBusMessageExitContainer = nullptr;
    FnSdBusMessageRead pSdBusMessageRead = nullptr;

    bool ensureSdBusLoaded(QString *error)
    {
        const QMutexLocker lock(&g_sdLibMutex);
        if (pSdBusOpenSystem && pSdBusCallMethod && pSdBusMessageRead)
            return true;

        if (!g_sdLib)
        {
            g_sdLib = ::dlopen("libsystemd.so.0", RTLD_LAZY | RTLD_LOCAL);
            if (!g_sdLib)
                g_sdLib = ::dlopen("libsystemd.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (!g_sdLib)
        {
            if (error)
                *error = QObject::tr("libsystemd not found");
            return false;
        }

        pSdBusOpenSystem = reinterpret_cast<FnSdBusOpenSystem>(::dlsym(g_sdLib, "sd_bus_open_system"));
        pSdBusOpenUser = reinterpret_cast<FnSdBusOpenSystem>(::dlsym(g_sdLib, "sd_bus_open_user"));
        pSdBusGetPropertyString = reinterpret_cast<FnSdBusGetPropertyString>(::dlsym(g_sdLib, "sd_bus_get_property_string"));
        pSdBusUnref = reinterpret_cast<FnSdBusUnref>(::dlsym(g_sdLib, "sd_bus_unref"));
        pSdBusCallMethod = reinterpret_cast<FnSdBusCallMethod>(::dlsym(g_sdLib, "sd_bus_call_method"));
        pSdBusMessageNewMethodCall = reinterpret_cast<FnSdBusMessageNewMethodCall>(::dlsym(g_sdLib, "sd_bus_message_new_method_call"));
        pSdBusMessageAppend = reinterpret_cast<FnSdBusMessageAppend>(::dlsym(g_sdLib, "sd_bus_message_append"));
        pSdBusMessageSetAllowInteractiveAuthorization =
            reinterpret_cast<FnSdBusMessageSetAllowInteractiveAuthorization>(
                ::dlsym(g_sdLib, "sd_bus_message_set_allow_interactive_authorization"));
        pSdBusCall = reinterpret_cast<FnSdBusCall>(::dlsym(g_sdLib, "sd_bus_call"));
        pSdBusErrorFree = reinterpret_cast<FnSdBusErrorFree>(::dlsym(g_sdLib, "sd_bus_error_free"));
        pSdBusMessageUnref = reinterpret_cast<FnSdBusMessageUnref>(::dlsym(g_sdLib, "sd_bus_message_unref"));
        pSdBusMessageEnterContainer = reinterpret_cast<FnSdBusMessageEnterContainer>(::dlsym(g_sdLib, "sd_bus_message_enter_container"));
        pSdBusMessageExitContainer = reinterpret_cast<FnSdBusMessageExitContainer>(::dlsym(g_sdLib, "sd_bus_message_exit_container"));
        pSdBusMessageRead = reinterpret_cast<FnSdBusMessageRead>(::dlsym(g_sdLib, "sd_bus_message_read"));

        if (!pSdBusOpenSystem || !pSdBusUnref || !pSdBusCallMethod || !pSdBusMessageUnref
            || !pSdBusMessageEnterContainer || !pSdBusMessageExitContainer || !pSdBusMessageRead)
        {
            if (error)
                *error = QObject::tr("libsystemd missing sd-bus symbols");
            return false;
        }
        if (error)
            error->clear();
        return true;
    }

    int openBus(bool userScope, sd_bus **bus)
    {
        if (userScope)
            return pSdBusOpenUser ? pSdBusOpenUser(bus) : -ENOSYS;
        return pSdBusOpenSystem(bus);
    }

    QString currentUserName()
    {
        const struct passwd *pw = ::getpwuid(::getuid());
        return pw ? QString::fromLocal8Bit(pw->pw_name) : QString::number(::getuid());
    }

    // The account a system service runs as. This takes one call per service, so it is only read again
    // when the state of the service changes.
    QString systemServiceUser(sd_bus *bus, const QString &unit, const QString &state, const char *objectPath)
    {
        struct Entry
        {
            QString state;
            QString user;
        };
        static QMutex mutex;
        static QHash<QString, Entry> cache;

        const QMutexLocker lock(&mutex);
        const auto it = cache.constFind(unit);
        if (it != cache.constEnd() && it->state == state)
            return it->user;

        if (!pSdBusGetPropertyString || !objectPath)
            return {};

        char *value = nullptr;
        const int r = pSdBusGetPropertyString(bus, "org.freedesktop.systemd1", objectPath,
                                              "org.freedesktop.systemd1.Service", "User", nullptr, &value);
        if (r < 0)
            return {};
        QString user = QString::fromUtf8(value ? value : "");
        ::free(value);
        // systemd runs a service without a configured user as root
        if (user.isEmpty())
            user = "root";
        cache.insert(unit, { state, user });
        return user;
    }

    const char *managerMethodForAction(ServiceHelper::UnitAction action)
    {
        switch (action)
        {
            case ServiceHelper::UnitAction::Start:           return "StartUnit";
            case ServiceHelper::UnitAction::Stop:            return "StopUnit";
            case ServiceHelper::UnitAction::Restart:         return "RestartUnit";
            case ServiceHelper::UnitAction::Reload:          return "ReloadUnit";
            case ServiceHelper::UnitAction::TryRestart:      return "TryRestartUnit";
            case ServiceHelper::UnitAction::ReloadOrRestart: return "ReloadOrRestartUnit";
        }
        return nullptr;
    }

    QString systemctlVerbForAction(ServiceHelper::UnitAction action)
    {
        switch (action)
        {
            case ServiceHelper::UnitAction::Start:           return "start";
            case ServiceHelper::UnitAction::Stop:            return "stop";
            case ServiceHelper::UnitAction::Restart:         return "restart";
            case ServiceHelper::UnitAction::Reload:          return "reload";
            case ServiceHelper::UnitAction::TryRestart:      return "try-restart";
            case ServiceHelper::UnitAction::ReloadOrRestart: return "reload-or-restart";
        }
        return {};
    }
} // namespace

bool ServiceHelper::IsSystemdAvailable(QString *reason)
{
    const QString exe = QStandardPaths::findExecutable("systemctl");
    if (exe.isEmpty())
    {
        if (reason)
            *reason = QObject::tr("systemctl not found");
        return false;
    }

    if (!QFileInfo::exists("/run/systemd/system"))
    {
        if (reason)
            *reason = QObject::tr("systemd runtime directory not present");
        return false;
    }

    if (reason)
        reason->clear();
    return true;
}

bool ServiceHelper::RunSystemctl(const QStringList &args,
                                 QString          &stdoutText,
                                 QString          &stderrText,
                                 int              &exitCode,
                                 int               timeoutMs)
{
    stdoutText.clear();
    stderrText.clear();
    exitCode = -1;

    const QString exe = QStandardPaths::findExecutable("systemctl");
    if (exe.isEmpty())
    {
        stderrText = QObject::tr("systemctl not found");
        return false;
    }

    QProcess p;
    p.start(exe, args);
    if (!p.waitForStarted(500))
    {
        stderrText = QObject::tr("Failed to start systemctl");
        return false;
    }

    if (!p.waitForFinished(timeoutMs))
    {
        p.kill();
        p.waitForFinished(200);
        stderrText = QObject::tr("systemctl timed out");
        return false;
    }

    stdoutText = QString::fromUtf8(p.readAllStandardOutput());
    stderrText = QString::fromUtf8(p.readAllStandardError());
    exitCode = p.exitCode();
    return p.exitStatus() == QProcess::NormalExit;
}

bool ServiceHelper::ListServicesViaSystemdDbus(QList<ServiceRecord> &records, bool userScope, QString *error)
{
    records.clear();

    QString loadErr;
    if (!ensureSdBusLoaded(&loadErr))
    {
        if (error)
            *error = loadErr;
        return false;
    }

    sd_bus *bus = nullptr;
    sd_bus_message *reply = nullptr;

    const QString ownUser = userScope ? currentUserName() : QString();

    int r = openBus(userScope, &bus);
    if (r < 0 || !bus)
    {
        if (error)
            *error = QObject::tr("sd-bus open failed (%1)").arg(r);
        return false;
    }

    r = pSdBusCallMethod(bus,
                         "org.freedesktop.systemd1",
                         "/org/freedesktop/systemd1",
                         "org.freedesktop.systemd1.Manager",
                         "ListUnits",
                         nullptr,
                         &reply,
                         nullptr);
    if (r < 0 || !reply)
    {
        if (error)
            *error = QObject::tr("sd-bus ListUnits call failed (%1)").arg(r);
        if (reply)
            pSdBusMessageUnref(reply);
        pSdBusUnref(bus);
        return false;
    }

    r = pSdBusMessageEnterContainer(reply, 'a', "(ssssssouso)");
    if (r < 0)
    {
        if (error)
            *error = QObject::tr("sd-bus decode failed (%1)").arg(r);
        pSdBusMessageUnref(reply);
        pSdBusUnref(bus);
        return false;
    }

    QList<QPair<int, QByteArray>> pending;
    while ((r = pSdBusMessageEnterContainer(reply, 'r', "ssssssouso")) > 0)
    {
        const char *unit = nullptr;
        const char *description = nullptr;
        const char *loadState = nullptr;
        const char *activeState = nullptr;
        const char *subState = nullptr;
        const char *following = nullptr;
        const char *objectPath = nullptr;
        unsigned int jobId = 0;
        const char *jobType = nullptr;
        const char *jobPath = nullptr;

        const int rr = pSdBusMessageRead(reply, "ssssssouso",
                                         &unit,
                                         &description,
                                         &loadState,
                                         &activeState,
                                         &subState,
                                         &following,
                                         &objectPath,
                                         &jobId,
                                         &jobType,
                                         &jobPath);
        const int er = pSdBusMessageExitContainer(reply); // row
        Q_UNUSED(following);
        Q_UNUSED(jobId);
        Q_UNUSED(jobType);
        Q_UNUSED(jobPath);

        if (rr < 0 || er < 0)
        {
            if (error)
                *error = QObject::tr("sd-bus read row failed (%1/%2)").arg(rr).arg(er);
            pSdBusMessageExitContainer(reply); // array (best effort)
            pSdBusMessageUnref(reply);
            pSdBusUnref(bus);
            return false;
        }

        const QString unitName = QString::fromUtf8(unit ? unit : "");
        if (!unitName.endsWith(".service"))
            continue;

        ServiceRecord rec;
        rec.unit = unitName;
        rec.description = QString::fromUtf8(description ? description : "");
        rec.loadState = QString::fromLatin1(loadState ? loadState : "");
        rec.activeState = QString::fromLatin1(activeState ? activeState : "");
        rec.subState = QString::fromLatin1(subState ? subState : "");
        if (userScope)
            rec.user = ownUser;
        else if (rec.loadState == "loaded")
            pending.append({ static_cast<int>(records.size()), QByteArray(objectPath ? objectPath : "") });
        records.append(rec);
    }

    pSdBusMessageExitContainer(reply); // array
    pSdBusMessageUnref(reply);

    if (r >= 0)
    {
        for (const auto &p : pending)
        {
            ServiceRecord &rec = records[p.first];
            rec.user = systemServiceUser(bus, rec.unit, rec.activeState + '/' + rec.subState, p.second.constData());
        }
    }
    pSdBusUnref(bus);

    if (r < 0)
    {
        if (error)
            *error = QObject::tr("sd-bus iteration failed (%1)").arg(r);
        return false;
    }

    if (error)
        error->clear();
    return true;
}

bool ServiceHelper::ManageUnit(const QString &unit, UnitAction action, bool userScope, QString *error)
{
    if (error)
        error->clear();

    QString reason;
    if (!IsSystemdAvailable(&reason))
    {
        if (error)
            *error = reason;
        return false;
    }

    const char *method = managerMethodForAction(action);
    if (!method || unit.isEmpty())
    {
        if (error)
            *error = QObject::tr("Invalid service action");
        return false;
    }

    LOG_DEBUG(QString("Managing service %1 via preferred sd-bus method %2").arg(unit, QString::fromLatin1(method)));

    QString loadErr;
    if (ensureSdBusLoaded(&loadErr))
    {
        sd_bus *bus = nullptr;
        sd_bus_message *message = nullptr;
        sd_bus_message *reply = nullptr;
        const int openResult = openBus(userScope, &bus);
        if (openResult >= 0 && bus)
        {
            int callResult = -1;
            bool callSent = false;
            sd_bus_error callError { nullptr, nullptr, 0 };
            if (pSdBusMessageNewMethodCall && pSdBusMessageAppend && pSdBusMessageSetAllowInteractiveAuthorization && pSdBusCall)
            {
                const QByteArray unitUtf8 = unit.toUtf8();
                const int newMsgResult = pSdBusMessageNewMethodCall(bus,
                                                                    &message,
                                                                    "org.freedesktop.systemd1",
                                                                    "/org/freedesktop/systemd1",
                                                                    "org.freedesktop.systemd1.Manager",
                                                                    method);
                if (newMsgResult >= 0 && message)
                {
                    const int appendResult = pSdBusMessageAppend(message, "ss", unitUtf8.constData(), "replace");
                    const int authResult = (appendResult >= 0)
                                           ? pSdBusMessageSetAllowInteractiveAuthorization(message, 1)
                                           : appendResult;
                    callSent = (authResult >= 0);
                    callResult = callSent
                                 ? pSdBusCall(bus, message, MANAGE_TIMEOUT_USEC, &callError, &reply)
                                 : authResult;
                } else
                {
                    callResult = newMsgResult;
                }
            } else
            {
                if (error)
                    *error = QObject::tr("libsystemd missing interactive sd-bus symbols");
                LOG_DEBUG(QString("Interactive sd-bus symbols unavailable for %1, falling back to systemctl").arg(unit));
            }

            if (message)
                pSdBusMessageUnref(message);
            if (reply)
                pSdBusMessageUnref(reply);
            pSdBusUnref(bus);

            const QString callMessage = callError.message ? QString::fromUtf8(callError.message)
                                                          : QString::fromLocal8Bit(strerror(qAbs(callResult)));
            if (pSdBusErrorFree)
                pSdBusErrorFree(&callError);

            if (callResult >= 0)
            {
                LOG_DEBUG(QString("Managed service %1 via sd-bus method %2").arg(unit, QString::fromLatin1(method)));
                return true;
            }

            // systemd did answer. Trying again with systemctl would only ask for the password a second time.
            if (callSent)
            {
                if (error)
                    *error = callMessage;
                LOG_DEBUG(QString("sd-bus method %1 for %2 failed: %3").arg(QString::fromLatin1(method), unit, callMessage));
                return false;
            }

            if (error)
                *error = QObject::tr("systemd D-Bus call %1 for %2 failed (%3)").arg(QString::fromLatin1(method), unit, QString::number(callResult));
            LOG_DEBUG(QString("sd-bus management for %1 failed, falling back to systemctl: %2").arg(unit, error ? *error : QString()));
        } else if (error)
        {
            *error = QObject::tr("sd-bus open failed (%1)").arg(openResult);
            LOG_DEBUG(QString("sd-bus open for managing %1 failed, falling back to systemctl: %2").arg(unit, *error));
        }
    } else
    {
        LOG_DEBUG(QString("sd-bus unavailable for managing %1, falling back to systemctl: %2").arg(unit, loadErr));
    }

    QString stdoutText;
    QString stderrText;
    int exitCode = -1;
    const QString verb = systemctlVerbForAction(action);
    QStringList args { verb, unit, "--no-pager" };
    if (userScope)
        args.prepend("--user");
    LOG_DEBUG(QString("Managing service %1 via systemctl fallback: %2").arg(unit, args.join(' ')));
    if (!RunSystemctl(args, stdoutText, stderrText, exitCode, kSystemctlManageTimeoutMs) || exitCode != 0)
    {
        if (error)
        {
            *error = stderrText.trimmed();
            if (error->isEmpty())
                *error = QObject::tr("systemctl %1 %2 failed").arg(verb, unit);
        }
        LOG_DEBUG(QString("systemctl fallback failed for %1: exit=%2 stderr=%3").arg(unit, QString::number(exitCode), stderrText.trimmed()));
        return false;
    }

    LOG_DEBUG(QString("Managed service %1 via systemctl fallback").arg(unit));
    return true;
}
