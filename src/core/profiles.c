#include "profiles.h"

#include "config.h"
#include "error.h"
#include "xui.h"

#ifndef PROFILE_DIR
#define PROFILE_DIR "/etc/x3d-toggle.d/profiles"
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 00200000
#endif

static const char *const k_config_keys[] = {
    "POLLING_INTERVAL", "LOAD_THRESHOLD", "HYST_START_STOP",
    "HYST_BEARING", "HYST_UP_THRESH", "HYST_DOWN_THRESH",
    "HYST_COOLDOWN_S", "HYST_SAMPLE_MS", "DETECTION_LEVEL",
    "EBPF_ENABLE", "RUNTIME_STATE", "FALLBACK_PROFILE",
    "PROCESS_DEFAULT_POLICY", "PROCESS_GLOBAL_MODE", "PROCESS_NO_IRQ",
    "AFFINITY_LEVEL", "AFFINITY_MASK", "AFFINITY_FREQ_MASK",
    "NET_QDISC", "NET_TCP_CONGESTION", "NET_FASTOPEN", "NET_RP_FILTER",
    "NET_SOURCE_ROUTE", "NET_SLOW_START_IDLE", "NET_TCP_ECN",
    "NET_KEEPALIVE_ENABLED", "NET_PRESET", "DYNAMIC_EPP", "PCIE_ASPM",
    "DMA_LATENCY_GUARD"};

static char g_profile_root[256] = "";
static profileRULE g_active_rules[PROFILE_RULE_MAX];
static size_t g_active_rule_count = 0;
static int g_active_rules_loaded = 0;

static const char *profile_root(void) {
  return g_profile_root[0] ? g_profile_root : PROFILE_DIR;
}

