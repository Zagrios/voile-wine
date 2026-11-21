/*
 * Sealed files: files of a game's installation that are encrypted on disk
 *
 * An Xbox PC package keeps its programs sealed on disk, and Windows unseals
 * them as a licensed process reads them. Obelisk does it when the game
 * starts: once the store granted the licence, it writes the plaintext of the
 * sealed files into a folder that lives only as long as the Game session, at
 * the paths they have inside the installation. Wine then opens the plaintext
 * wherever a program names the sealed file: as the game's main image, as a
 * library, when it creates a process from it or reads it itself.
 *
 * The idea is xodus-gaming/wine's, which hands the loader the plaintext as a
 * file descriptor ("ntdll: Support loading from memfd", then its pull request
 * 8). A folder is named here instead, since nothing but the environment
 * reaches the game through the Linux engine's launcher.
 *
 * Pure C on the C library, with no Wine header: a test on the host includes
 * it.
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

#ifndef __WINE_NTDLL_UNIX_SEALED_H
#define __WINE_NTDLL_UNIX_SEALED_H

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

/* A package seals its programs, a few files: a folder that holds more than
 * this is not read further, nor deeper than this. */
#define SEALED_MAX_FILES 1024
#define SEALED_MAX_DEPTH 16

struct sealed_files
{
    char        *sealed;      /* the installation folder, canonical */
    size_t       sealed_len;
    char        *unsealed;    /* the folder of the plaintext, canonical */
    char       **paths;       /* the files it holds, relative to it */
    unsigned int count;       /* none: nothing is sealed */
};

static inline const char *sealed_basename( const char *path )
{
    const char *slash = strrchr( path, '/' );
    return slash ? slash + 1 : path;
}

/* Adds the files of the unsealed folder under relative, itself "" or a path
 * that ends with a slash. Links are not followed. */
static inline void sealed_scan( struct sealed_files *files, const char *relative, int depth )
{
    char path[PATH_MAX], child[PATH_MAX];
    struct dirent *entry;
    struct stat st;
    DIR *dir;

    if (snprintf( path, sizeof(path), "%s/%s", files->unsealed, relative ) >= (int)sizeof(path)) return;
    if (!(dir = opendir( path ))) return;
    while (files->count < SEALED_MAX_FILES && (entry = readdir( dir )))
    {
        if (!strcmp( entry->d_name, "." ) || !strcmp( entry->d_name, ".." )) continue;
        if (snprintf( child, sizeof(child), "%s%s", relative, entry->d_name ) >= (int)sizeof(child)) continue;
        if (snprintf( path, sizeof(path), "%s/%s", files->unsealed, child ) >= (int)sizeof(path)) continue;
        if (lstat( path, &st )) continue;
        if (S_ISDIR( st.st_mode ))
        {
            size_t len = strlen( child );
            if (depth >= SEALED_MAX_DEPTH || len + 2 > sizeof(child)) continue;
            child[len] = '/';
            child[len + 1] = 0;
            sealed_scan( files, child, depth + 1 );
        }
        else if (S_ISREG( st.st_mode ))
        {
            char **paths = realloc( files->paths, (files->count + 1) * sizeof(*paths) );
            if (!paths) break;
            files->paths = paths;
            if (!(paths[files->count] = strdup( child ))) break;
            files->count++;
        }
    }
    closedir( dir );
}

/* Reads which files of the installation folder sealed have their plaintext
 * in the folder unsealed. Either missing, relative or not a folder: none. */
static inline void sealed_load( struct sealed_files *files, const char *sealed, const char *unsealed )
{
    memset( files, 0, sizeof(*files) );
    if (!sealed || sealed[0] != '/' || !unsealed || unsealed[0] != '/') return;
    if (!(files->sealed = realpath( sealed, NULL ))) return;
    if (!(files->unsealed = realpath( unsealed, NULL ))) return;
    files->sealed_len = strlen( files->sealed );
    sealed_scan( files, "", 0 );
}

/* The plaintext that stands for the file a unix name leads to, as a name to
 * free, or NULL for every file that is not sealed. Names are compared
 * without their case, as Wine found the file: whichever way a program spells
 * the name of a sealed file, it is that file. */
static inline char *sealed_lookup( const struct sealed_files *files, const char *unix_name )
{
    char resolved[PATH_MAX], *plain;
    const char *base, *relative;
    unsigned int i;
    size_t len;

    if (!files->count || unix_name[0] != '/') return NULL;

    /* nearly every file Wine opens stops here, on its name alone */
    base = sealed_basename( unix_name );
    for (i = 0; i < files->count; i++) if (!strcasecmp( sealed_basename( files->paths[i] ), base )) break;
    if (i == files->count) return NULL;

    /* Wine's names go through its drive links: the installation is told by where they lead */
    if (!realpath( unix_name, resolved )) return NULL;
    if (strncasecmp( resolved, files->sealed, files->sealed_len ) || resolved[files->sealed_len] != '/') return NULL;
    relative = resolved + files->sealed_len + 1;
    for (i = 0; i < files->count; i++) if (!strcasecmp( files->paths[i], relative )) break;
    if (i == files->count) return NULL;

    len = strlen( files->unsealed ) + strlen( files->paths[i] ) + 2;
    if (!(plain = malloc( len ))) return NULL;
    snprintf( plain, len, "%s/%s", files->unsealed, files->paths[i] );
    return plain;
}

#endif
