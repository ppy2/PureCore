// SPDX-License-Identifier: GPL-3.0-or-later
#include "monitor_publisher.h"

#include <cstring>

MonitorPublisher::~MonitorPublisher()
{
    Close();
}

void MonitorPublisher::Close()
{
    if (view_) {
        UnmapViewOfFile(view_);
        view_ = nullptr;
    }
    if (mapping_) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
}

bool MonitorPublisher::EnsureMapping()
{
    if (view_) return true;
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                  (DWORD)sizeof(PURECORE_MONITOR_SNAPSHOT),
                                  PURECORE_MONITOR_MAP_NAME);
    if (!mapping_) return false;
    view_ = static_cast<PURECORE_MONITOR_SNAPSHOT *>(
        MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0,
                      sizeof(PURECORE_MONITOR_SNAPSHOT)));
    if (!view_) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
        return false;
    }
    return true;
}

void MonitorPublisher::Publish(PURECORE_MONITOR_SNAPSHOT &snapshot)
{
    if (!EnsureMapping() || !view_) return;

    snapshot.magic = PURECORE_MONITOR_MAGIC;
    snapshot.version = PURECORE_MONITOR_VERSION;
    snapshot.size = (uint32_t)sizeof(PURECORE_MONITOR_SNAPSHOT);

    const uint32_t seq = view_->seq;
    view_->seq = seq + 1u; /* odd: writer active */
    MemoryBarrier();
    std::memcpy(reinterpret_cast<uint8_t *>(view_) + sizeof(view_->seq),
                reinterpret_cast<const uint8_t *>(&snapshot) + sizeof(snapshot.seq),
                sizeof(PURECORE_MONITOR_SNAPSHOT) - sizeof(view_->seq));
    MemoryBarrier();
    view_->seq = seq + 2u; /* even: stable snapshot */
}
