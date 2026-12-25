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

#include "processdrmsampler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <unistd.h>

using namespace OS;

namespace
{
    // Listing every open file of every process is the expensive part, so only a part of the processes
    // is searched for new GPU handles on each pass. Known handles and new processes are read every time.
    constexpr quint64 SCAN_INTERVAL = 4;

    /// Parses "<number> [unit]", memory without a unit is in bytes.
    quint64 parseNumber(const QByteArray &value, QByteArray *unit = nullptr)
    {
        const int space = static_cast<int>(value.indexOf(' '));
        if (unit)
            *unit = space < 0 ? QByteArray() : value.mid(space + 1).trimmed();
        return (space < 0 ? value : value.left(space)).toULongLong();
    }

    quint64 parseBytes(const QByteArray &value)
    {
        QByteArray unit;
        const quint64 number = parseNumber(value, &unit);
        if (unit == "KiB")
            return number * 1024;
        if (unit == "MiB")
            return number * 1024 * 1024;
        if (unit == "GiB")
            return number * 1024 * 1024 * 1024;
        return number;
    }

    /// True for memory that holds graphics data. Skips small driver internal regions such as gds or doorbell.
    bool isMemoryRegion(const QByteArray &region)
    {
        for (const char *prefix : { "vram", "local", "gtt", "system", "stolen", "memory" })
        {
            if (region.startsWith(prefix))
                return true;
        }
        return false;
    }

    /// Seat managers open the GPU and hand it over to the desktop, the load is not theirs.
    bool isSeatManager(const QString &name)
    {
        return name == QLatin1String("systemd-logind") || name == QLatin1String("elogind")
               || name == QLatin1String("elogind-daemon") || name == QLatin1String("seatd");
    }

    /// Counters may briefly run backwards, which has to be read as no progress.
    quint64 advance(quint64 now, quint64 before)
    {
        return now > before ? now - before : 0;
    }

    /// Load of one client on one engine in percent, since the previous pass.
    double engineLoad(const ProcessDrmSampler::Engine &now, const ProcessDrmSampler::Engine &before, double elapsedNs)
    {
        const double capacity = static_cast<double>(qMax<quint64>(now.Capacity, 1));
        if (now.HasBusyNs)
            return elapsedNs > 0.0 ? static_cast<double>(advance(now.BusyNs, before.BusyNs)) * 100.0 / elapsedNs / capacity : 0.0;

        // Without an earlier total there is nothing to compare with.
        if (!now.HasCycles || before.TotalCycles == 0)
            return 0.0;
        const quint64 total = advance(now.TotalCycles, before.TotalCycles);
        return total > 0 ? static_cast<double>(advance(now.Cycles, before.Cycles)) * 100.0 / static_cast<double>(total) / capacity : 0.0;
    }
}

ProcessDrmSampler::ProcessDrmSampler(const QString &procRoot, const QString &sysRoot)
    : m_procRoot(procRoot)
    , m_sysRoot(sysRoot)
{}

bool ProcessDrmSampler::ParseFdInfo(const QByteArray &data, Client &client)
{
    client = Client();
    QByteArray driver;
    QByteArray device;
    bool hasID = false;
    QHash<QByteArray, quint64> resident;
    QHash<QByteArray, quint64> legacy;    // drm-memory-*, the name used before drm-resident-* existed

    for (const QByteArray &line : data.split('\n'))
    {
        const int colon = static_cast<int>(line.indexOf(':'));
        if (colon < 0 || !line.startsWith("drm-"))
            continue;
        const QByteArray key = line.mid(4, colon - 4);
        const QByteArray value = line.mid(colon + 1).trimmed();

        if (key == "driver")
            driver = value;
        else if (key == "pdev")
            device = value;
        else if (key == "client-id")
            client.ID = value.toULongLong(&hasID);
        else if (key.startsWith("engine-capacity-"))
            client.Engines[QString::fromLatin1(key.mid(16))].Capacity = qMax<quint64>(parseNumber(value), 1);
        else if (key.startsWith("engine-"))
        {
            Engine &engine = client.Engines[QString::fromLatin1(key.mid(7))];
            engine.BusyNs = parseNumber(value);
            engine.HasBusyNs = true;
        } else if (key.startsWith("cycles-"))
            client.Engines[QString::fromLatin1(key.mid(7))].Cycles = parseNumber(value);
        else if (key.startsWith("total-cycles-"))
        {
            Engine &engine = client.Engines[QString::fromLatin1(key.mid(13))];
            engine.TotalCycles = parseNumber(value);
            engine.HasCycles = true;
        } else if (key.startsWith("resident-"))
            resident.insert(key.mid(9), parseBytes(value));
        else if (key.startsWith("memory-"))
            legacy.insert(key.mid(7), parseBytes(value));
    }

    if (driver.isEmpty() || !hasID)
        return false;

    quint64 bytes = 0;
    const QHash<QByteArray, quint64> &regions = resident.isEmpty() ? legacy : resident;
    for (auto it = regions.cbegin(); it != regions.cend(); ++it)
    {
        if (isMemoryRegion(it.key()))
            bytes += it.value();
    }
    client.MemoryKb = bytes / 1024;
    client.Device = QString::fromLatin1(device.isEmpty() ? driver : device);
    return !driver.startsWith("nvidia"); // NVML already covers the NVIDIA driver
}

