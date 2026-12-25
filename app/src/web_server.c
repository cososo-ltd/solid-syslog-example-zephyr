/* The device's HTTPS server: one service on Zephyr's HTTP server, which
 * proves itself with the device's certificate, and three resources on it.
 *
 *   GET  /        the page
 *   POST /login   the login form; a login that is accepted is answered with a
 *                 session cookie and sent back to the page
 *   POST /logout  the button to sign out; from a browser that is signed in
 *                 the session is ended, and the browser is told to drop its
 *                 cookie and sent back to the page
 */
#include "web_server.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/tls_credentials.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "SolidSyslog.h"
#include "SolidSyslogZephyrLogger.h"

#include "credentials.h"
#include "login.h"
#include "page.h"
#include "session.h"

#define BACKLOG 4
#define COOKIE_NAME "session="
#define COOKIE_ATTRIBUTES "; Path=/; Secure; HttpOnly; SameSite=Strict"
#define COOKIE_SIZE (sizeof(COOKIE_NAME) + SESSION_TOKEN_SIZE + sizeof(COOKIE_ATTRIBUTES))
#define COOKIE_DROPPED COOKIE_NAME COOKIE_ATTRIBUTES "; Max-Age=0"
#define LOGOUT_REPORT_SIZE (sizeof("logout from ") + LOGIN_PEER_SIZE)

static int serve_page(struct http_client_ctx* client, enum http_transaction_status status,
                      const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data);
static bool is_signed_in(const struct http_request_ctx* request);
static const char* session_cookie(const char* cookies);
static int serve_login(struct http_client_ctx* client, enum http_transaction_status status,
                       const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data);
static bool is_over(enum http_transaction_status status);
static void answer_login(int socket, const char* form, size_t length, struct http_response_ctx* response);
static void name_peer(int socket, char* text, size_t size);
static void send_to_page_signed_in(struct http_response_ctx* response, const char* token);
static void refuse(struct http_response_ctx* response);
static int serve_logout(struct http_client_ctx* client, enum http_transaction_status status,
                        const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data);
static void answer_logout(int socket, bool signed_in, struct http_response_ctx* response);
static void report_logout(const char* peer);
static void send_to_page(struct http_response_ctx* response);
static void send_to_page_signed_out(struct http_response_ctx* response);

static uint16_t port = CONFIG_EXAMPLE_HTTPS_PORT;
static const sec_tag_t identity[] = {CREDENTIALS_DEVICE_TAG};

HTTPS_SERVICE_DEFINE(example_service, NULL, &port, CONFIG_HTTP_SERVER_MAX_CLIENTS, BACKLOG, NULL, NULL, NULL, identity,
                     sizeof(identity));

/* The server hands the application the request's Cookie header. */
HTTP_SERVER_REGISTER_HEADER_CAPTURE(cookie_header, "Cookie");

static struct http_resource_detail_dynamic page_detail = {
    .common =
        {
            .type = HTTP_RESOURCE_TYPE_DYNAMIC,
            .bitmask_of_supported_http_methods = BIT(HTTP_GET),
            .content_type = "text/html",
        },
    .cb = serve_page,
};

static struct http_resource_detail_dynamic login_detail = {
    .common =
        {
            .type = HTTP_RESOURCE_TYPE_DYNAMIC,
            .bitmask_of_supported_http_methods = BIT(HTTP_POST),
            .content_type = "text/html",
        },
    .cb = serve_login,
};

static struct http_resource_detail_dynamic logout_detail = {
    .common =
        {
            .type = HTTP_RESOURCE_TYPE_DYNAMIC,
            .bitmask_of_supported_http_methods = BIT(HTTP_POST),
            .content_type = "text/html",
        },
    .cb = serve_logout,
};

HTTP_RESOURCE_DEFINE(page_resource, example_service, "/", &page_detail);
HTTP_RESOURCE_DEFINE(login_resource, example_service, "/login", &login_detail);
HTTP_RESOURCE_DEFINE(logout_resource, example_service, "/logout", &logout_detail);

