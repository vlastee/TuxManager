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

#ifndef OS_PROCESSDRMSAMPLER_H
#define OS_PROCESSDRMSAMPLER_H

#include "process.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QString>

namespace OS
{
    /// Adds per-process GPU load and GPU memory from the DRM usage statistics of the kernel
    /// (/proc/pid/fdinfo, see Documentation/gpu/drm-usage-stats.rst). Covers AMD (amdgpu), Intel (i915, xe)
    /// and other open drivers that implement them. The kernel only lets a user read their own processes,
    /// root can read all of them. Use from one thread only.
    class ProcessDrmSampler
    {
        public:
            /// Root directories can be changed for testing.
            explicit ProcessDrmSampler(const QString &procRoot = QStringLiteral("/proc"), const QString &sysRoot = QStringLiteral("/sys"));

            /// Adds to values that are already present: memory is summed, load is the busiest GPU.
            void Annotate(QList<Process> &processes);

            /// Counters of one engine, for example "gfx" or "render".
            struct Engine
            {
                quint64 BusyNs { 0 };
                quint64 Cycles { 0 };
                quint64 TotalCycles { 0 };
                quint64 Capacity { 1 };       ///< Number of identical engines behind these counters
                bool    HasBusyNs { false };
                bool    HasCycles { false };
            };

            /// One open GPU handle. Several file descriptors and processes can share the same client.
            struct Client
            {
                QString                Device;    ///< PCI address, or the driver name for GPUs that are not on PCI
                quint64                ID { 0 };
                quint64                MemoryKb { 0 };
                QHash<QString, Engine> Engines;
            };

            static bool ParseFdInfo(const QByteArray &data, Client &client);

        private:
            struct Handles
            {
                quint64    StartTimeTicks { 0 };
                QList<int> FDs;
            };

            struct Owner
            {
                int     Index { -1 };             ///< Index in the process list
                bool    IsSeatManager { false };
                Client  Data;
            };

            bool hasSupportedDevice() const;
            QList<int> findHandles(pid_t pid) const;

            QString                 m_procRoot;
            QString                 m_sysRoot;
            QHash<pid_t, Handles>   m_handles;    ///< GPU file descriptors found by the last scan
            QHash<QString, Client>  m_previous;
            QElapsedTimer           m_timer;
            quint64                 m_pass { 0 };
    };
}

#endif // OS_PROCESSDRMSAMPLER_H
