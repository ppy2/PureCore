// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <windows.h>
#include "purecore_abi.h"

// Transport abstraction: WinUsbPcDevice (real device over WinUSB) or a
// simulated device used by the Wine test harness (MockPcDevice).
class PcDevice {
public:
    virtual ~PcDevice() {}
    virtual bool Open(char *err, size_t errLen) = 0;
    virtual void Close() = 0;
    virtual bool GetCaps(PURECORE_CAPS *caps, char *err, size_t errLen) = 0;
    virtual bool OpenStream(const PURECORE_OPEN &open, char *err, size_t errLen) = 0;
    virtual bool Write(const void *data, ULONG bytes, PURECORE_WRITE_RESULT &result,
                       char *err, size_t errLen) = 0;
    virtual void StopStream() = 0;
    virtual bool GetStatus(PURECORE_STATUS &status) = 0;
    virtual bool WaitPlayed(ULONG64 target, ULONG timeoutMs, PURECORE_STATUS &status) = 0;
    /* Desired device-side buffered frames (for adaptive flow control). */
    virtual void SetTargetFill(ULONG frames) { (void)frames; }
};

PcDevice *CreatePcDevice();
