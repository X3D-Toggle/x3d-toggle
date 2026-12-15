#ifndef PROFILES_H
#define PROFILES_H

#include "libc.h"

#define PROFILE_NAME_MAX 64
#define PROFILE_KEY_MAX 64
#define PROFILE_VALUE_MAX 128
#define PROFILE_PROCESS_MAX 96
#define PROFILE_CONFIG_MAX 48
#define PROFILE_RULE_MAX 32
#define PROFILE_FILE_MAX 16384
#define PROFILE_LIST_MAX 4096

typedef struct {
  char key[PROFILE_KEY_MAX];
  char value[PROFILE_VALUE_MAX];
} profileCONFIG;

typedef struct {
  char process[PROFILE_PROCESS_MAX];
  char route[16];
} profileRULE;

typedef struct {
  char name[PROFILE_NAME_MAX];
  profileCONFIG config[PROFILE_CONFIG_MAX];
  profileRULE rules[PROFILE_RULE_MAX];
  size_t config_count;
  size_t rule_count;
} profileDOCUMENT;

int profiles_valid_name(const char *name);
int profiles_valid_process(const char *process);
int profiles_config_allowed(const char *key);
int profiles_snapshot(profileDOCUMENT *document, const char *name);
int profiles_read(const char *name, profileDOCUMENT *document);
int profiles_save(const char *name, int overwrite);
int profiles_delete(const char *name);
int profiles_backup(const char *name);
int profiles_list(char *out, size_t out_size);
int profiles_purge(void);
int profiles_rule_add(const char *process, const char *route);
int profiles_rule_remove(const char *process);
int profiles_rule_list(char *out, size_t out_size);
int profiles_rule_replace(const profileRULE *rules, size_t count);
int profiles_rule_route(const char *process, int *partition);
int profiles_rule_count(void);
int profiles_clear_active_rules(void);
void profiles_root_override(const char *root);
void profiles_root_reset(void);

#endif /* PROFILES_H */