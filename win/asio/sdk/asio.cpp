//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Interfaces
// Filename    : common/asio.cpp
// Created by  : Steinberg, 05/1996
// Description : Steinberg Audio Stream I/O API v2.3
// 	ASIO functions entries which translate the ASIO interface to the
//  asiodrvr class methods
//
//-----------------------------------------------------------------------------
// This file is part of a Steinberg SDK. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this distribution
// and at www.steinberg.net/sdklicenses. 
// No part of the SDK, including this file, may be copied, modified, propagated,
// or distributed except according to the terms contained in the LICENSE file.
//-----------------------------------------------------------------------------

#include "asiosys.h" // platform definition first (defines IEEE754_64FLOAT)
#include "asio.h"
#include <cstdio>

#if MAC
#include "asiodrvr.h"

#pragma export on

AsioDriver* theAsioDriver = nullptr;

extern "C" {

int main ()
{
	return 'ASIO';
}

#elif WINDOWS
#include "host/asiodrivers.h"
#include "iasiodrv.h"
#include <windows.h>

IASIO* theAsioDriver = nullptr;
extern AsioDrivers* asioDrivers;

#elif SGI || SUN || BEOS || LINUX
#include "asiodrvr.h"
static AsioDriver* theAsioDriver = nullptr;
#endif

//-----------------------------------------------------------------------------------------------------
ASIOError ASIOInit (ASIODriverInfo* info)
{
	info->driverVersion = 0;
	snprintf (info->name, sizeof (info->name), "%s", "No ASIO Driver");

#if MAC || SGI || SUN || BEOS || LINUX
	if (theAsioDriver)
	{
		delete theAsioDriver;
		theAsioDriver = nullptr;
	}
	theAsioDriver = getDriver ();
	if (!theAsioDriver)
	{
		snprintf (info->errorMessage, sizeof (info->errorMessage), "%s", "No ASIO Driver Error");
		return ASE_NotPresent;
	}
	if (!theAsioDriver->init (info->sysRef))
	{
		theAsioDriver->getErrorMessage (info->errorMessage);
		delete theAsioDriver;
		theAsioDriver = nullptr;
		return ASE_NotPresent;
	}
#else
	if (!theAsioDriver) // must be loaded!
		return ASE_NotPresent;
	
	if (!theAsioDriver->init (info->sysRef))
	{
		theAsioDriver->getErrorMessage (info->errorMessage);
		theAsioDriver = nullptr;
		return ASE_NotPresent;
	}
#endif // !MAC
	snprintf (info->errorMessage, sizeof (info->errorMessage), "%s", "No ASIO Driver Error");
	theAsioDriver->getDriverName (info->name);
	info->driverVersion = theAsioDriver->getDriverVersion ();

	return ASE_OK;
}

//------------------------------------------------------------------------
ASIOError ASIOExit ()
{
	if (theAsioDriver)
	{
#if WINDOWS
		asioDrivers->removeCurrentDriver ();
#else
		delete theAsioDriver;
#endif
	}
	theAsioDriver = nullptr;
	return ASE_OK;
}

//------------------------------------------------------------------------
ASIOError ASIOStart ()
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->start ();
}

//------------------------------------------------------------------------
ASIOError ASIOStop ()
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->stop ();
}

//------------------------------------------------------------------------
ASIOError ASIOGetChannels (ASIOInt32* numInputChannels, ASIOInt32* numOutputChannels)
{
	if (!theAsioDriver)
	{
		*numInputChannels = *numOutputChannels = 0;
		return ASE_NotPresent;
	}
	return theAsioDriver->getChannels (numInputChannels, numOutputChannels);
}

//------------------------------------------------------------------------
ASIOError ASIOGetLatencies (ASIOInt32* inputLatency, ASIOInt32* outputLatency)
{
	if (!theAsioDriver)
	{
		*inputLatency = *outputLatency = 0;
		return ASE_NotPresent;
	}
	return theAsioDriver->getLatencies (inputLatency, outputLatency);
}

//------------------------------------------------------------------------
ASIOError ASIOGetBufferSize (ASIOInt32* minSize, ASIOInt32* maxSize, ASIOInt32* preferredSize, ASIOInt32* granularity)
{
	if (!theAsioDriver)
	{
		*minSize = *maxSize = *preferredSize = *granularity = 0;
		return ASE_NotPresent;
	}
	return theAsioDriver->getBufferSize (minSize, maxSize, preferredSize, granularity);
}

//------------------------------------------------------------------------
ASIOError ASIOCanSampleRate (ASIOSampleRate sampleRate)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->canSampleRate (sampleRate);
}

//------------------------------------------------------------------------
ASIOError ASIOGetSampleRate (ASIOSampleRate* currentRate)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->getSampleRate (currentRate);
}

//------------------------------------------------------------------------
ASIOError ASIOSetSampleRate (ASIOSampleRate sampleRate)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->setSampleRate (sampleRate);
}

//------------------------------------------------------------------------
ASIOError ASIOGetClockSources (ASIOClockSource* clocks, ASIOInt32* numSources)
{
	if (!theAsioDriver)
	{
		*numSources = 0;
		return ASE_NotPresent;
	}
	return theAsioDriver->getClockSources (clocks, numSources);
}

//------------------------------------------------------------------------
ASIOError ASIOSetClockSource (ASIOInt32 reference)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->setClockSource (reference);
}

//------------------------------------------------------------------------
ASIOError ASIOGetSamplePosition (ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->getSamplePosition (sPos, tStamp);
}

//------------------------------------------------------------------------
ASIOError ASIOGetChannelInfo (ASIOChannelInfo* info)
{
	if (!theAsioDriver)
	{
		info->channelGroup = -1;
		info->type = ASIOSTInt16MSB;
		snprintf (info->name, sizeof (info->name), "%s", "None");
		return ASE_NotPresent;
	}
	return theAsioDriver->getChannelInfo (info);
}

//------------------------------------------------------------------------
ASIOError ASIOCreateBuffers (ASIOBufferInfo* bufferInfos, ASIOInt32 numChannels, ASIOInt32 bufferSize,
                             ASIOCallbacks* callbacks)
{
	if (!theAsioDriver)
	{
		ASIOBufferInfo* info = bufferInfos;
		for (ASIOInt32 i = 0; i < numChannels; i++, info++)
			info->buffers[0] = info->buffers[1] = nullptr;
		return ASE_NotPresent;
	}
	return theAsioDriver->createBuffers (bufferInfos, numChannels, bufferSize, callbacks);
}

//------------------------------------------------------------------------
ASIOError ASIODisposeBuffers ()
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->disposeBuffers ();
}

//------------------------------------------------------------------------
ASIOError ASIOControlPanel ()
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->controlPanel ();
}

//------------------------------------------------------------------------
ASIOError ASIOFuture (ASIOInt32 selector, void* opt)
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->future (selector, opt);
}

//------------------------------------------------------------------------
ASIOError ASIOOutputReady ()
{
	if (!theAsioDriver)
		return ASE_NotPresent;
	return theAsioDriver->outputReady ();
}

#if MAC
} // extern "C"
#pragma export off
#endif
//------------------------------------------------------------------------
