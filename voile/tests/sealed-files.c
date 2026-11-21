/*
 * Tests which file Wine opens in place of a sealed one (dlls/ntdll/unix/sealed.h),
 * over an installation and its plaintext folder made for the test.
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

#include <fcntl.h>
#include <unistd.h>

#include "../../dlls/ntdll/unix/sealed.h"

static int failures;

#define CHECK( condition ) \
    do { if (!(condition)) { failures++; fprintf( stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition ); } } while (0)

static char root[PATH_MAX];

static void make_directory( const char *relative )
{
    char path[PATH_MAX];

    snprintf( path, sizeof(path), "%s/%s", root, relative );
    if (mkdir( path, 0700 ))
    {
        perror( path );
        exit( 2 );
    }
}

static void make_file( const char *relative, const char *content )
{
    char path[PATH_MAX];
    int fd;

    snprintf( path, sizeof(path), "%s/%s", root, relative );
    if ((fd = open( path, O_WRONLY | O_CREAT | O_EXCL, 0600 )) == -1 || write( fd, content, strlen( content ) ) < 0)
    {
        perror( path );
        exit( 2 );
    }
    close( fd );
}

/* Whether the name leads to the plaintext at relative, or to none when relative is NULL. */
static int leads_to( const struct sealed_files *files, const char *name, const char *relative )
{
    char expected[PATH_MAX], *plain = sealed_lookup( files, name );
    int same;

    if (!relative) same = !plain;
    else
    {
        snprintf( expected, sizeof(expected), "%s/%s", files->unsealed, relative );
        same = plain && !strcmp( plain, expected );
    }
    if (!same) fprintf( stderr, "%s -> %s\n", name, plain ? plain : "(sealed)" );
    free( plain );
    return same;
}

int main(void)
{
    char template[] = "/tmp/sealed-files-XXXXXX", sealed[PATH_MAX], unsealed[PATH_MAX], name[PATH_MAX], link_path[PATH_MAX];
    struct sealed_files files, none;

    if (!mkdtemp( template ) || !realpath( template, root ))
    {
        perror( "mkdtemp" );
        return 2;
    }
    make_directory( "game" );
    make_directory( "game/Binaries" );
    make_directory( "game/Binaries/Win64" );
    make_file( "game/Binaries/Win64/Game.exe", "sealed" );
    make_file( "game/Binaries/Win64/Engine.dll", "sealed" );
    make_file( "game/Binaries/Win64/Game.pak", "plain already" );
    make_file( "game/Launcher.exe", "plain already" );
    make_directory( "unsealed" );
    make_directory( "unsealed/Binaries" );
    make_directory( "unsealed/Binaries/Win64" );
    make_file( "unsealed/Binaries/Win64/Game.exe", "plaintext" );
    make_file( "unsealed/Binaries/Win64/Engine.dll", "plaintext" );
    make_directory( "elsewhere" );
    make_file( "elsewhere/Game.exe", "another game" );
    /* as Wine's drive links lead to the Mac's root */
    make_directory( "dosdevices" );
    snprintf( link_path, sizeof(link_path), "%s/dosdevices/z:", root );
    if (symlink( "/", link_path ))
    {
        perror( link_path );
        return 2;
    }
    snprintf( sealed, sizeof(sealed), "%s/game", root );
    snprintf( unsealed, sizeof(unsealed), "%s/unsealed", root );

    sealed_load( &files, sealed, unsealed );
    CHECK( files.count == 2 );

    /* a sealed file, named directly and through a drive link */
    snprintf( name, sizeof(name), "%s/game/Binaries/Win64/Game.exe", root );
    CHECK( leads_to( &files, name, "Binaries/Win64/Game.exe" ) );
    snprintf( name, sizeof(name), "%s/dosdevices/z:%s/game/Binaries/Win64/Engine.dll", root, root );
    CHECK( leads_to( &files, name, "Binaries/Win64/Engine.dll" ) );
    snprintf( name, sizeof(name), "%s/game/Binaries/../Binaries/Win64//Game.exe", root );
    CHECK( leads_to( &files, name, "Binaries/Win64/Game.exe" ) );

    /* on a disk that tells no case apart, Wine keeps the case a program wrote */
    snprintf( name, sizeof(name), "%s/GAME/binaries/win64/game.EXE", root );
    if (!access( name, F_OK )) CHECK( leads_to( &files, name, "Binaries/Win64/Game.exe" ) );

    /* the installation's other files, and a file of the same name elsewhere, are themselves */
    snprintf( name, sizeof(name), "%s/game/Binaries/Win64/Game.pak", root );
    CHECK( leads_to( &files, name, NULL ) );
    snprintf( name, sizeof(name), "%s/game/Launcher.exe", root );
    CHECK( leads_to( &files, name, NULL ) );
    snprintf( name, sizeof(name), "%s/elsewhere/Game.exe", root );
    CHECK( leads_to( &files, name, NULL ) );
    /* so is the plaintext, which is not sealed */
    snprintf( name, sizeof(name), "%s/unsealed/Binaries/Win64/Game.exe", root );
    CHECK( leads_to( &files, name, NULL ) );
    /* a file that is not there, and a name relative to a folder Wine has open */
    snprintf( name, sizeof(name), "%s/game/Binaries/Win32/Game.exe", root );
    CHECK( leads_to( &files, name, NULL ) );
    CHECK( leads_to( &files, "Binaries/Win64/Game.exe", NULL ) );

    /* without both folders, nothing is sealed */
    sealed_load( &none, sealed, NULL );
    CHECK( !none.count );
    sealed_load( &none, NULL, unsealed );
    CHECK( !none.count );
    sealed_load( &none, "game", unsealed );
    CHECK( !none.count );
    snprintf( name, sizeof(name), "%s/missing", root );
    sealed_load( &none, sealed, name );
    CHECK( !none.count );
    snprintf( name, sizeof(name), "%s/game/Binaries/Win64/Game.exe", root );
    CHECK( leads_to( &none, name, NULL ) );

    snprintf( name, sizeof(name), "rm -rf '%s'", root );
    if (system( name )) fprintf( stderr, "left %s behind\n", root );
    if (failures) fprintf( stderr, "%d checks failed\n", failures );
    else printf( "sealed-files: ok\n" );
    return failures != 0;
}
