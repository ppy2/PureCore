//------------------------------------------------------------------------
// Project     : ASIO SDK
//
// Category    : Helpers
// Filename    : common/register.cpp
// Created by  : Steinberg, 05/1996
// Description : Steinberg Audio Stream I/O Helpers
//
//-----------------------------------------------------------------------------
// This file is part of a Steinberg SDK. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this distribution
// and at www.steinberg.net/sdklicenses. 
// No part of the SDK, including this file, may be copied, modified, propagated,
// or distributed except according to the terms contained in the LICENSE file.
//-----------------------------------------------------------------------------

#include <windows.h>
#include <cstdio>

typedef struct keylist
{
	HKEY mainKey;
	HKEY subKey;
	char* keyname;
	struct keylist* next;
} KEYLIST, *LPKEYLIST;

#define CLSID_STRING_LEN			100
#define MAX_PATH_LEN				360

#define DEV_ERR_SELFREG				-100
#define ERRSREG_MODULE_NOT_FOUND	DEV_ERR_SELFREG-1
#define ERRSREG_MODPATH_NOT_FOUND	DEV_ERR_SELFREG-2
#define ERRSREG_STRING_FROM_CLSID	DEV_ERR_SELFREG-3
#define ERRSREG_CHAR_TO_MULTIBYTE	DEV_ERR_SELFREG-4

#define SZREGSTR_DESCRIPTION		"Description"
#define SZREGSTR_CLSID				"CLSID"
#define SZREGSTR_INPROCSERVER32		"InprocServer32"
#define SZREGSTR_THREADINGMODEL		"ThreadingModel"
#define SZREGSTR_SOFTWARE			"SOFTWARE"
#define SZREGSTR_ASIO				"ASIO"

LONG RegisterAsioDriver (CLSID, char*, char*, char*, char*);
LONG UnregisterAsioDriver (CLSID, char*, char*);

static LONG findRegPath (HKEY, char*);
static LONG createRegPath (HKEY, char*, char*);
static LONG createRegStringValue (HKEY, char*, char*, char*);
static LONG getRegString (HKEY, char*, char*, LPVOID, DWORD);
static LPKEYLIST findAllSubKeys (HKEY, HKEY, DWORD, char*, LPKEYLIST);
static LONG deleteRegPath (HKEY, char*, char*);

static char subkeybuf[MAX_PATH_LEN];

//------------------------------------------------------------------------
// Global Functions
//------------------------------------------------------------------------

//------------------------------------------------------------------------
LONG RegisterAsioDriver (CLSID clsid, char* szdllname, char* szregname, char* szasiodesc,
                         char* szthreadmodel)
{
	HMODULE hMod;
	char szDLLPath[MAX_PATH_LEN];
	char szModuleName[MAX_PATH_LEN];
	char szregpath[MAX_PATH_LEN];
	char szclsid[CLSID_STRING_LEN];
	LPOLESTR wszCLSID = nullptr;
	BOOL newregentry = FALSE;

	hMod = GetModuleHandle (szdllname);
	if (!hMod)
		return ERRSREG_MODULE_NOT_FOUND;

	szModuleName[0] = 0;
	GetModuleFileName (hMod, szModuleName, MAX_PATH_LEN);
	if (!szModuleName[0])
		return ERRSREG_MODPATH_NOT_FOUND;
	CharLower ((LPTSTR)szModuleName);

	LONG rc = (LONG)StringFromCLSID (clsid, &wszCLSID);
	if (rc != S_OK)
		return ERRSREG_STRING_FROM_CLSID;

	const int rcW = WideCharToMultiByte (CP_ACP, 0, wszCLSID, -1, szclsid, CLSID_STRING_LEN, nullptr, nullptr);
	CoTaskMemFree (wszCLSID);
	if (!rcW)
		return ERRSREG_CHAR_TO_MULTIBYTE;

	snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_CLSID, szclsid);
	rc = findRegPath (HKEY_CLASSES_ROOT, szregpath);
	if (rc)
	{
		snprintf (szregpath, sizeof (szregpath), "%s\\%s\\%s", SZREGSTR_CLSID,
				szclsid, SZREGSTR_INPROCSERVER32);
		if (getRegString (HKEY_CLASSES_ROOT, szregpath, nullptr, (LPVOID)szDLLPath, MAX_PATH_LEN) == 0)
		{
			CharLower ((LPTSTR)szDLLPath);
			rc = (LONG)strcmp (szDLLPath, szModuleName);
			if (rc)
			{
				// delete old reg entry
				snprintf (szregpath, sizeof (szregpath), "%s", SZREGSTR_CLSID);
				deleteRegPath (HKEY_CLASSES_ROOT, szregpath, szclsid);
				newregentry = TRUE;
			}
		}
		else
		{
			newregentry = TRUE;
		}
	}
	else
	{
		newregentry = TRUE;
	}

	if (newregentry)
	{
		// HKEY_CLASSES_ROOT\CLSID\{...}
		snprintf (szregpath, sizeof (szregpath), "%s", SZREGSTR_CLSID);
		createRegPath (HKEY_CLASSES_ROOT, szregpath, szclsid);

		// HKEY_CLASSES_ROOT\CLSID\{...} -> Description
		snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_CLSID, szclsid);
		createRegStringValue (HKEY_CLASSES_ROOT, szregpath, nullptr, szasiodesc);
		
		// HKEY_CLASSES_ROOT\CLSID\InProcServer32
		snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_CLSID, szclsid);
		createRegPath (HKEY_CLASSES_ROOT, szregpath, SZREGSTR_INPROCSERVER32);
		
		// HKEY_CLASSES_ROOT\CLSID\InProcServer32 -> DLL path
		snprintf (szregpath, sizeof (szregpath), "%s\\%s\\%s", SZREGSTR_CLSID, szclsid, SZREGSTR_INPROCSERVER32);
		createRegStringValue (HKEY_CLASSES_ROOT, szregpath, nullptr, szModuleName);
		
		// HKEY_CLASSES_ROOT\CLSID\InProcServer32 -> ThreadingModel
		createRegStringValue (HKEY_CLASSES_ROOT, szregpath, SZREGSTR_THREADINGMODEL, szthreadmodel);
	}

	// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO
	snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO);
	rc = findRegPath (HKEY_LOCAL_MACHINE, szregpath);
	if (rc)
	{
		snprintf (szregpath, sizeof (szregpath), "%s\\%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO, szregname);
		rc = findRegPath (HKEY_LOCAL_MACHINE, szregpath);
		if (rc)
		{
			snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO);
			deleteRegPath (HKEY_LOCAL_MACHINE, szregpath, szregname);
		}
	}
	else
	{
		// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO
		snprintf (szregpath, sizeof (szregpath), "%s", SZREGSTR_SOFTWARE);
		createRegPath (HKEY_LOCAL_MACHINE, szregpath, SZREGSTR_ASIO);
	}

	// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO\<szregname>
	snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO);
	createRegPath (HKEY_LOCAL_MACHINE, szregpath, szregname);

	// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO\<szregname> -> CLSID
	// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO\<szregname> -> Description
	snprintf (szregpath, sizeof (szregpath), "%s\\%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO, szregname);
	createRegStringValue (HKEY_LOCAL_MACHINE, szregpath, SZREGSTR_CLSID, szclsid);
	createRegStringValue (HKEY_LOCAL_MACHINE, szregpath, SZREGSTR_DESCRIPTION, szasiodesc);

	return 0;
}

