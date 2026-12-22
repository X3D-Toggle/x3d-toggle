/* Runtime HTTPS Session & Concurrency Lifecycle Bridge
 * `session.c`
 * Isolates the two unavoidable external runtime dependencies (OpenSSL TLS
 * transport and POSIX threads) from the rest of the runtime codebase.
 */

#include "session.h"

#include <openssl/ssl.h>
#include <pthread.h>
#include <stdlib.h>

struct sessionTLS_CTX {
  SSL_CTX *ctx;
};

struct sessionTLS {
  SSL *ssl;
};

struct sessionLOCK {
  pthread_mutex_t mutex;
};

struct sessionCOND {
  pthread_cond_t cond;
};

struct sessionTHREAD {
  pthread_t thread;
};

sessionTLS_CTX *session_tls_ctx_new(const char *cert_path,
                                    const char *key_path) {
  if (!cert_path || !key_path)
    return NULL;
  OPENSSL_init_ssl(OPENSSL_INIT_LOAD_SSL_STRINGS, NULL);
  SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
  if (!ctx)
    return NULL;
  SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
  SSL_CTX_set_mode(ctx, SSL_MODE_AUTO_RETRY);
  if (SSL_CTX_use_certificate_chain_file(ctx, cert_path) != 1 ||
      SSL_CTX_use_PrivateKey_file(ctx, key_path, SSL_FILETYPE_PEM) != 1 ||
      SSL_CTX_check_private_key(ctx) != 1) {
    SSL_CTX_free(ctx);
    return NULL;
  }
  sessionTLS_CTX *wrap = (sessionTLS_CTX *)calloc(1, sizeof(*wrap));
  if (!wrap) {
    SSL_CTX_free(ctx);
    return NULL;
  }
  wrap->ctx = ctx;
  return wrap;
}

void session_tls_ctx_free(sessionTLS_CTX *ctx) {
  if (!ctx)
    return;
  if (ctx->ctx)
    SSL_CTX_free(ctx->ctx);
  free(ctx);
}

sessionTLS *session_tls_new(sessionTLS_CTX *ctx, int fd) {
  if (!ctx || !ctx->ctx || fd < 0)
    return NULL;
  SSL *ssl = SSL_new(ctx->ctx);
  if (!ssl)
    return NULL;
  if (SSL_set_fd(ssl, fd) != 1) {
    SSL_free(ssl);
    return NULL;
  }
  sessionTLS *wrap = (sessionTLS *)calloc(1, sizeof(*wrap));
  if (!wrap) {
    SSL_free(ssl);
    return NULL;
  }
  wrap->ssl = ssl;
  return wrap;
}

void session_tls_free(sessionTLS *tls) {
  if (!tls)
    return;
  if (tls->ssl)
    SSL_free(tls->ssl);
  free(tls);
}

int session_tls_accept(sessionTLS *tls) {
  return (tls && tls->ssl) ? SSL_accept(tls->ssl) : -1;
}

int session_tls_read(sessionTLS *tls, void *buf, int len) {
  return (tls && tls->ssl) ? SSL_read(tls->ssl, buf, len) : -1;
}

int session_tls_write(sessionTLS *tls, const void *buf, int len) {
  return (tls && tls->ssl) ? SSL_write(tls->ssl, buf, len) : -1;
}

int session_tls_error(sessionTLS *tls, int rc) {
  if (!tls || !tls->ssl)
    return SESSION_TLS_ERROR;
  int err = SSL_get_error(tls->ssl, rc);
  if (err == SSL_ERROR_NONE)
    return SESSION_TLS_OK;
  if (err == SSL_ERROR_WANT_READ)
    return SESSION_TLS_WANT_READ;
  if (err == SSL_ERROR_WANT_WRITE)
    return SESSION_TLS_WANT_WRITE;
  return SESSION_TLS_ERROR;
}

int session_tls_fd(sessionTLS *tls) {
  return (tls && tls->ssl) ? SSL_get_fd(tls->ssl) : -1;
}

void session_tls_shutdown(sessionTLS *tls) {
  if (tls && tls->ssl)
    (void)SSL_shutdown(tls->ssl);
}

sessionLOCK *session_lock_new(void) {
  sessionLOCK *lock = (sessionLOCK *)calloc(1, sizeof(*lock));
  if (!lock)
    return NULL;
  if (pthread_mutex_init(&lock->mutex, NULL) != 0) {
    free(lock);
    return NULL;
  }
  return lock;
}

void session_lock_free(sessionLOCK *lock) {
  if (!lock)
    return;
  pthread_mutex_destroy(&lock->mutex);
  free(lock);
}

void session_lock(sessionLOCK *lock) {
  if (lock)
    pthread_mutex_lock(&lock->mutex);
}

void session_unlock(sessionLOCK *lock) {
  if (lock)
    pthread_mutex_unlock(&lock->mutex);
}

sessionCOND *session_cond_new(void) {
  sessionCOND *cond = (sessionCOND *)calloc(1, sizeof(*cond));
  if (!cond)
    return NULL;
  if (pthread_cond_init(&cond->cond, NULL) != 0) {
    free(cond);
    return NULL;
  }
  return cond;
}

void session_cond_free(sessionCOND *cond) {
  if (!cond)
    return;
  pthread_cond_destroy(&cond->cond);
  free(cond);
}

void session_cond_wait(sessionCOND *cond, sessionLOCK *lock) {
  if (cond && lock)
    pthread_cond_wait(&cond->cond, &lock->mutex);
}

void session_cond_signal(sessionCOND *cond) {
  if (cond)
    pthread_cond_signal(&cond->cond);
}

void session_cond_broadcast(sessionCOND *cond) {
  if (cond)
    pthread_cond_broadcast(&cond->cond);
}

sessionTHREAD *session_thread_start(void *(*entry)(void *), void *arg) {
  if (!entry)
    return NULL;
  sessionTHREAD *t = (sessionTHREAD *)calloc(1, sizeof(*t));
  if (!t)
    return NULL;
  if (pthread_create(&t->thread, NULL, entry, arg) != 0) {
    free(t);
    return NULL;
  }
  return t;
}

void session_thread_join(sessionTHREAD *thread) {
  if (!thread)
    return;
  (void)pthread_join(thread->thread, NULL);
  free(thread);
}