static int profile_path(char *out, size_t out_size, const char *name,
                        const char *suffix) {
  if (!out || out_size == 0 || !name || !suffix)
    return ERR_INVALID_ARGS;
  int length =
      printf_sn(out, out_size, "%s/%s%s", profile_root(), name, suffix);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int rules_path(char *out, size_t out_size) {
  int length = printf_sn(out, out_size, "%s/.process-rules", profile_root());
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int valid_name_char(unsigned char character, int first) {
  if ((character >= 'a' && character <= 'z') ||
      (character >= 'A' && character <= 'Z') ||
      (character >= '0' && character <= '9'))
    return 1;
  return !first &&
         (character == '.' || character == '_' || character == '-');
}

int profiles_valid_name(const char *name) {
  if (!name || !name[0])
    return 0;
  size_t length = strlen(name);
  if (length >= PROFILE_NAME_MAX || !valid_name_char((unsigned char)name[0], 1))
    return 0;
  for (size_t index = 1; index < length; index++)
    if (!valid_name_char((unsigned char)name[index], 0))
      return 0;
  return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static int valid_process_char(unsigned char character) {
  return (character >= 'a' && character <= 'z') ||
         (character >= 'A' && character <= 'Z') ||
         (character >= '0' && character <= '9') ||
         character == '_' || character == '-' || character == '.';
}

int profiles_valid_process(const char *process) {
  if (!process || !process[0])
    return 0;
  size_t length = strlen(process);
  if (length >= PROFILE_PROCESS_MAX)
    return 0;
  for (size_t index = 0; index < length; index++)
    if (!valid_process_char((unsigned char)process[index]))
      return 0;
  return 1;
}

int profiles_config_allowed(const char *key) {
  if (!key)
    return 0;
  for (size_t index = 0;
       index < sizeof(k_config_keys) / sizeof(k_config_keys[0]); index++)
    if (strcmp(k_config_keys[index], key) == 0)
      return 1;
  return 0;
}

static int append_text(char *out, size_t out_size, const char *text) {
  return strlcat_local(out, text, out_size) < out_size ? ERR_SUCCESS
                                                       : ERR_LONG;
}

static int config_duplicate(const profileDOCUMENT *document,
                            const char *key) {
  for (size_t index = 0; index < document->config_count; index++)
    if (strcmp(document->config[index].key, key) == 0)
      return 1;
  return 0;
}

static int rule_duplicate(const profileDOCUMENT *document,
                          const char *process) {
  for (size_t index = 0; index < document->rule_count; index++)
    if (strcmp(document->rules[index].process, process) == 0)
      return 1;
  return 0;
}

static int copy_bounded(char *out, size_t out_size, const char *value) {
  size_t length = value ? strlen(value) : 0;
  if (length >= out_size)
    return ERR_LONG;
  if (length)
    memcpy(out, value, length);
  out[length] = '\0';
  return ERR_SUCCESS;
}

static int atomic_write(const char *path, const char *contents, size_t length) {
  char temporary[384];
  int formatted = printf_sn(temporary, sizeof(temporary), "%s.tmp.%d", path,
                            (int)getpid());
  if (formatted <= 0 || (size_t)formatted >= sizeof(temporary))
    return ERR_LONG;

  int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0)
    return ERR_IO;
  size_t written = 0;
  while (written < length) {
    ssize_t count = write(fd, contents + written, length - written);
    if (count <= 0) {
      close(fd);
      (void)unlink(temporary);
      return ERR_IO;
    }
    written += (size_t)count;
  }
  if (close(fd) != 0 || chmod(temporary, 0600) != 0 ||
      rename(temporary, path) != 0) {
    (void)unlink(temporary);
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

static int read_file_bounded(const char *path, char *out, size_t out_size) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return ERR_IO;
  size_t used = 0;
  while (used + 1 < out_size) {
    ssize_t count = read(fd, out + used, out_size - used - 1);
    if (count <= 0)
      break;
    used += (size_t)count;
  }
  if (used + 1 >= out_size) {
    char extra;
    ssize_t remainder = read(fd, &extra, 1);
    if (remainder > 0) {
      close(fd);
      return ERR_LONG;
    }
  }
  close(fd);
  out[used] = '\0';
  return used > 0 ? ERR_SUCCESS : ERR_CONF;
}

static int parse_profile(const char *expected_name, const char *contents,
                         profileDOCUMENT *document) {
  if (!expected_name || !contents || !document)
    return ERR_INVALID_ARGS;
  memset(document, 0, sizeof(*document));
  if (copy_bounded(document->name, sizeof(document->name), expected_name) !=
      ERR_SUCCESS)
    return ERR_LONG;

  enum {
    SECTION_NONE,
    SECTION_PROFILE,
    SECTION_CONFIG,
    SECTION_RULES
  } section = SECTION_NONE;
  int saw_profile = 0;
  int saw_config = 0;
  int saw_rules = 0;
  int saw_version = 0;
  int saw_name = 0;

  char buffer[PROFILE_FILE_MAX];
  size_t length = strlen(contents);
  if (length == 0 || length >= sizeof(buffer))
    return ERR_LONG;
  memcpy(buffer, contents, length + 1);

  char *line = buffer;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next++ = '\0';
    size_t line_length = strlen(line);
    while (line_length > 0 &&
           (line[line_length - 1] == '\r' ||
            line[line_length - 1] == ' ' ||
            line[line_length - 1] == '\t'))
      line[--line_length] = '\0';
    while (*line == ' ' || *line == '\t')
      line++;
    if (!line[0] || line[0] == '#') {
      line = next;
      continue;
    }
    if (line[0] == '[') {
      if (strcmp(line, "[PROFILE]") == 0) {
        if (saw_profile || saw_config || saw_rules)
          return ERR_SYNTAX;
        section = SECTION_PROFILE;
        saw_profile = 1;
      } else if (strcmp(line, "[CONFIG]") == 0) {
        if (!saw_profile || saw_config || saw_rules)
          return ERR_SYNTAX;
        section = SECTION_CONFIG;
        saw_config = 1;
      } else if (strcmp(line, "[PROCESS_RULES]") == 0) {
        if (!saw_profile || !saw_config || saw_rules)
          return ERR_SYNTAX;
        section = SECTION_RULES;
        saw_rules = 1;
      } else {
        return ERR_SYNTAX;
      }
      line = next;
      continue;
    }
    char *value = strchr(line, '=');
    if (!value || value == line)
      return ERR_SYNTAX;
    *value++ = '\0';
    if (!value[0] || strlen(value) >= PROFILE_VALUE_MAX)
      return ERR_SYNTAX;

    if (section == SECTION_PROFILE) {
      if (strcmp(line, "version") == 0) {
        if (saw_version || strcmp(value, "1") != 0)
          return ERR_SYNTAX;
        saw_version = 1;
      } else if (strcmp(line, "name") == 0) {
        if (saw_name || strcmp(value, expected_name) != 0)
          return ERR_SYNTAX;
        saw_name = 1;
      } else {
        return ERR_SYNTAX;
      }
    } else if (section == SECTION_CONFIG) {
      if (!profiles_config_allowed(line) ||
          config_duplicate(document, line) ||
          document->config_count >= PROFILE_CONFIG_MAX)
        return ERR_SYNTAX;
      profileCONFIG *entry = &document->config[document->config_count++];
      if (copy_bounded(entry->key, sizeof(entry->key), line) != ERR_SUCCESS ||
          copy_bounded(entry->value, sizeof(entry->value), value) !=
              ERR_SUCCESS)
        return ERR_LONG;
    } else if (section == SECTION_RULES) {
      if (!profiles_valid_process(line) ||
          rule_duplicate(document, line) ||
          document->rule_count >= PROFILE_RULE_MAX ||
          (strcmp(value, "cache") != 0 && strcmp(value, "frequency") != 0))
        return ERR_SYNTAX;
      profileRULE *rule = &document->rules[document->rule_count++];
      if (copy_bounded(rule->process, sizeof(rule->process), line) !=
              ERR_SUCCESS ||
          copy_bounded(rule->route, sizeof(rule->route), value) !=
              ERR_SUCCESS)
        return ERR_LONG;
    } else {
      return ERR_SYNTAX;
    }
    line = next;
  }
  return saw_profile && saw_config && saw_rules && saw_version && saw_name
             ? ERR_SUCCESS
             : ERR_SYNTAX;
}

static int write_profile_document(const char *path,
                                  const profileDOCUMENT *document) {
  char contents[PROFILE_FILE_MAX] = "[PROFILE]\nversion=1\nname=";
  if (append_text(contents, sizeof(contents), document->name) != ERR_SUCCESS ||
      append_text(contents, sizeof(contents), "\n\n[CONFIG]\n") != ERR_SUCCESS)
    return ERR_LONG;
  for (size_t index = 0; index < document->config_count; index++) {
    if (append_text(contents, sizeof(contents),
                    document->config[index].key) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "=") != ERR_SUCCESS ||
        append_text(contents, sizeof(contents),
                    document->config[index].value) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "\n") != ERR_SUCCESS)
      return ERR_LONG;
  }
  if (append_text(contents, sizeof(contents), "\n[PROCESS_RULES]\n") !=
      ERR_SUCCESS)
    return ERR_LONG;
  for (size_t index = 0; index < document->rule_count; index++) {
    if (append_text(contents, sizeof(contents),
                    document->rules[index].process) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "=") != ERR_SUCCESS ||
        append_text(contents, sizeof(contents),
                    document->rules[index].route) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "\n") != ERR_SUCCESS)
      return ERR_LONG;
  }
  return atomic_write(path, contents, strlen(contents));
}

