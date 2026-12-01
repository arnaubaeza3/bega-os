// Bega OS — Llavero de contraseñas de las webs (~/.claves, cifrado). Creado por Arnau.
#ifndef BEGA_KEYS_H
#define BEGA_KEYS_H
#define KEYS_MAX 64
void keys_unlock(const char *user, const char *pw, int pwlen);   // al entrar en la sesión
void keys_lock(void);
int  keys_ready(void);
int  keys_get(const char *host, char *user, char *pass, int max);  // 1 si hay una guardada
int  keys_known(const char *host, const char *user, const char *pass);
int  keys_put(const char *host, const char *user, const char *pass);
int  keys_count(void);
int  keys_item(int i, char *host, char *user, int max);
void keys_del(int i);
int  keys_never(const char *host);
void keys_set_never(const char *host);
#endif