//------------------------------------------------------------------------
LONG UnregisterAsioDriver (CLSID clsid, char* szdllname, char* szregname)
{
	LONG rc;
	HMODULE hMod;
	char szregpath[MAX_PATH_LEN];
	char szModuleName[MAX_PATH_LEN];
	char szclsid[CLSID_STRING_LEN];
	LPOLESTR wszCLSID = nullptr;

	hMod = GetModuleHandle (szdllname);
	if (!hMod)
		return ERRSREG_MODULE_NOT_FOUND;
	szModuleName[0] = 0;
	GetModuleFileName (hMod, szModuleName, MAX_PATH_LEN);
	if (!szModuleName[0])
		return ERRSREG_MODPATH_NOT_FOUND;
	CharLower ((LPTSTR)szModuleName);

	rc = (LONG)StringFromCLSID (clsid, &wszCLSID);
	if (rc != S_OK)
		return ERRSREG_STRING_FROM_CLSID;
	rc = (LONG)WideCharToMultiByte (CP_ACP, 0, (LPWSTR)wszCLSID, -1, szclsid, CLSID_STRING_LEN,
									nullptr, nullptr);
	CoTaskMemFree (wszCLSID);
	if (!rc)
		return ERRSREG_CHAR_TO_MULTIBYTE;

	snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_CLSID, szclsid);
	rc = findRegPath (HKEY_CLASSES_ROOT, szregpath);
	if (rc)
	{
		// delete old reg entry
		snprintf (szregpath, sizeof (szregpath), "%s", SZREGSTR_CLSID);
		deleteRegPath (HKEY_CLASSES_ROOT, szregpath, szclsid);
	}

	// HKEY_LOCAL_MACHINE\SOFTWARE\ASIO
	snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO);
	rc = findRegPath (HKEY_LOCAL_MACHINE, szregpath);
	if (rc)
	{
		snprintf (szregpath, sizeof (szregpath), "%s\\%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO, szregname);
		rc = findRegPath (HKEY_LOCAL_MACHINE, szregpath);
		if (rc)
		{
			snprintf (szregpath, sizeof (szregpath), "%s\\%s", SZREGSTR_SOFTWARE, SZREGSTR_ASIO);
			deleteRegPath (HKEY_LOCAL_MACHINE, szregpath, szregname);
		}
	}

	return 0;
}

//------------------------------------------------------------------------
// Local Functions
//------------------------------------------------------------------------

//------------------------------------------------------------------------
static LONG findRegPath (HKEY mainkey, char* szregpath)
{
	HKEY hkey;
	LONG cr, rc = -1;

	if (szregpath)
	{
		if ((cr = RegOpenKey (mainkey, szregpath, &hkey)) == ERROR_SUCCESS)
		{
			RegCloseKey (hkey);
			rc = 1;
		}
		else
			rc = 0;
	}

	return rc;
}