bool ProcessDrmSampler::hasSupportedDevice() const
{
    const QDir drm(this->m_sysRoot + QStringLiteral("/class/drm"));
    const QStringList nodes = drm.entryList({ QStringLiteral("renderD*"), QStringLiteral("card?"), QStringLiteral("card??") }, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &node : nodes)
    {
        const QString driver = QFileInfo(QFileInfo(drm.filePath(node + QStringLiteral("/device/driver"))).canonicalFilePath()).fileName();
        if (!driver.isEmpty() && !driver.startsWith(QLatin1String("nvidia")))
            return true;
    }
    return false;
}

QList<int> ProcessDrmSampler::findHandles(pid_t pid) const
{
    QList<int> found;
    const QByteArray path = QFile::encodeName(this->m_procRoot) + '/' + QByteArray::number(static_cast<qlonglong>(pid)) + "/fd";
    DIR *dir = ::opendir(path.constData());
    if (!dir)
        return found;

    // Read the link instead of the file: opening or examining files of other programs could block.
    char target[PATH_MAX];
    while (const dirent *entry = ::readdir(dir))
    {
        if (entry->d_name[0] == '.')
            continue;
        const ssize_t length = ::readlinkat(::dirfd(dir), entry->d_name, target, sizeof(target));
        if (length > 0 && QByteArray::fromRawData(target, static_cast<int>(length)).startsWith("/dev/dri/"))
            found.append(std::atoi(entry->d_name));
    }
    ::closedir(dir);
    return found;
}

void ProcessDrmSampler::Annotate(QList<Process> &processes)
{
    if (!this->hasSupportedDevice())
    {
        this->m_handles.clear();
        this->m_previous.clear();
        this->m_timer.invalidate();
        return;
    }

    const double elapsedNs = this->m_timer.isValid() ? static_cast<double>(this->m_timer.nsecsElapsed()) : 0.0;
    this->m_timer.start();
    ++this->m_pass;

    // A child process inherits the open files of its parent, so the same client can show up in many processes.
    // Count it once, for the process that has been running the longest.
    QHash<QString, Owner> owners;
    QHash<pid_t, Handles> handles;
    for (int i = 0; i < processes.size(); ++i)
    {
        const Process &proc = processes.at(i);
        if (proc.IsKernelThread)
            continue;

        const auto known = this->m_handles.constFind(proc.PID);
        const bool isKnown = known != this->m_handles.cend() && known.value().StartTimeTicks == proc.StartTimeTicks;
        Handles entry;
        entry.StartTimeTicks = proc.StartTimeTicks;
        if (isKnown && (static_cast<quint64>(proc.PID) + this->m_pass) % SCAN_INTERVAL != 0)
            entry.FDs = known.value().FDs;
        else
            entry.FDs = this->findHandles(proc.PID);

        for (const int fd : std::as_const(entry.FDs))
        {
            QFile file(this->m_procRoot + QStringLiteral("/%1/fdinfo/%2").arg(proc.PID).arg(fd));
            Client client;
            if (!file.open(QIODevice::ReadOnly) || !ParseFdInfo(file.readAll(), client))
                continue;

            const QString key = client.Device + QLatin1Char('/') + QString::number(client.ID);
            const bool seatManager = isSeatManager(proc.Name);
            const auto owner = owners.constFind(key);
            if (owner != owners.cend())
            {
                const Process &other = processes.at(owner.value().Index);
                const bool older = proc.StartTimeTicks != other.StartTimeTicks ? proc.StartTimeTicks < other.StartTimeTicks : proc.PID < other.PID;
                if (owner.value().IsSeatManager == seatManager ? !older : seatManager)
                    continue;
            }
            Owner candidate;
            candidate.Index = i;
            candidate.IsSeatManager = seatManager;
            candidate.Data = client;
            owners.insert(key, candidate);
        }
        handles.insert(proc.PID, entry);
    }
    this->m_handles = handles;

    // Process index -> "device/engine" -> load. The load of a process is its busiest engine.
    QHash<int, QHash<QString, double>> loads;
    QHash<QString, Client> current;
    for (auto it = owners.begin(); it != owners.end(); ++it)
    {
        Client &client = it.value().Data;
        const auto previous = this->m_previous.constFind(it.key());
        if (previous != this->m_previous.cend())
        {
            for (auto engine = client.Engines.begin(); engine != client.Engines.end(); ++engine)
            {
                // Drivers may leave out engines that were never used, a missing one starts from zero.
                const Engine before = previous.value().Engines.value(engine.key());
                loads[it.value().Index][client.Device + QLatin1Char('/') + engine.key()] += engineLoad(engine.value(), before, elapsedNs);
                engine.value().BusyNs = qMax(engine.value().BusyNs, before.BusyNs);
                engine.value().Cycles = qMax(engine.value().Cycles, before.Cycles);
                engine.value().TotalCycles = qMax(engine.value().TotalCycles, before.TotalCycles);
            }
        }

        Process &proc = processes[it.value().Index];
        proc.UsesGPU = true;
        proc.GPUMemoryKb += client.MemoryKb;
        current.insert(it.key(), client);
    }
    this->m_previous = current;

    for (auto it = loads.cbegin(); it != loads.cend(); ++it)
    {
        Process &proc = processes[it.key()];
        for (const double load : it.value())
            proc.GPUPercent = qMax(proc.GPUPercent, qMin(load, 100.0));
    }
}
