/* Runtime HTTPS Session & Concurrency Lifecycle Bridge
 * `session.h`
 * Encapsulates TLS transport (OpenSSL) and POSIX worker thread/sync
 * primitives so `server.c` compiles exclusively against internal `libc.h`.
 */

#ifndef X3D_RUNTIME_SESSION_H
#define X3D_RUNTIME_SESSION_H

typedef struct sessionTLS_CTX sessionTLS_CTX;
typedef struct sessionTLS sessionTLS;
typedef struct sessionLOCK sessionLOCK;
typedef struct sessionCOND sessionCOND;
typedef struct sessionTHREAD sessionTHREAD;

enum {
  SESSION_TLS_ERROR = -1,
  SESSION_TLS_OK = 0,
  SESSION_TLS_WANT_READ = 1,
  SESSION_TLS_WANT_WRITE = 2
};

sessionTLS_CTX *session_tls_ctx_new(const char *cert_path,
                                    const char *key_path);
void session_tls_ctx_free(sessionTLS_CTX *ctx);
sessionTLS *session_tls_new(sessionTLS_CTX *ctx, int fd);
void session_tls_free(sessionTLS *tls);
int session_tls_accept(sessionTLS *tls);
int session_tls_read(sessionTLS *tls, void *buf, int len);
int session_tls_write(sessionTLS *tls, const void *buf, int len);
int session_tls_error(sessionTLS *tls, int rc);
int session_tls_fd(sessionTLS *tls);
void session_tls_shutdown(sessionTLS *tls);

sessionLOCK *session_lock_new(void);
void session_lock_free(sessionLOCK *lock);
void session_lock(sessionLOCK *lock);
void session_unlock(sessionLOCK *lock);

sessionCOND *session_cond_new(void);
void session_cond_free(sessionCOND *cond);
void session_cond_wait(sessionCOND *cond, sessionLOCK *lock);
void session_cond_signal(sessionCOND *cond);
void session_cond_broadcast(sessionCOND *cond);

sessionTHREAD *session_thread_start(void *(*entry)(void *), void *arg);
void session_thread_join(sessionTHREAD *thread);

#endif /* X3D_RUNTIME_SESSION_H */
