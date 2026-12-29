/*
===========================================================================
Copyright (C) 2005 - 2015, ioquake3 contributors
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

#pragma once

#ifdef DEDICATED
#	ifdef _WIN32
#		include <windows.h>
#		define Sys_LoadLibrary(f) (void*)LoadLibrary(f)
#		define Sys_UnloadLibrary(h) FreeLibrary((HMODULE)h)
#		define Sys_LoadFunction(h,fn) (void*)GetProcAddress((HMODULE)h,fn)
#		define Sys_LibraryError() "unknown"
#	else
#	include <dlfcn.h>
#		define Sys_LoadLibrary(f) dlopen(f,RTLD_NOW)
#		define Sys_UnloadLibrary(h) dlclose(h)
#		define Sys_LoadFunction(h,fn) dlsym(h,fn)
#		define Sys_LibraryError() dlerror()
#	endif
#else
#	include <SDL.h>
#	include <SDL_loadso.h>
#	define Sys_LoadLibrary(f) SDL_LoadObject(f)
#	define Sys_UnloadLibrary(h) SDL_UnloadObject(h)
#	define Sys_LoadFunction(h,fn) SDL_LoadFunction(h,fn)
#	define Sys_LibraryError() SDL_GetError()
#endif

#if defined(_WIN32)
// Unicode-safe replacements (implemented in sys_win32.cpp).
// SDL_LoadObject expects UTF-8 paths, but engine paths on Windows are ANSI
// ones, from GetTempPath for example: a Cyrillic user name in %TEMP% used to break VM dll
// loading with "module not found". Convert to UTF-16 ourselves instead.
#undef Sys_LoadLibrary
#undef Sys_LibraryError

#ifdef __cplusplus
extern "C" {
#endif
	void* Sys_Win32_LoadLibrary(const char* name);
	const char* Sys_Win32_LibraryError(void);
#ifdef __cplusplus
}
#endif

#define Sys_LoadLibrary(f)  Sys_Win32_LoadLibrary(f)
#define Sys_LibraryError()  Sys_Win32_LibraryError()
#endif // _WIN32

void * QDECL Sys_LoadDll(const char *name, qboolean useSystemLib);
