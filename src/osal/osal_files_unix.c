/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   Mupen64plus-core - osal_files_unix.c                                  *
 *   Mupen64Plus homepage: http://code.google.com/p/mupen64plus/           *
 *   Copyright (C) 2009 Richard Goedeken                                   *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.          *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

/* This file contains the definitions for the unix-specific file handling
 * functions
 */

#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "osal_files.h"

/* global functions */

#ifdef __cplusplus
extern "C"{
#endif

EXPORT int CALL osal_path_exists(const char *path)
{
    struct stat fileinfo;
    return stat(path, &fileinfo) == 0 ? 1 : 0;
}

EXPORT int CALL osal_is_absolute_path(const char* name)
{
    return name != NULL && name[0] == OSAL_DIR_SEPARATOR_CHAR;
}

EXPORT int CALL osal_is_directory(const char * name)
{
    DIR* dir;
    dir = opendir(name);
    if (dir != NULL)
    {
        closedir(dir);
        return 1;
    }
    return 0;
}

EXPORT int CALL osal_mkdirp(const char *dirpath)
{
    char *currpath;
    char *nextslash;
    struct stat fileinfo;
    int rc = 0;

    if (dirpath == NULL || dirpath[0] == 0)
        return 1;

    currpath = strdup(dirpath);
    nextslash = currpath + 1;
    while ((nextslash = strchr(nextslash, '/')) != NULL)
    {
        *nextslash = 0;
        if (stat(currpath, &fileinfo) != 0)
        {
            if (mkdir(currpath, 0700) != 0)
            {
                rc = 1;
                break;
            }
        }
        *nextslash = '/';
        nextslash++;
    }

    if (rc == 0 && stat(currpath, &fileinfo) != 0)
    {
        if (mkdir(currpath, 0700) != 0)
            rc = 1;
    }

    free(currpath);
    return rc;
}

EXPORT void * CALL osal_search_dir_open(const char *_pathname)
{
    return (void *) opendir(_pathname);
}

EXPORT const char * CALL osal_search_dir_read_next(void * dir_handle)
{
    DIR *dir = (DIR *) dir_handle;
    struct dirent *entry;

    entry = readdir(dir);
    if (entry == NULL)
        return NULL;
    return entry->d_name;
}

EXPORT void CALL osal_search_dir_close(void * dir_handle)
{
    closedir((DIR *) dir_handle);
}

#ifdef __cplusplus
}
#endif