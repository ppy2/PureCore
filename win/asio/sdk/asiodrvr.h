//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Interfaces
// Filename    : common/asiodrvr.h
// Created by  : Steinberg, 05/1996
// Description : Steinberg Audio Stream I/O Helpers
//	C++ superclass to implement ASIO functionality.
//	From this, you can derive whatever required
//
//-----------------------------------------------------------------------------
// This file is part of a Steinberg SDK. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this distribution
// and at www.steinberg.net/sdklicenses. 
// No part of the SDK, including this file, may be copied, modified, propagated,
// or distributed except according to the terms contained in the LICENSE file.
//-----------------------------------------------------------------------------

#pragma once

// CPU and OS system we are running on
#include "asiosys.h"
// basic "C" interface
#include "asio.h"

class AsioDriver;
extern AsioDriver* getDriver (); // for generic constructor

#if WINDOWS
#include <windows.h>
#include "common/combase.h"
#include "common/iasiodrv.h"

#define ASIO_OVERRIDE override

//-----------------------------------------------------------------------------
class AsioDriver : public IASIO, public CUnknown
{
public:
	AsioDriver (LPUNKNOWN pUnk, HRESULT* phr);

	DECLARE_IUNKNOWN
	// Factory method
	static CUnknown* CreateInstance (LPUNKNOWN pUnk, HRESULT* phr);
	// IUnknown
	HRESULT STDMETHODCALLTYPE NonDelegatingQueryInterface (REFIID riid, void** ppvObject) override;

#else

#define ASIO_OVERRIDE

//-----------------------------------------------------------------------------
class AsioDriver
{
public:
	AsioDriver () {};
#endif // WINDOWS

	virtual ~AsioDriver () {}

	virtual ASIOBool init (void* sysRef) ASIO_OVERRIDE { return ASIOFalse; }
	/** name: max kASIODriverNameLength (32 bytes incl. terminating zero) */
	virtual void getDriverName (char* name) ASIO_OVERRIDE {}
	virtual ASIOInt32 getDriverVersion () ASIO_OVERRIDE { return 0;	}
	/** string: max kASIOErrorMessageLength (124 bytes incl. terminating zero) */
	virtual void getErrorMessage (char* string) ASIO_OVERRIDE {}

	virtual ASIOError start () ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError stop () ASIO_OVERRIDE { return ASE_NotPresent; }

	virtual ASIOError getChannels (ASIOInt32* numInputChannels, ASIOInt32* numOutputChannels) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError getLatencies (ASIOInt32* inputLatency, ASIOInt32* outputLatency) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError getBufferSize (ASIOInt32* minSize, ASIOInt32* maxSize, ASIOInt32* preferredSize,
	                         ASIOInt32* granularity) ASIO_OVERRIDE { return ASE_NotPresent; }

	virtual ASIOError canSampleRate (ASIOSampleRate sampleRate) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError getSampleRate (ASIOSampleRate* sampleRate) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError setSampleRate (ASIOSampleRate sampleRate) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError getClockSources (ASIOClockSource* clocks, ASIOInt32* numSources) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError setClockSource (ASIOInt32 reference) ASIO_OVERRIDE { return ASE_NotPresent; }

	virtual ASIOError getSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError getChannelInfo (ASIOChannelInfo* info) ASIO_OVERRIDE { return ASE_NotPresent; }

	virtual ASIOError createBuffers (ASIOBufferInfo* bufferInfos, ASIOInt32 numChannels,
	                         ASIOInt32 bufferSize, ASIOCallbacks* callbacks) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError disposeBuffers () ASIO_OVERRIDE { return ASE_NotPresent; }

	virtual ASIOError controlPanel () ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError future (ASIOInt32 selector, void* opt) ASIO_OVERRIDE { return ASE_NotPresent; }
	virtual ASIOError outputReady () ASIO_OVERRIDE { return ASE_NotPresent; }
};

#undef ASIO_OVERRIDE
//-----------------------------------------------------------------------------
