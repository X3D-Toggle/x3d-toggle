#ifndef COMMON_CARD_LOADER_H
#define COMMON_CARD_LOADER_H

#include "cards.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CARD_LOADER_FILE_MAX 65536
#define CARD_LOADER_ITEMS_MAX 32
#define CARD_LOADER_DIAGNOSTICS_MAX 64

typedef struct {
  char path[512];
  char message[160];
  int error;
} cardLOAD_DIAGNOSTIC;

typedef struct {
  size_t loaded;
  size_t replaced;
  size_t skipped;
  cardLOAD_DIAGNOSTIC diagnostics[CARD_LOADER_DIAGNOSTICS_MAX];
  size_t diagnostic_count;
} cardLOAD_REPORT;

int card_loader_validate(const cardSPEC *card);
int card_loader_load_file(cardREGISTRY *registry, const char *path,
                          cardORIGIN origin, cardLOAD_REPORT *report);
int card_loader_load_directory(cardREGISTRY *registry, const char *directory,
                               cardORIGIN origin, cardLOAD_REPORT *report);
int card_loader_load(cardREGISTRY *registry, const char *system_directory,
                     const char *user_directory, cardLOAD_REPORT *report);
int card_loader_load_default(cardREGISTRY *registry, cardLOAD_REPORT *report);
const cardLOAD_DIAGNOSTIC *card_loader_diagnostic_at(
    const cardLOAD_REPORT *report, size_t index);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_CARD_LOADER_H */