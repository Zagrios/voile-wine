/*
 * Xbox Game runtime Library
 *  The host service, which holds the player's Microsoft session outside Wine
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

#ifndef __WINE_XGAMERUNTIME_HOST_H
#define __WINE_XGAMERUNTIME_HOST_H

/* Loads the unix library the host is reached through. Without it, every
 * request fails as if no host listened. */
void host_init(void);

/* Asks the host for the Microsoft account tickets a title signs in to Xbox
 * with: the player's, for the title's MSA application, and the device's.
 * Both are allocated with malloc. */
HRESULT host_msa_tickets( const char *clientId, BOOLEAN allowUi, BOOLEAN fullTrust, char **userTicket, char **deviceTicket );

#endif
