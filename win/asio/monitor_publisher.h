// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <windows.h>
#include "purecore_monitor.h"

// Publishes a snapshot into the named shared-memory mapping read by
// PureCoreCPL.exe. The mapping is created lazily and kept for the driver
// object lifetime; failure to open it is non-fatal for audio.
class MonitorPublisher {
public:
    MonitorPublisher() = default;
    ~MonitorPublisher();

    MonitorPublisher(const MonitorPublisher &) = delete;
    MonitorPublisher &operator=(const MonitorPublisher &) = delete;

    void Publish(PURECORE_MONITOR_SNAPSHOT &snapshot);

private:
    bool EnsureMapping();
    void Close();

    HANDLE mapping_ = nullptr;
    PURECORE_MONITOR_SNAPSHOT *view_ = nullptr;
};
