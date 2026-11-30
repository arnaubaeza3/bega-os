// Bega OS — puente entre la interfaz y QuickJS (JavaScript completo). Creado por Arnau.
// Este archivo no incluye nada de QuickJS: la interfaz solo ve estas funciones.
#ifndef BEGA_BJS_H
#define BEGA_BJS_H

// ---- Terminal: un intérprete que recuerda variables entre órdenes ----
// Devuelve el resultado como texto; console.log va a la misma salida (líneas separadas por \n).
void bjs_term_eval(const char *code, char *out, int max);

// ---- Páginas web ----
int   bjs_page_begin(const char *html, int len, const char *url);   // crea el DOM; devuelve nº de <script>
int   bjs_script_src(int i, char *url, int max);                     // 1 si es externo (y su dirección)
void  bjs_script_run_inline(int i);
void  bjs_script_run_code(int i, const char *code, int len);
void  bjs_page_ready(void);                  // DOMContentLoaded + load
void  bjs_tick(void);                         // temporizadores y promesas pendientes
int   bjs_dirty(void);                        // ¿ha cambiado la página desde la última vez?
char *bjs_page_html(int *len);                // HTML actual (liberar con bjs_free)
void  bjs_free(void *p);
void  bjs_click(int id);                      // clic en un elemento con data-bega-click
void  bjs_set_url(const char *url);
void  bjs_set_referrer(const char *r);
void  bjs_set_viewport(int w, int h);           // tamaño de la ventana para innerWidth/innerHeight          // document.referrer de la próxima página
int   bjs_active(void);
void  bjs_set_boxes(const float *f, int n, int scroll);          // cajas reales para getBoundingClientRect y compañía
int   bjs_pointer(const char *kind, int nid, int x, int y, int cid);   // ratón: "click", "move", "leave"
int   bjs_key(int nid, const char *key, const char *val);              // tecla en un campo de la página (keydown, value, input, keyup)
void  bjs_exit_fs(void);
void  bjs_page_end(void);                     // libera el JavaScript de la página
// Lo que pide la página: navegar, avisos, peticiones de red, mensajes de la consola
int   bjs_take_nav(char *url, int max);
int   bjs_take_notify(char *msg, int max);
int   bjs_take_request(int *id, char *url, int max);                 // 1 si hay una petición nueva
int   bjs_take_request_bin(int *id, char *buf, int max, int *len);   // igual, con el cuerpo binario entero
void  bjs_request_done(int id, int status, const char *body, int len, const char *url);
void  bjs_request_done2(int id, int status, const char *body, int len, const char *url, const char *hdrs_json);
int   bjs_take_log(char *line, int max);
int   bjs_take_ws(int *id, char *buf, int max, int *len);            // órdenes WebSocket de la página: 'o'url\nprotocolos, 't'texto, 'b'bytes, 'c'código\nmotivo
void  bjs_ws_event(int id, int kind, const unsigned char *d, int n, int code);   // 1 abierto, 2 texto, 3 binario, 4 cerrado, 5 error
void  bjs_page_eval(const char *code, char *out, int max);
int   bjs_errors(void);                       // nº de errores de la página
unsigned long long bjs_heap_bytes(void);
#endif
