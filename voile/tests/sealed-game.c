/*
 * Plays the part of a game whose program and library are sealed on disk: it
 * runs only if Wine opens their plaintext instead (dlls/ntdll/unix/sealed.h),
 * as its main image, as a library, as a process it creates from its own
 * program and as a file it reads. A Windows program: run.sh builds it, seals
 * it in a folder made for the test and runs it with the Wine it is given.
 *
 * Copyright 2026 Zagrios
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdio.h>
#include <string.h>
#include <windows.h>

#ifdef SEALED_LIBRARY

__declspec(dllexport) int sealed_answer(void)
{
    return 42;
}

#else

static int failures;

#define CHECK( condition ) \
    do { if (!(condition)) { failures++; printf( "%s:%d: %s\n", __FILE__, __LINE__, #condition ); } } while (0)

/* The program's file reads as the image Windows loaded, and has its size. */
static void check_own_file( const char *path )
{
    WIN32_FILE_ATTRIBUTE_DATA attributes = { 0 };
    char head[512] = { 0 };
    DWORD read = 0, size;
    HANDLE file;

    file = CreateFileA( path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL );
    CHECK( file != INVALID_HANDLE_VALUE );
    if (file == INVALID_HANDLE_VALUE) return;
    CHECK( ReadFile( file, head, sizeof(head), &read, NULL ) && read == sizeof(head) );
    CHECK( head[0] == 'M' && head[1] == 'Z' );
    CHECK( !memcmp( head, GetModuleHandleA( NULL ), sizeof(head) ) );
    size = GetFileSize( file, NULL );
    CloseHandle( file );
    /* its attributes are the plaintext's too, whose size the sealed file rounds up to a page */
    CHECK( GetFileAttributesExA( path, GetFileExInfoStandard, &attributes ) && attributes.nFileSizeLow == size );
}

int main( int argc, char **argv )
{
    char path[MAX_PATH], command[MAX_PATH + 16];
    PROCESS_INFORMATION process = { 0 };
    STARTUPINFOA startup = { .cb = sizeof(startup) };
    int (*answer)(void) = NULL;
    DWORD code = ~0u;
    HMODULE library;

    setvbuf( stdout, NULL, _IONBF, 0 );
    CHECK( GetModuleFileNameA( NULL, path, sizeof(path) ) );
    check_own_file( path );

    CHECK( (library = LoadLibraryA( "sealed-game-library.dll" )) != NULL );
    if (library) answer = (void *)GetProcAddress( library, "sealed_answer" );
    CHECK( answer && answer() == 42 );

    if (argc > 1 && !strcmp( argv[1], "child" )) return failures != 0;

    /* a process of its own program, as a game's launcher starts the game */
    snprintf( command, sizeof(command), "\"%s\" child", path );
    CHECK( CreateProcessA( NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process ) );
    if (process.hProcess)
    {
        CHECK( WaitForSingleObject( process.hProcess, 60000 ) == WAIT_OBJECT_0 );
        CHECK( GetExitCodeProcess( process.hProcess, &code ) && !code );
        CloseHandle( process.hProcess );
        CloseHandle( process.hThread );
    }

    if (failures) printf( "%d checks failed\n", failures );
    else printf( "sealed-game: ok\n" );
    return failures != 0;
}

#endif