static int load_active_rules(void) {
  char path[384];
  int result = rules_path(path, sizeof(path));
  if (result != ERR_SUCCESS)
    return result;
  g_active_rule_count = 0;
  char contents[PROFILE_FILE_MAX];
  int read_result = read_file_bounded(path, contents, sizeof(contents));
  if (read_result != ERR_SUCCESS) {
    if (errno == ENOENT) {
      g_active_rules_loaded = 1;
      return ERR_SUCCESS;
    }
    return read_result;
  }
  char *line = contents;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next++ = '\0';
    while (*line == ' ' || *line == '\t')
      line++;
    if (!line[0] || line[0] == '#') {
      line = next;
      continue;
    }
    char *value = strchr(line, '=');
    if (!value || value == line || value[1] == '\0' ||
        g_active_rule_count >= PROFILE_RULE_MAX)
      return ERR_CONF;
    *value++ = '\0';
    if (!profiles_valid_process(line) ||
        (strcmp(value, "cache") != 0 && strcmp(value, "frequency") != 0))
      return ERR_CONF;
    for (size_t index = 0; index < g_active_rule_count; index++)
      if (strcmp(g_active_rules[index].process, line) == 0)
        return ERR_CONF;
    profileRULE *rule = &g_active_rules[g_active_rule_count++];
    if (copy_bounded(rule->process, sizeof(rule->process), line) !=
            ERR_SUCCESS ||
        copy_bounded(rule->route, sizeof(rule->route), value) != ERR_SUCCESS)
      return ERR_LONG;
    line = next;
  }
  g_active_rules_loaded = 1;
  return ERR_SUCCESS;
}

