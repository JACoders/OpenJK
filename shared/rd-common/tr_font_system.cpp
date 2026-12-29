/*
===========================================================================
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Fonts installed on the player's system.

#include "tr_local.h"
#include "rd-common/tr_font_ttf.h"

#ifdef USE_FREETYPE
#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

static const char *g_psExtensions[] = { "ttf", "otf", "ttc" };

#ifdef _WIN32
static bool Font_FindInFolder(const char* psFolder, const char* psName, char* psPath, int iPathSize)
{
	for (size_t i = 0; i < ARRAY_LEN(g_psExtensions); i++)
	{
		Com_sprintf(psPath, iPathSize, "%s\\%s.%s", psFolder, psName, g_psExtensions[i]);
		FILE* pFile = fopen(psPath, "rb");
		if (pFile)
		{
			fclose(pFile);
			return true;
		}
	}
	return false;
}
#else
#define FONT_FOLDER_DEPTH	4	// Linux has a folder for each format and family

static bool Font_IsFileOf(const char* psFile, const char* psName)
{
	const size_t iNameLen = strlen(psName);

	if (Q_stricmpn(psFile, psName, iNameLen) || psFile[iNameLen] != '.')
	{
		return false;
	}
	for (size_t i = 0; i < ARRAY_LEN(g_psExtensions); i++)
	{
		if (!Q_stricmp(psFile + iNameLen + 1, g_psExtensions[i]))
		{
			return true;
		}
	}
	return false;
}

static bool Font_FindInFolder(const char* psFolder, const char* psName, char* psPath, int iPathSize, int iDepth)
{
	DIR*			pDir = opendir(psFolder);
	struct dirent*	pEntry;
	struct stat		info;
	bool			bFound = false;

	if (!pDir)
	{
		return false;
	}
	while (!bFound && (pEntry = readdir(pDir)) != NULL)
	{
		if (pEntry->d_name[0] == '.')
		{
			continue;
		}

		char sPath[MAX_OSPATH];
		Com_sprintf(sPath, sizeof(sPath), "%s/%s", psFolder, pEntry->d_name);
		if (Font_IsFileOf(pEntry->d_name, psName))
		{
			Q_strncpyz(psPath, sPath, iPathSize);
			bFound = true;
		}
		else if (iDepth > 1 && !stat(sPath, &info) && S_ISDIR(info.st_mode))
		{
			bFound = Font_FindInFolder(sPath, psName, psPath, iPathSize, iDepth - 1);
		}
	}
	closedir(pDir);
	return bFound;
}
#endif

// Looks for a font by its file name without the extension, in the player's own
// fonts first. False if there is none.
bool Font_FindSystemFont(const char* psName, char* psPath, int iPathSize)
{
	// {environment variable the path starts with, rest of the path}
	static const char *psFolders[][2] =
	{
#if defined(_WIN32)
		{ "LOCALAPPDATA",	"\\Microsoft\\Windows\\Fonts" },
		{ "WINDIR",			"\\Fonts" },
#elif defined(__APPLE__)
		{ "HOME",	"/Library/Fonts" },
		{ NULL,		"/Library/Fonts" },
		{ NULL,		"/System/Library/Fonts" },
#else
		{ "HOME",	"/.local/share/fonts" },
		{ "HOME",	"/.fonts" },
		{ NULL,		"/usr/local/share/fonts" },
		{ NULL,		"/usr/share/fonts" },
#endif
	};
	char sFolder[MAX_OSPATH];

	if (!psName[0] || strpbrk(psName, "/\\:"))
	{
		return false;	// a name, not a way out of the fonts folder
	}
	for (size_t i = 0; i < ARRAY_LEN(psFolders); i++)
	{
		const char* psStart = psFolders[i][0] ? getenv(psFolders[i][0]) : "";
		if (!psStart)
		{
			continue;
		}
		Com_sprintf(sFolder, sizeof(sFolder), "%s%s", psStart, psFolders[i][1]);
#ifdef _WIN32
		if (Font_FindInFolder(sFolder, psName, psPath, iPathSize))
#else
		if (Font_FindInFolder(sFolder, psName, psPath, iPathSize, FONT_FOLDER_DEPTH))
#endif
		{
			return true;
		}
	}
	return false;
}
#endif // USE_FREETYPE
