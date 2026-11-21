/*
 * Xbox Game runtime Library
 *  The host service, which holds the player's Microsoft session outside Wine
 *
 * A title signs in to Xbox with two Microsoft account tickets, which on
 * Windows come from the account the player signed in to Windows with. Here
 * they come from the host: Obelisk's Game session, or xodus-service. The
 * requests are xodus-service's (https://github.com/xodus-gaming/xodus).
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

#include <libxml/parser.h>
#include "private.h"
#include "host.h"
#include "unixlib.h"

WINE_DEFAULT_DEBUG_CHANNEL(xgameruntime);

/* The frames of xodus-service's protocol, as host_wire.h sends them. */
#define FRAME_MSA_TOKEN_REQUEST  3
#define FRAME_MSA_TOKEN_RESPONSE 4
#define FRAME_MAX_PAYLOAD        0xffff

/* An MSA application id is a short hexadecimal number or a GUID. */
#define MAX_CLIENT_ID 128

/* How long the host may take to answer. Without UI it exchanges tokens with
 * Microsoft over the network; with UI the player may have to sign in again. */
#define SILENT_TIMEOUT      (30 * 1000)
#define INTERACTIVE_TIMEOUT (10 * 60 * 1000)

static BOOL unix_loaded;

void host_init(void)
{
    NTSTATUS status = __wine_init_unix_call();

    if (status) WARN( "no unix library, status %#lx: no host can be reached.\n", status );
    unix_loaded = !status;
}

/* Appends text to the request, with the characters XML reserves escaped. */
static char *append_escaped( char *out, const char *text )
{
    for (; *text; text++)
    {
        switch (*text)
        {
            case '&':  out = strcpy( out, "&amp;" ) + 5; break;
            case '<':  out = strcpy( out, "&lt;" ) + 4; break;
            case '>':  out = strcpy( out, "&gt;" ) + 4; break;
            case '"':  out = strcpy( out, "&quot;" ) + 6; break;
            case '\'': out = strcpy( out, "&apos;" ) + 6; break;
            default:   *out++ = *text;
        }
    }
    *out = 0;
    return out;
}

/* What the host could not do, as a title expects XUserAddAsync to say it: a
 * silent sign-in found no default user, and one with UI was called off. */
static HRESULT no_ticket( BOOLEAN allowUi )
{
    return allowUi ? E_ABORT : E_GAMEUSER_NO_DEFAULT_USER;
}

/* The text of an element of the answer, as a string of our own. */
static char *element_text( xmlNodePtr node )
{
    xmlChar *content = xmlNodeGetContent( node );
    char *text = content ? strdup( (char *)content ) : NULL;

    if (content) xmlFree( content );
    return text;
}

static HRESULT parse_tickets( const char *reply, UINT32 size, BOOLEAN allowUi, char **userTicket, char **deviceTicket )
{
    char *user = NULL, *device = NULL, *error = NULL;
    xmlNodePtr child, root;
    xmlDocPtr doc;
    HRESULT hr;

    /* an answer with nothing in it is how xodus-service says it failed */
    if (!size) return no_ticket( allowUi );
    if (!(doc = xmlReadMemory( reply, size, NULL, NULL, XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING )))
        return E_GAMEUSER_FAILED_TO_GET_TOKEN;
    if (!(root = xmlDocGetRootElement( doc )) || strcmp( (char *)root->name, "MSATokenResponse" ))
    {
        xmlFreeDoc( doc );
        return E_GAMEUSER_FAILED_TO_GET_TOKEN;
    }

    for (child = root->children; child; child = child->next)
    {
        if (child->type != XML_ELEMENT_NODE) continue;
        if (!strcmp( (char *)child->name, "Token" ) && !user) user = element_text( child );
        else if (!strcmp( (char *)child->name, "DeviceRps" ) && !device) device = element_text( child );
        else if (!strcmp( (char *)child->name, "Error" ) && !error) error = element_text( child );
    }
    xmlFreeDoc( doc );

    if (error)
    {
        /* the host's own failure, as a hexadecimal HRESULT: only the player
         * closing its sign-in window differs from having no user */
        hr = strtoul( error, NULL, 16 ) == (ULONG)E_ABORT ? E_ABORT : no_ticket( allowUi );
        WARN( "the host answered error %s.\n", debugstr_a( error ) );
    }
    else if (user && *user && device && *device)
    {
        *userTicket = user;
        *deviceTicket = device;
        user = device = NULL;
        hr = S_OK;
    }
    else hr = E_GAMEUSER_FAILED_TO_GET_TOKEN;

    free( user );
    free( device );
    free( error );
    return hr;
}

HRESULT host_msa_tickets( const char *clientId, BOOLEAN allowUi, BOOLEAN fullTrust, char **userTicket, char **deviceTicket )
{
    static const char opening[] = "<MSATokenRequest><ClientId>";
    /* six characters at most stand for one of the id's */
    char request[sizeof(opening) + MAX_CLIENT_ID * 6 + 96], *end, *reply;
    struct xgameruntime_host_exchange_params params = { 0 };
    UINT16 reply_type = 0;
    UINT32 reply_size = 0;
    NTSTATUS status;
    HRESULT hr;

    TRACE( "clientId %s, allowUi %d, fullTrust %d, userTicket %p, deviceTicket %p.\n", debugstr_a( clientId ), allowUi, fullTrust, userTicket, deviceTicket );

    *userTicket = *deviceTicket = NULL;
    if (!clientId || !*clientId) return E_GAMEUSER_NO_MSAAPPID;
    if (strlen( clientId ) > MAX_CLIENT_ID) return E_GAMEUSER_MALFORMED_MSAAPPID;
    if (!unix_loaded) return no_ticket( allowUi );

    end = append_escaped( strcpy( request, opening ) + sizeof(opening) - 1, clientId );
    end += sprintf( end, "</ClientId><AllowUi>%s</AllowUi><MSAFullTrust>%s</MSAFullTrust></MSATokenRequest>",
                    allowUi ? "true" : "false", fullTrust ? "true" : "false" );

    if (!(reply = malloc( FRAME_MAX_PAYLOAD ))) return E_OUTOFMEMORY;
    params.type = FRAME_MSA_TOKEN_REQUEST;
    params.payload = request;
    params.size = end - request;
    params.timeout = allowUi ? INTERACTIVE_TIMEOUT : SILENT_TIMEOUT;
    params.reply_type = &reply_type;
    params.reply = reply;
    params.reply_capacity = FRAME_MAX_PAYLOAD;
    params.reply_size = &reply_size;

    if ((status = WINE_UNIX_CALL( xgameruntime_unix_func_host_exchange, &params )))
    {
        WARN( "no answer from the host, status %#lx.\n", status );
        hr = no_ticket( allowUi );
    }
    else if (reply_type != FRAME_MSA_TOKEN_RESPONSE)
    {
        WARN( "the host answered a frame of type %u.\n", reply_type );
        hr = E_GAMEUSER_FAILED_TO_GET_TOKEN;
    }
    else hr = parse_tickets( reply, reply_size, allowUi, userTicket, deviceTicket );

    free( reply );
    return hr;
}