static int write_active_rules(void) {
  char path[384];
  int result = rules_path(path, sizeof(path));
  if (result != ERR_SUCCESS)
    return result;
  char contents[PROFILE_FILE_MAX] = "";
  for (size_t index = 0; index < g_active_rule_count; index++) {
    if (append_text(contents, sizeof(contents),
                    g_active_rules[index].process) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "=") != ERR_SUCCESS ||
        append_text(contents, sizeof(contents),
                    g_active_rules[index].route) != ERR_SUCCESS ||
        append_text(contents, sizeof(contents), "\n") != ERR_SUCCESS)
      return ERR_LONG;
  }
  result = atomic_write(path, contents, strlen(contents));
  if (result == ERR_SUCCESS)
    g_active_rules_loaded = 1;
  return result;
}

int profiles_snapshot(profileDOCUMENT *document, const char *name) {
  if (!document || !profiles_valid_name(name))
    return ERR_INVALID_ARGS;
  memset(document, 0, sizeof(*document));
  if (copy_bounded(document->name, sizeof(document->name), name) !=
      ERR_SUCCESS)
    return ERR_LONG;
  for (size_t index = 0;
       index < sizeof(k_config_keys) / sizeof(k_config_keys[0]); index++) {
    const char *value = config_get(k_config_keys[index]);
    if (!value || strcmp(value, "ERR") == 0)
      return ERR_CONF;
    profileCONFIG *entry = &document->config[document->config_count++];
    if (copy_bounded(entry->key, sizeof(entry->key), k_config_keys[index]) !=
            ERR_SUCCESS ||
        copy_bounded(entry->value, sizeof(entry->value), value) != ERR_SUCCESS)
      return ERR_LONG;
  }
  if (!g_active_rules_loaded) {
    int load_result = load_active_rules();
    if (load_result != ERR_SUCCESS)
      return load_result;
  }
  if (g_active_rule_count > PROFILE_RULE_MAX)
    return ERR_LONG;
  memcpy(document->rules, g_active_rules,
         g_active_rule_count * sizeof(g_active_rules[0]));
  document->rule_count = g_active_rule_count;
  return ERR_SUCCESS;
}

int profiles_read(const char *name, profileDOCUMENT *document) {
  if (!profiles_valid_name(name) || !document)
    return ERR_INVALID_ARGS;
  char path[384];
  int result = profile_path(path, sizeof(path), name, ".conf");
  if (result != ERR_SUCCESS)
    return result;
  char contents[PROFILE_FILE_MAX];
  result = read_file_bounded(path, contents, sizeof(contents));
  return result == ERR_SUCCESS
             ? parse_profile(name, contents, document)
             : result;
}

