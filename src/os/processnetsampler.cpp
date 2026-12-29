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
#include "processnetsampler.h"

#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

using namespace OS;

namespace
{
    // Kernel TCP states (include/net/tcp_states.h) in which a connection can carry data
    constexpr quint32 DATA_STATES = (1U << 1)    // ESTABLISHED
                                  | (1U << 4)    // FIN_WAIT1
                                  | (1U << 5)    // FIN_WAIT2
                                  | (1U << 8)    // CLOSE_WAIT
                                  | (1U << 9)    // LAST_ACK
                                  | (1U << 11);  // CLOSING

    bool isLocalConnection(const inet_diag_msg &msg)
    {
        const size_t len = msg.idiag_family == AF_INET ? 4 : 16;
        if (std::memcmp(msg.id.idiag_src, msg.id.idiag_dst, len) == 0)
            return true;

        const auto *dst = reinterpret_cast<const unsigned char *>(msg.id.idiag_dst);
        if (msg.idiag_family == AF_INET)
            return dst[0] == 127;

        static const unsigned char V4_MAPPED[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
        if (std::memcmp(dst, V4_MAPPED, sizeof(V4_MAPPED)) == 0)
            return dst[12] == 127;
        return std::memcmp(dst, &in6addr_loopback, 16) == 0;
    }
}

ProcessNetSampler::~ProcessNetSampler()
{
    if (this->m_fd >= 0)
        ::close(this->m_fd);
}

bool ProcessNetSampler::query(int family, QHash<quint64, Socket> &sockets)
{
    if (this->m_fd < 0)
    {
        this->m_fd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_SOCK_DIAG);
        if (this->m_fd < 0)
            return false;
        const timeval timeout { 1, 0 };
        ::setsockopt(this->m_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    }

    struct
    {
        nlmsghdr         Header;
        inet_diag_req_v2 Request;
    } message;
    std::memset(&message, 0, sizeof(message));
    message.Header.nlmsg_len = sizeof(message);
    message.Header.nlmsg_type = SOCK_DIAG_BY_FAMILY;
    message.Header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    message.Header.nlmsg_seq = ++this->m_sequence;
    message.Request.sdiag_family = static_cast<__u8>(family);
    message.Request.sdiag_protocol = IPPROTO_TCP;
    message.Request.idiag_ext = 1 << (INET_DIAG_INFO - 1);
    message.Request.idiag_states = DATA_STATES;

    sockaddr_nl kernel;
    std::memset(&kernel, 0, sizeof(kernel));
    kernel.nl_family = AF_NETLINK;
    if (::sendto(this->m_fd, &message, sizeof(message), 0, reinterpret_cast<sockaddr *>(&kernel), sizeof(kernel)) < 0)
        return false;

    alignas(nlmsghdr) char buffer[32768];
    while (true)
    {
        ssize_t received = ::recv(this->m_fd, buffer, sizeof(buffer), 0);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            return false;

        int left = static_cast<int>(received);
        for (const nlmsghdr *nh = reinterpret_cast<const nlmsghdr *>(buffer); NLMSG_OK(nh, left); nh = NLMSG_NEXT(nh, left))
        {
            if (nh->nlmsg_seq != this->m_sequence)
                continue; // Late answer to a request that timed out
            if (nh->nlmsg_type == NLMSG_DONE)
                return true;
            if (nh->nlmsg_type == NLMSG_ERROR)
                return false;
            if (nh->nlmsg_type != SOCK_DIAG_BY_FAMILY || nh->nlmsg_len < NLMSG_LENGTH(sizeof(inet_diag_msg)))
                continue;

            const auto *msg = static_cast<const inet_diag_msg *>(NLMSG_DATA(nh));
            if (msg->idiag_inode == 0 || isLocalConnection(*msg))
                continue;

            int attrLeft = static_cast<int>(nh->nlmsg_len - NLMSG_LENGTH(sizeof(inet_diag_msg)));
            const auto *first = reinterpret_cast<const rtattr *>(reinterpret_cast<const char *>(msg) + NLMSG_ALIGN(sizeof(inet_diag_msg)));
            for (const rtattr *attr = first; RTA_OK(attr, attrLeft); attr = RTA_NEXT(attr, attrLeft))
            {
                constexpr size_t NEEDED = offsetof(tcp_info, tcpi_bytes_received) + sizeof(tcp_info::tcpi_bytes_received);
                if (attr->rta_type != INET_DIAG_INFO || RTA_PAYLOAD(attr) < NEEDED)
                    continue;

                tcp_info info;
                std::memset(&info, 0, sizeof(info));
                std::memcpy(&info, RTA_DATA(attr), qMin<size_t>(RTA_PAYLOAD(attr), sizeof(info)));

                Socket socket;
                socket.Inode = msg->idiag_inode;
                socket.Received = info.tcpi_bytes_received;
                socket.Sent = info.tcpi_bytes_acked;
                const quint64 cookie = (static_cast<quint64>(msg->id.idiag_cookie[1]) << 32) | msg->id.idiag_cookie[0];
                sockets.insert(cookie, socket);
            }
        }
    }
}

void ProcessNetSampler::findOwners(const QList<Process> &processes, QHash<quint64, Socket> &sockets, const QHash<quint64, quint64> &wanted)
{
    int missing = static_cast<int>(wanted.size());
    for (const Process &proc : processes)
    {
        if (missing == 0)
            return;
        if (proc.IsKernelThread)
            continue;

        const QByteArray path = "/proc/" + QByteArray::number(proc.PID) + "/fd";
        DIR *dir = ::opendir(path.constData());
        if (!dir)
            continue;
        while (const dirent *entry = ::readdir(dir))
        {
            char target[64];
            const ssize_t len = ::readlinkat(::dirfd(dir), entry->d_name, target, sizeof(target) - 1);
            if (len <= 8)
                continue;
            target[len] = '\0';
            if (std::strncmp(target, "socket:[", 8) != 0)
                continue;
            const auto it = wanted.constFind(std::strtoull(target + 8, nullptr, 10));
            if (it == wanted.cend())
                continue;
            // A socket can be shared by several processes, the first one (usually the parent) keeps it
            Socket &socket = sockets[it.value()];
            if (socket.Owner != 0)
                continue;
            socket.Owner = proc.PID;
            socket.OwnerStart = proc.StartTimeTicks;
            socket.Lookups = 0;
            --missing;
        }
        ::closedir(dir);
    }
}

void ProcessNetSampler::Annotate(QList<Process> &processes)
{
    QHash<quint64, Socket> current;
    const bool haveV4 = this->query(AF_INET, current);
    const bool haveV6 = this->query(AF_INET6, current);
    if (!haveV4 && !haveV6)
        return;

    const bool havePrevious = this->m_timer.isValid();
    const qint64 elapsedMs = havePrevious ? this->m_timer.restart() : 0;
    if (!havePrevious)
        this->m_timer.start();

    QHash<pid_t, int> rows;
    rows.reserve(processes.size());
    for (int i = 0; i < processes.size(); ++i)
        rows.insert(processes.at(i).PID, i);

    // Reading every /proc/pid/fd is slow, so it is done only when there is a connection without a known owner
    QHash<quint64, quint64> wanted;
    bool search = false;
    for (auto it = current.begin(); it != current.end(); ++it)
    {
        Socket &socket = it.value();
        const auto old = this->m_sockets.constFind(it.key());
        if (old != this->m_sockets.cend())
        {
            socket.Lookups = old->Lookups;
            const auto row = rows.constFind(old->Owner);
            if (old->Owner != 0 && row != rows.cend() && processes.at(row.value()).StartTimeTicks == old->OwnerStart)
            {
                socket.Owner = old->Owner;
                socket.OwnerStart = old->OwnerStart;
                continue;
            }
        }
        wanted.insert(socket.Inode, it.key());
        // Owners of other users' connections can't be read, don't look for them on every refresh
        if (socket.Lookups < 3 || socket.Lookups % 10 == 0)
            search = true;
        ++socket.Lookups;
    }
    if (search)
        findOwners(processes, current, wanted);

    const double seconds = static_cast<double>(elapsedMs) / 1000.0;
    for (auto it = current.cbegin(); it != current.cend(); ++it)
    {
        const Socket &socket = it.value();
        const auto row = rows.constFind(socket.Owner);
        if (socket.Owner == 0 || row == rows.cend())
            continue;
        Process &proc = processes[row.value()];
        proc.UsesNetwork = true;
        if (seconds <= 0.0)
            continue;

        // A connection missing in the previous sample was opened since, so all its bytes are new
        const auto old = this->m_sockets.constFind(it.key());
        const quint64 received = old != this->m_sockets.cend() ? old->Received : 0;
        const quint64 sent = old != this->m_sockets.cend() ? old->Sent : 0;
        if (socket.Received > received)
            proc.NetDownBps += static_cast<double>(socket.Received - received) / seconds;
        if (socket.Sent > sent)
            proc.NetUpBps += static_cast<double>(socket.Sent - sent) / seconds;
    }

    // Keep the old counters of a family that could not be read, they would look like new connections otherwise
    if (!haveV4 || !haveV6)
    {
        for (auto it = this->m_sockets.cbegin(); it != this->m_sockets.cend(); ++it)
        {
            if (!current.contains(it.key()))
                current.insert(it.key(), it.value());
        }
    }
    this->m_sockets = current;
}
