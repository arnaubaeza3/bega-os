// Bega OS — WebSocket para Bega Web. Creado por Arnau.
#ifndef BEGA_WS_H
#define BEGA_WS_H
#define WS_MAX 8
enum { WS_EV_OPEN = 1, WS_EV_TEXT, WS_EV_BINARY, WS_EV_CLOSE, WS_EV_ERROR };
typedef void (*ws_event_fn)(int id, int kind, const unsigned char *d, int n, int code);
int  ws_open(int id, const char *url, const char *protos, const char *origin);
int  ws_send(int id, int binary, const void *d, int n);
void ws_close(int id, int code, const char *reason);
void ws_close_all(void);
int  ws_count(void);
void ws_poll(ws_event_fn ev);
#endif