int profiles_save(const char *name, int overwrite) {
  if (!profiles_valid_name(name))
    return ERR_INVALID_ARGS;
  char path[384];
  int result = profile_path(path, sizeof(path), name, ".conf");
  if (result != ERR_SUCCESS)
    return result;
  if (!overwrite) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      close(fd);
      return ERR_PROFILE;
    }
    if (errno != ENOENT)
      return ERR_PROFILE;
  }
  profileDOCUMENT document;
  result = profiles_snapshot(&document, name);
  return result == ERR_SUCCESS ? write_profile_document(path, &document)
                              : result;
}

int profiles_delete(const char *name) {
  if (!profiles_valid_name(name))
    return ERR_INVALID_ARGS;
  char path[384];
  int result = profile_path(path, sizeof(path), name, ".conf");
  if (result != ERR_SUCCESS)
    return result;
  return unlink(path) == 0 ? ERR_SUCCESS : ERR_PROFILE;
}

int profiles_backup(const char *name) {
  profileDOCUMENT document;
  int result = profiles_read(name, &document);
  if (result != ERR_SUCCESS)
    return result;
  char path[384];
  result = profile_path(path, sizeof(path), name, ".bak");
  return result == ERR_SUCCESS ? write_profile_document(path, &document)
                              : result;
}

static int sorted_insert(char names[][PROFILE_NAME_MAX], size_t *count,
                         const char *name) {
  if (*count >= 128)
    return ERR_LONG;
  size_t position = 0;
  while (position < *count &&
         strcmp(names[position], name) < 0)
    position++;
  for (size_t index = *count; index > position; index--)
    memcpy(names[index], names[index - 1], PROFILE_NAME_MAX);
  printf_sn(names[position], PROFILE_NAME_MAX, "%s", name);
  (*count)++;
  return ERR_SUCCESS;
}

