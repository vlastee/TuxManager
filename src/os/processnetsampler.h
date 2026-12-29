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
#ifndef OS_PROCESSNETSAMPLER_H
#define OS_PROCESSNETSAMPLER_H

#include "process.h"

#include <QElapsedTimer>
#include <QHash>

namespace OS
{
    /// Fills in per-process download and upload rates from the byte counters the kernel keeps for every TCP
    /// socket (sock_diag). Needs no privileges, but only sockets of processes whose /proc/pid/fd can be read
    /// are assigned. The kernel has no such counters for UDP, so QUIC / HTTP3 is not included.
    /// Connections within this computer are ignored. Use from one thread only.
    class ProcessNetSampler
    {
        public:
            ProcessNetSampler() = default;
            ~ProcessNetSampler();
            ProcessNetSampler(const ProcessNetSampler &) = delete;
            ProcessNetSampler &operator=(const ProcessNetSampler &) = delete;

            void Annotate(QList<Process> &processes);

        private:
            struct Socket
            {
                quint64 Inode    { 0 };
                quint64 Received { 0 };
                quint64 Sent     { 0 };
                pid_t   Owner    { 0 };     ///< 0 when not known
                quint64 OwnerStart { 0 };
                int     Lookups  { 0 };     ///< Failed attempts to find the owner
            };

            bool query(int family, QHash<quint64, Socket> &sockets);
            static void findOwners(const QList<Process> &processes, QHash<quint64, Socket> &sockets, const QHash<quint64, quint64> &wanted);

            int                    m_fd { -1 };
            quint32                m_sequence { 0 };
            QHash<quint64, Socket> m_sockets;       ///< Previous sample by socket cookie
            QElapsedTimer          m_timer;         ///< Valid once there is a previous sample
    };
}

#endif // OS_PROCESSNETSAMPLER_H