void web_server_start(void)
{
    int result = http_server_start();

    /* Started is not yet listening: Zephyr's server opens its socket on its
     * own thread, once this one lets it run. */
    if (result == 0)
    {
        printk("https server started on port %u\n", (unsigned int)port);
    }
    else
    {
        printk("the server did not start: %d\n", result);
    }
}

/* The server lets one client at a time into a resource, so each handler's
 * buffers are static and its own. */
static int serve_page(struct http_client_ctx* client, enum http_transaction_status status,
                      const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data)
{
    static char html[PAGE_SIZE];

    ARG_UNUSED(client);
    ARG_UNUSED(user_data);

    if (status == HTTP_SERVER_REQUEST_DATA_FINAL)
    {
        response->body = (const uint8_t*) html;
        response->body_len = page_render(html, sizeof(html), is_signed_in(request));
        response->final_chunk = true;
    }
    return 0;
}

static bool is_signed_in(const struct http_request_ctx* request)
{
    bool signed_in = false;

    for (size_t i = 0; i < request->header_count; i++)
    {
        if (strcasecmp(request->headers[i].name, "Cookie") == 0)
        {
            signed_in = session_is_valid(session_cookie(request->headers[i].value));
        }
    }
    return signed_in;
}

/* The session cookie's value among the cookies a browser sent, which it
 * separates with "; ". An empty string where the session's is not there. */
static const char* session_cookie(const char* cookies)
{
    const char* cookie = cookies;
    const char* value = NULL;

    while ((value == NULL) && (*cookie != '\0'))
    {
        if (strncmp(cookie, COOKIE_NAME, sizeof(COOKIE_NAME) - 1) == 0)
        {
            value = &cookie[sizeof(COOKIE_NAME) - 1];
        }
        else
        {
            cookie += strcspn(cookie, ";");
            cookie += strspn(cookie, "; ");
        }
    }
    return (value != NULL) ? value : "";
}

/* The form may arrive in pieces, so it is gathered until the last of them. */
static int serve_login(struct http_client_ctx* client, enum http_transaction_status status,
                       const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data)
{
    static char form[LOGIN_FORM_SIZE];
    static size_t gathered;
    int result = 0;

    ARG_UNUSED(user_data);

    if (is_over(status))
    {
        gathered = 0;
    }
    else if ((gathered + request->data_len) > sizeof(form))
    {
        gathered = 0;
        result = -ENOMEM;
    }
    else
    {
        memcpy(&form[gathered], request->data, request->data_len);
        gathered += request->data_len;

        if (status == HTTP_SERVER_REQUEST_DATA_FINAL)
        {
            answer_login(client->fd, form, gathered, response);
            gathered = 0;
        }
    }
    return result;
}

static bool is_over(enum http_transaction_status status)
{
    return (status == HTTP_SERVER_TRANSACTION_ABORTED) || (status == HTTP_SERVER_TRANSACTION_COMPLETE);
}

static void answer_login(int socket, const char* form, size_t length, struct http_response_ctx* response)
{
    char peer[LOGIN_PEER_SIZE];
    char token[SESSION_TOKEN_SIZE];

    /* A login whose session cannot be signed is refused with the rest. */
    name_peer(socket, peer, sizeof(peer));
    if (login_check(form, length, peer) && session_issue(token, sizeof(token)))
    {
        send_to_page_signed_in(response, token);
    }
    else
    {
        refuse(response);
    }
    response->final_chunk = true;
}

static void name_peer(int socket, char* text, size_t size)
{
    struct sockaddr_in peer = {0};
    socklen_t peer_size = sizeof(peer);
    char address[INET_ADDRSTRLEN] = "unknown";

    if (zsock_getpeername(socket, (struct sockaddr*) &peer, &peer_size) == 0)
    {
        (void)zsock_inet_ntop(AF_INET, &peer.sin_addr, address, sizeof(address));
    }
    snprintk(text, size, "%s:%u", address, (unsigned int)ntohs(peer.sin_port));
}