//------------------------------------------------------------------------
static LONG createRegPath (HKEY mainkey, char* szregpath, char* sznewpath)
{
	HKEY hkey, hksub;
	LONG cr, rc = -1;
	char newregpath[MAX_PATH_LEN];

	snprintf (newregpath, sizeof (newregpath), "%s\\%s", szregpath, sznewpath);
	if (!(cr = findRegPath (mainkey, newregpath)))
	{
		if ((cr = RegOpenKey (mainkey, szregpath, &hkey)) == ERROR_SUCCESS)
		{
			if ((cr = RegCreateKey (hkey, sznewpath, &hksub)) == ERROR_SUCCESS)
			{
				RegCloseKey (hksub);
				rc = 0;
			}
			RegCloseKey (hkey);
		}
	}
	else if (cr > 0)
		rc = 0;

	return rc;
}

//------------------------------------------------------------------------
static LONG createRegStringValue (HKEY mainkey, char* szregpath, char* valname, char* szvalstr)
{
	LONG cr, rc = -1;
	HKEY hkey;

	if (szregpath)
	{
		if ((cr = RegOpenKey (mainkey, szregpath, &hkey)) == ERROR_SUCCESS)
		{
			cr = RegSetValueEx (hkey, (LPCTSTR)valname, 0, REG_SZ, (const BYTE*)szvalstr,
								static_cast<DWORD> (strlen (szvalstr) + 1)); // +1 for '\0'
			RegCloseKey (hkey);
			if (cr == ERROR_SUCCESS)
				rc = 0;
		}
	}

	return rc;
}

//------------------------------------------------------------------------
static LONG getRegString (HKEY mainkey, char* szregpath, char* valname, LPVOID pval, DWORD vsize)
{
	HKEY hkey;
	LONG cr, rc = -1;
	DWORD hsize, htype;

	if (szregpath)
	{
		if ((cr = RegOpenKey (mainkey, szregpath, &hkey)) == ERROR_SUCCESS)
		{
			cr = RegQueryValueEx (hkey, valname, nullptr, &htype, nullptr, &hsize);
			if (cr == ERROR_SUCCESS)
			{
				if (hsize <= vsize)
				{
					cr = RegQueryValueEx (hkey, valname, nullptr, &htype, (LPBYTE)pval, &hsize);
					if (cr == ERROR_SUCCESS)
						rc = 0;
				}
			}
			RegCloseKey (hkey);
		}
	}
	return rc;
}

//------------------------------------------------------------------------
static LPKEYLIST findAllSubKeys (HKEY hkey, HKEY hksub, DWORD index, char* keyname, LPKEYLIST kl)
{
	HKEY hknew = nullptr;
	char* newkey;
	LONG cr;

	if (!hksub)
	{
		cr = RegOpenKeyEx (hkey, (LPCTSTR)keyname, 0, KEY_ALL_ACCESS, &hknew);
		if (cr != ERROR_SUCCESS)
			return kl;
	}
	else
	{
		hknew = hksub;
	}

	cr = RegEnumKey (hknew, index, (LPTSTR)subkeybuf, MAX_PATH_LEN);
	if (cr == ERROR_SUCCESS)
	{
		newkey = new char[strlen (subkeybuf) + 1];
		strcpy_s (newkey, strlen (subkeybuf) + 1, subkeybuf);

		kl = findAllSubKeys (hknew, nullptr, 0, newkey, kl);
		kl = findAllSubKeys (hkey, hknew, index + 1, keyname, kl);

		delete[] newkey;
		return kl;
	}

	if (!kl->next)
	{
		kl->next = new KEYLIST;
		kl = kl->next;
		kl->mainKey = hkey;
		kl->subKey = hknew;
		kl->keyname = keyname;
		kl->next = nullptr;
	}

	return kl;
}

//------------------------------------------------------------------------
static LONG deleteRegPath (HKEY mainkey, char* szregpath, char* szdelpath)
{
	HKEY hkey;
	LONG cr, rc = -1;
	KEYLIST klist;
	LPKEYLIST pkl, k;

	if ((cr = RegOpenKey (mainkey, szregpath, &hkey)) == ERROR_SUCCESS)
	{
		char* keyname = new char[strlen (szdelpath) + 1];
		if (!keyname)
		{
			RegCloseKey (hkey);
			return rc;
		}
		strcpy_s (keyname, strlen (szdelpath) + 1, szdelpath);

		klist.next = nullptr;

		findAllSubKeys (hkey, nullptr, 0, keyname, &klist);

		if (klist.next)
		{
			pkl = klist.next;

			while (pkl)
			{
				RegCloseKey (pkl->subKey);
				cr = RegDeleteKey (pkl->mainKey, pkl->keyname);
				delete[] pkl->keyname;
				k = pkl;
				pkl = pkl->next;
				delete k;
			}
			rc = 0;
		}
		else
		{
			delete[] keyname; // free only when list did not take ownership
		}
		RegCloseKey (hkey);
	}
	return rc;
}
//------------------------------------------------------------------------
