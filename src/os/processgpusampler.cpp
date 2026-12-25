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

#include "processgpusampler.h"

#include <QHash>
#include <QVector>

#include <chrono>
#include <cstdint>
#include <dlfcn.h>

using namespace OS;

namespace
{
    using Return = unsigned int;
    using Device = void *;

    constexpr Return NVML_OK = 0;
    constexpr Return NVML_INSUFFICIENT_SIZE = 7;
    constexpr uint64_t NVML_MEMORY_UNKNOWN = ~0ULL;

    // How far back to look for load samples. The driver takes roughly one per second,
    // a shorter window would make busy processes flicker to zero.
    constexpr uint64_t SAMPLE_WINDOW_US = 1500000;

    struct ProcessInfo
    {
        unsigned int pid;
        uint64_t     usedGpuMemory;
        unsigned int gpuInstanceId;
        unsigned int computeInstanceId;
    };

    struct UtilizationSample
    {
        unsigned int pid;
        uint64_t     timeStamp;
        unsigned int smUtil;
        unsigned int memUtil;
        unsigned int encUtil;
        unsigned int decUtil;
    };

    using FnVoid = Return (*)();
    using FnCount = Return (*)(unsigned int *);
    using FnHandle = Return (*)(unsigned int, Device *);
    using FnProcesses = Return (*)(Device, unsigned int *, ProcessInfo *);
    using FnUtilization = Return (*)(Device, UtilizationSample *, unsigned int *, uint64_t);

    FnVoid        pInit = nullptr;
    FnVoid        pShutdown = nullptr;
    FnCount       pCount = nullptr;
    FnHandle      pHandle = nullptr;
    FnProcesses   pGraphics = nullptr;
    FnProcesses   pCompute = nullptr;
    FnUtilization pUtilization = nullptr;

    struct Usage
    {
        double  Percent { 0.0 };
        quint64 MemoryKb { 0 };
    };

    // A process using both graphics and compute is listed twice with the same total, so keep the larger value.
    void collectMemory(Device device, FnProcesses fn, QHash<unsigned int, quint64> &memoryKb)
    {
        if (!fn)
            return;

        unsigned int count = 0;
        const Return probe = fn(device, &count, nullptr);
        if ((probe != NVML_OK && probe != NVML_INSUFFICIENT_SIZE) || count == 0)
            return;

        count += 16; // leave room for processes started in between
        QVector<ProcessInfo> infos(static_cast<int>(count));
        if (fn(device, &count, infos.data()) != NVML_OK)
            return;

        for (unsigned int i = 0; i < count; ++i)
        {
            const ProcessInfo &info = infos.at(static_cast<int>(i));
            const quint64 kb = info.usedGpuMemory == NVML_MEMORY_UNKNOWN ? 0 : info.usedGpuMemory / 1024;
            quint64 &entry = memoryKb[info.pid];
            entry = qMax(entry, kb);
        }
    }

    void collectLoad(Device device, QHash<unsigned int, UtilizationSample> &latest)
    {
        if (!pUtilization)
            return;

        const uint64_t nowUs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        const uint64_t sinceUs = nowUs - SAMPLE_WINDOW_US;

        unsigned int count = 0;
        const Return probe = pUtilization(device, nullptr, &count, sinceUs);
        if ((probe != NVML_OK && probe != NVML_INSUFFICIENT_SIZE) || count == 0)
            return;

        count += 16;
        QVector<UtilizationSample> samples(static_cast<int>(count));
        if (pUtilization(device, samples.data(), &count, sinceUs) != NVML_OK)
            return;

        for (unsigned int i = 0; i < count; ++i)
        {
            const UtilizationSample &sample = samples.at(static_cast<int>(i));
            // The driver may return unused entries and samples older than requested.
            if (sample.pid == 0 || sample.timeStamp < sinceUs || sample.smUtil > 100)
                continue;
            const auto it = latest.constFind(sample.pid);
            if (it == latest.cend() || it.value().timeStamp < sample.timeStamp)
                latest.insert(sample.pid, sample);
        }
    }
}

ProcessGpuSampler::~ProcessGpuSampler()
{
    if (this->m_initialized && pShutdown)
        pShutdown();
    if (this->m_lib)
        ::dlclose(this->m_lib);
}

bool ProcessGpuSampler::load()
{
    if (this->m_loadAttempted)
        return this->m_initialized;
    this->m_loadAttempted = true;

    this->m_lib = ::dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
    if (!this->m_lib)
        return false;

    pInit = reinterpret_cast<FnVoid>(::dlsym(this->m_lib, "nvmlInit_v2"));
    pShutdown = reinterpret_cast<FnVoid>(::dlsym(this->m_lib, "nvmlShutdown"));
    pCount = reinterpret_cast<FnCount>(::dlsym(this->m_lib, "nvmlDeviceGetCount_v2"));
    pHandle = reinterpret_cast<FnHandle>(::dlsym(this->m_lib, "nvmlDeviceGetHandleByIndex_v2"));
    pGraphics = reinterpret_cast<FnProcesses>(::dlsym(this->m_lib, "nvmlDeviceGetGraphicsRunningProcesses_v3"));
    pCompute = reinterpret_cast<FnProcesses>(::dlsym(this->m_lib, "nvmlDeviceGetComputeRunningProcesses_v3"));
    pUtilization = reinterpret_cast<FnUtilization>(::dlsym(this->m_lib, "nvmlDeviceGetProcessUtilization"));

    if (!pInit || !pShutdown || !pCount || !pHandle)
        return false;

    this->m_initialized = pInit() == NVML_OK;
    return this->m_initialized;
}

void ProcessGpuSampler::Annotate(QList<Process> &processes)
{
    this->annotateNvidia(processes);
    this->m_drm.Annotate(processes);
}

void ProcessGpuSampler::annotateNvidia(QList<Process> &processes)
{
    if (!this->load())
        return;

    unsigned int deviceCount = 0;
    if (pCount(&deviceCount) != NVML_OK)
        return;

    QHash<unsigned int, Usage> usage;
    for (unsigned int i = 0; i < deviceCount; ++i)
    {
        Device device = nullptr;
        if (pHandle(i, &device) != NVML_OK || !device)
            continue;

        QHash<unsigned int, quint64> memoryKb;
        collectMemory(device, pGraphics, memoryKb);
        collectMemory(device, pCompute, memoryKb);
        for (auto it = memoryKb.cbegin(); it != memoryKb.cend(); ++it)
            usage[it.key()].MemoryKb += it.value();

        QHash<unsigned int, UtilizationSample> latest;
        collectLoad(device, latest);
        for (auto it = latest.cbegin(); it != latest.cend(); ++it)
        {
            Usage &entry = usage[it.key()];
            entry.Percent = qMax(entry.Percent, static_cast<double>(it.value().smUtil));
        }
    }

    for (Process &proc : processes)
    {
        const auto it = usage.constFind(static_cast<unsigned int>(proc.PID));
        if (it == usage.cend())
            continue;
        proc.UsesGPU = true;
        proc.GPUPercent = it.value().Percent;
        proc.GPUMemoryKb = it.value().MemoryKb;
    }
}