/* See Other: the browser fetches the page again, this time with the cookie. */
static void send_to_page_signed_in(struct http_response_ctx* response, const char* token)
{
    static char cookie[COOKIE_SIZE];
    static const struct http_header headers[] = {
        {.name = "Location", .value = "/"},
        {.name = "Set-Cookie", .value = cookie},
    };

    snprintk(cookie, sizeof(cookie), COOKIE_NAME "%s" COOKIE_ATTRIBUTES, token);

    response->status = HTTP_303_SEE_OTHER;
    response->headers = headers;
    response->header_count = ARRAY_SIZE(headers);
}

static void refuse(struct http_response_ctx* response)
{
    response->status = HTTP_401_UNAUTHORIZED;
    response->body = (const uint8_t*) page_login_refused;
    response->body_len = page_login_refused_length();
}

/* The button sends nothing after its headers, so the server's first call for
 * it, which is the one that has the headers, is also its last. A request that
 * is not whole by then, or that has anything after its headers, is not taken:
 * it would hold the resource, and every other browser out of it, for as long
 * as it kept sending. */
static int serve_logout(struct http_client_ctx* client, enum http_transaction_status status,
                        const struct http_request_ctx* request, struct http_response_ctx* response, void* user_data)
{
    int result = 0;

    ARG_UNUSED(user_data);

    if (is_over(status))
    {
        /* Nothing was kept to let go of. */
    }
    else if ((status == HTTP_SERVER_REQUEST_DATA_FINAL) && (request->data_len == 0))
    {
        answer_logout(client->fd, is_signed_in(request), response);
    }
    else
    {
        result = -EMSGSIZE;
    }
    return result;
}

/* Only a browser that is signed in ends the session, and only it is told to
 * drop its cookie: anyone can send the request, another site through a
 * signed-in browser included, and one that comes without the session changes
 * nothing. */
static void answer_logout(int socket, bool signed_in, struct http_response_ctx* response)
{
    char peer[LOGIN_PEER_SIZE];

    if (!signed_in)
    {
        send_to_page(response);
    }
    else if (session_end_all())
    {
        name_peer(socket, peer, sizeof(peer));
        report_logout(peer);
        send_to_page_signed_out(response);
    }
    else
    {
        response->status = HTTP_500_INTERNAL_SERVER_ERROR;
    }
    response->final_chunk = true;
}

/* Says on the console and to the collector that the sessions were ended.
 * The server's thread is in kernel mode, so it logs to the logger itself. */
static void report_logout(const char* peer)
{
    char text[LOGOUT_REPORT_SIZE];
    const struct SolidSyslogMessage message = {
        .Facility = SOLIDSYSLOG_FACILITY_AUTH,
        .Severity = SOLIDSYSLOG_SEVERITY_INFORMATIONAL,
        .MessageId = "LOGOUT",
        .Msg = text,
    };

    snprintk(text, sizeof(text), "logout from %s", peer);
    printk("%s\n", text);
    SolidSyslog_Log(SolidSyslogZephyrLogger_Get(), &message);
}

static void send_to_page(struct http_response_ctx* response)
{
    static const struct http_header headers[] = {
        {.name = "Location", .value = "/"},
    };

    response->status = HTTP_303_SEE_OTHER;
    response->headers = headers;
    response->header_count = ARRAY_SIZE(headers);
}

/* To the page as well, with a cookie that has already expired, which is how
 * a browser is told to drop the one it holds. */
static void send_to_page_signed_out(struct http_response_ctx* response)
{
    static const struct http_header headers[] = {
        {.name = "Location", .value = "/"},
        {.name = "Set-Cookie", .value = COOKIE_DROPPED},
    };

    response->status = HTTP_303_SEE_OTHER;
    response->headers = headers;
    response->header_count = ARRAY_SIZE(headers);
}
