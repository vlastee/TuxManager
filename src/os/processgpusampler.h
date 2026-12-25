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

#ifndef OS_PROCESSGPUSAMPLER_H
#define OS_PROCESSGPUSAMPLER_H

#include "process.h"
#include "processdrmsampler.h"

namespace OS
{
    /// Fills in per-process GPU load and GPU memory: NVIDIA through the driver library (NVML), other
    /// GPUs through the kernel (ProcessDrmSampler). With several GPUs the memory is summed and the load
    /// is the one of the busiest GPU. Use from one thread only.
    class ProcessGpuSampler
    {
        public:
            ProcessGpuSampler() = default;
            ~ProcessGpuSampler();
            ProcessGpuSampler(const ProcessGpuSampler &) = delete;
            ProcessGpuSampler &operator=(const ProcessGpuSampler &) = delete;

            void Annotate(QList<Process> &processes);

        private:
            bool load();
            void annotateNvidia(QList<Process> &processes);

            void *m_lib { nullptr };
            bool  m_loadAttempted { false };
            bool  m_initialized { false };
            ProcessDrmSampler m_drm;
    };
}

#endif // OS_PROCESSGPUSAMPLER_H
