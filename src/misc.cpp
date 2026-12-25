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

#include "misc.h"
#include "configuration.h"
#include "historybuffer.h"

#include <array>
#include <QObject>
#include <QFile>
#include <QFileInfo>
#include <QtGlobal>

QString Misc::SimplifyTime(int secs)
{
    if (secs < 0)
        secs = 0;

    if (secs > 0 && (secs % 3600) == 0)
    {
        const int hours = secs / 3600;
        return QString::number(hours) + ((hours == 1) ? " hour" : " hours");
    }

    if (secs > 0 && (secs % 60) == 0)
    {
        const int minutes = secs / 60;
        return QString::number(minutes) + ((minutes == 1) ? " minute" : " minutes");
    }

    return QString::number(secs) + ((secs == 1) ? " second" : " seconds");
}

QString Misc::SimplifyTimeMS(int ms)
{
    if (ms < 0)
        ms = 0;

    if (ms > 0 && (ms % 1000) == 0)
        return QString::number(ms / 1000) + " s";

    return QString::number(ms) + " ms";
}

QString Misc::FormatBytesPerSecond(double bytesPerSec)
{
    const double v = (bytesPerSec < 0.0) ? 0.0 : bytesPerSec;

    if (v >= 1024.0 * 1024.0 * 1024.0)
        return QString::number(v / (1024.0 * 1024.0 * 1024.0), 'f', 2) + QObject::tr(" GB/s");

    if (v >= 1024.0 * 1024.0)
        return QString::number(v / (1024.0 * 1024.0), 'f', 1) + QObject::tr(" MB/s");

    if (v >= 1024.0)
        return QString::number(v / 1024.0, 'f', 0) + QObject::tr(" KB/s");

    return QString::number(v, 'f', 0) + QObject::tr(" B/s");
}

QString Misc::FormatBitsPerSecond(double bytesPerSec)
{
    // Network speeds in bits are decimal, a 1 Gb/s link moves 1 000 000 000 bits per second
    const double v = (bytesPerSec < 0.0) ? 0.0 : (bytesPerSec * 8.0);

    if (v >= 1000.0 * 1000.0 * 1000.0)
        return QString::number(v / (1000.0 * 1000.0 * 1000.0), 'f', 2) + QObject::tr(" Gb/s");

    if (v >= 1000.0 * 1000.0)
        return QString::number(v / (1000.0 * 1000.0), 'f', 1) + QObject::tr(" Mb/s");

    if (v >= 1000.0)
        return QString::number(v / 1000.0, 'f', 0) + QObject::tr(" Kb/s");

    return QString::number(v, 'f', 0) + QObject::tr(" b/s");
}

QString Misc::FormatBytes(quint64 bytes, int precision)
{
    static const std::array<const char *, 5> kUnits = { " B", " KB", " MB", " GB", " TB" };

    double value = static_cast<double>(bytes);
    int unitIndex = 0;
    while (value >= 1024.0 && unitIndex < static_cast<int>(kUnits.size()) - 1)
    {
        value /= 1024.0;
        ++unitIndex;
    }

    const int decimals = (unitIndex == 0) ? 0 : qMax(0, precision);
    return QString::number(value, 'f', decimals) + QObject::tr(kUnits[unitIndex]);
}

QString Misc::FormatKiB(quint64 kibibytes, int precision)
{
    return FormatBytes(kibibytes * 1024ULL, precision);
}

QString Misc::FormatMiB(quint64 mebibytes, int precision)
{
    return FormatBytes(mebibytes * 1024ULL * 1024ULL, precision);
}

qint64 Misc::BytesToKiB(quint64 bytes)
{
    return static_cast<qint64>((bytes + 1023ULL) / 1024ULL);
}

quint16 Misc::ReadLe16(const QByteArray &raw, int off)
{
    if (off < 0 || off + 1 >= raw.size())
        return 0;
    const quint16 b0 = static_cast<unsigned char>(raw.at(off));
    const quint16 b1 = static_cast<unsigned char>(raw.at(off + 1));
    return static_cast<quint16>(b0 | (b1 << 8));
}

quint32 Misc::ReadLe32(const QByteArray &raw, int off)
{
    if (off < 0 || off + 3 >= raw.size())
        return 0;
    const quint32 b0 = static_cast<unsigned char>(raw.at(off));
    const quint32 b1 = static_cast<unsigned char>(raw.at(off + 1));
    const quint32 b2 = static_cast<unsigned char>(raw.at(off + 2));
    const quint32 b3 = static_cast<unsigned char>(raw.at(off + 3));
    return static_cast<quint32>(b0 | (b1 << 8) | (b2 << 16) | (b3 << 24));
}

QString Misc::ReadFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QString out = QString::fromUtf8(f.readAll()).trimmed();
    f.close();
    return out;
}

bool Misc::TextContainsAnyToken(const QString &text, const QStringList &tokens)
{
    const QString lower = text.toLower();
    for (const QString &t : tokens)
    {
        if (lower.contains(t))
            return true;
    }
    return false;
}

QString Misc::FileNameFromSymlink(const QString &path)
{
    const QString target = QFileInfo(path).symLinkTarget();
    if (target.isEmpty())
        return {};
    return QFileInfo(target).fileName();
}

void Misc::PushHistories(HistoryBuffer &first, double firstValue, HistoryBuffer &second, double secondValue, double &max, double minMax)
{
    first.Push(firstValue);
    second.Push(secondValue);

    max = minMax;
    const int visible = CFG->GetGraphSampleCount();
    for (const HistoryBuffer *history : { &first, &second })
    {
        for (int i = qMax(0, history->Size() - visible); i < history->Size(); ++i)
            max = qMax(max, history->At(i));
    }
}

QByteArray Misc::UnescapeKernelPath(const QByteArray &path)
{
    QByteArray out;
    out.reserve(path.size());
    for (int i = 0; i < path.size(); ++i)
    {
        if (path.at(i) == '\\' && i + 3 < path.size())
        {
            bool ok = false;
            const int value = path.mid(i + 1, 3).toInt(&ok, 8);
            if (ok && value > 0 && value < 256)
            {
                out.append(static_cast<char>(value));
                i += 3;
                continue;
            }
        }
        out.append(path.at(i));
    }
    return out;
}