int profiles_list(char *out, size_t out_size) {
  if (!out || out_size < 2)
    return ERR_INVALID_ARGS;
  out[0] = '\0';
  int fd = open(profile_root(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0)
    return errno == ENOENT ? ERR_SUCCESS : ERR_IO;
  char names[128][PROFILE_NAME_MAX];
  size_t count = 0;
  char buffer[4096];
  int directory_result = ERR_SUCCESS;
  int amount;
  while ((amount = getdents64((unsigned int)fd,
                              (struct linux_dirent64 *)buffer,
                              sizeof(buffer))) > 0) {
    for (int offset = 0; offset < amount;) {
      struct linux_dirent64 *entry =
          (struct linux_dirent64 *)(buffer + offset);
      if (entry->d_reclen == 0) {
        directory_result = ERR_IO;
        break;
      }
      size_t length = strlen(entry->d_name);
      if (length > 5 && length - 5 < PROFILE_NAME_MAX &&
          strcmp(entry->d_name + length - 5, ".conf") == 0) {
        char name[PROFILE_NAME_MAX];
        memcpy(name, entry->d_name, length - 5);
        name[length - 5] = '\0';
        profileDOCUMENT document;
        if (!profiles_valid_name(name) ||
            profiles_read(name, &document) != ERR_SUCCESS ||
            sorted_insert(names, &count, name) != ERR_SUCCESS) {
          directory_result = ERR_CONF;
          break;
        }
      }
      offset += entry->d_reclen;
    }
    if (directory_result != ERR_SUCCESS)
      break;
  }
  close(fd);
  if (amount < 0)
    directory_result = ERR_IO;
  if (directory_result != ERR_SUCCESS)
    return directory_result;
  for (size_t index = 0; index < count; index++) {
    if (append_text(out, out_size, names[index]) != ERR_SUCCESS ||
        (index + 1 < count &&
         append_text(out, out_size, "\n") != ERR_SUCCESS))
      return ERR_LONG;
  }
  if (!out[0])
    printf_sn(out, out_size, "EMPTY");
  return ERR_SUCCESS;
}

int profiles_purge(void) {
  int fd = open(profile_root(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0)
    return errno == ENOENT ? ERR_SUCCESS : ERR_IO;
  char buffer[4096];
  int amount;
  int result = ERR_SUCCESS;
  while ((amount = getdents64((unsigned int)fd,
                              (struct linux_dirent64 *)buffer,
                              sizeof(buffer))) > 0) {
    for (int offset = 0; offset < amount;) {
      struct linux_dirent64 *entry =
          (struct linux_dirent64 *)(buffer + offset);
      size_t length = strlen(entry->d_name);
      if (entry->d_reclen == 0) {
        result = ERR_IO;
        break;
      }
      int removable =
          (length > 5 &&
           strcmp(entry->d_name + length - 5, ".conf") == 0) ||
          (length > 4 &&
           strcmp(entry->d_name + length - 4, ".bak") == 0);
      if (removable) {
        char path[384];
        if (profiles_valid_name(entry->d_name) &&
            printf_sn(path, sizeof(path), "%s/%s", profile_root(),
                      entry->d_name) > 0 &&
            unlink(path) != 0)
          result = ERR_IO;
      }
      offset += entry->d_reclen;
    }
    if (result != ERR_SUCCESS)
      break;
  }
  close(fd);
  return amount < 0 ? ERR_IO : result;
}

int profiles_rule_add(const char *process, const char *route) {
  if (!profiles_valid_process(process) ||
      !route || (strcmp(route, "cache") != 0 &&
                 strcmp(route, "frequency") != 0))
    return ERR_INVALID_ARGS;
  if (!g_active_rules_loaded) {
    int result = load_active_rules();
    if (result != ERR_SUCCESS)
      return result;
  }
  for (size_t index = 0; index < g_active_rule_count; index++) {
    if (strcmp(g_active_rules[index].process, process) == 0) {
      char previous[16];
      printf_sn(previous, sizeof(previous), "%s",
                g_active_rules[index].route);
      if (copy_bounded(g_active_rules[index].route,
                       sizeof(g_active_rules[index].route), route) !=
          ERR_SUCCESS)
        return ERR_LONG;
      int result = write_active_rules();
      if (result != ERR_SUCCESS)
        printf_sn(g_active_rules[index].route,
                  sizeof(g_active_rules[index].route), "%s", previous);
      return result;
    }
  }
  if (g_active_rule_count >= PROFILE_RULE_MAX)
    return ERR_LONG;
  profileRULE *rule = &g_active_rules[g_active_rule_count++];
  if (copy_bounded(rule->process, sizeof(rule->process), process) !=
          ERR_SUCCESS ||
      copy_bounded(rule->route, sizeof(rule->route), route) != ERR_SUCCESS)
    return ERR_LONG;
  int result = write_active_rules();
  if (result != ERR_SUCCESS)
    g_active_rule_count--;
  return result;
}

int profiles_rule_remove(const char *process) {
  if (!profiles_valid_process(process))
    return ERR_INVALID_ARGS;
  if (!g_active_rules_loaded) {
    int result = load_active_rules();
    if (result != ERR_SUCCESS)
      return result;
  }
  for (size_t index = 0; index < g_active_rule_count; index++) {
    if (strcmp(g_active_rules[index].process, process) != 0)
      continue;
    profileRULE removed = g_active_rules[index];
    for (size_t next = index + 1; next < g_active_rule_count; next++)
      g_active_rules[next - 1] = g_active_rules[next];
    g_active_rule_count--;
    int result = write_active_rules();
    if (result != ERR_SUCCESS) {
      for (size_t next = g_active_rule_count; next > index; next--)
        g_active_rules[next] = g_active_rules[next - 1];
      g_active_rules[index] = removed;
      g_active_rule_count++;
    }
    return result;
  }
  return ERR_MISSING;
}

int profiles_rule_list(char *out, size_t out_size) {
  if (!out || out_size < 2)
    return ERR_INVALID_ARGS;
  if (!g_active_rules_loaded) {
    int result = load_active_rules();
    if (result != ERR_SUCCESS)
      return result;
  }
  out[0] = '\0';
  for (size_t index = 0; index < g_active_rule_count; index++) {
    if (append_text(out, out_size, g_active_rules[index].process) !=
            ERR_SUCCESS ||
        append_text(out, out_size, "=") != ERR_SUCCESS ||
        append_text(out, out_size, g_active_rules[index].route) !=
            ERR_SUCCESS ||
        (index + 1 < g_active_rule_count &&
         append_text(out, out_size, "\n") != ERR_SUCCESS))
      return ERR_LONG;
  }
  if (!out[0])
    printf_sn(out, out_size, "EMPTY");
  return ERR_SUCCESS;
}

int profiles_rule_replace(const profileRULE *rules, size_t count) {
  if ((!rules && count) || count > PROFILE_RULE_MAX)
    return ERR_INVALID_ARGS;
  profileRULE previous[PROFILE_RULE_MAX];
  memcpy(previous, g_active_rules,
         g_active_rule_count * sizeof(g_active_rules[0]));
  size_t previous_count = g_active_rule_count;
  memset(g_active_rules, 0, sizeof(g_active_rules));
  g_active_rule_count = count;
  for (size_t index = 0; index < count; index++) {
    if (!profiles_valid_process(rules[index].process) ||
        (strcmp(rules[index].route, "cache") != 0 &&
         strcmp(rules[index].route, "frequency") != 0)) {
      memcpy(g_active_rules, previous, sizeof(previous));
      g_active_rule_count = previous_count;
      return ERR_SYNTAX;
    }
    g_active_rules[index] = rules[index];
  }
  int result = write_active_rules();
  if (result != ERR_SUCCESS) {
    memcpy(g_active_rules, previous, sizeof(previous));
    g_active_rule_count = previous_count;
  }
  return result;
}

int profiles_rule_route(const char *process, int *partition) {
  if (!process || !partition)
    return ERR_INVALID_ARGS;
  if (!g_active_rules_loaded) {
    int result = load_active_rules();
    if (result != ERR_SUCCESS)
      return result;
  }
  for (size_t index = 0; index < g_active_rule_count; index++) {
    if (strcmp(g_active_rules[index].process, process) == 0) {
      *partition = strcmp(g_active_rules[index].route, "cache") == 0 ? 1 : 2;
      return ERR_SUCCESS;
    }
  }
  return ERR_MISSING;
}

int profiles_rule_count(void) {
  if (!g_active_rules_loaded && load_active_rules() != ERR_SUCCESS)
    return -1;
  return (int)g_active_rule_count;
}

int profiles_clear_active_rules(void) {
  memset(g_active_rules, 0, sizeof(g_active_rules));
  g_active_rule_count = 0;
  g_active_rules_loaded = 1;
  char path[384];
  int result = rules_path(path, sizeof(path));
  if (result != ERR_SUCCESS)
    return result;
  return unlink(path) == 0 || errno == ENOENT ? ERR_SUCCESS : ERR_IO;
}

void profiles_root_override(const char *root) {
  if (root && strlen(root) < sizeof(g_profile_root))
    printf_sn(g_profile_root, sizeof(g_profile_root), "%s", root);
  else
    g_profile_root[0] = '\0';
  g_active_rule_count = 0;
  g_active_rules_loaded = 0;
}

void profiles_root_reset(void) {
  g_profile_root[0] = '\0';
  g_active_rule_count = 0;
  g_active_rules_loaded = 0;
}