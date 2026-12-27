/* The device's HTTPS server. */
#ifndef WEB_SERVER_H
#define WEB_SERVER_H

/* Starts Zephyr's HTTP server, which serves the page and takes the login on
 * a thread of its own. Called once, after the device's certificate and key
 * are registered. */
void web_server_start(void);

#endif /* WEB_SERVER_H */
