/*#include <stddef.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/file.h>
#include<string.h>
#include<malloc.h>
// Modify this struct.

struct kvdb_t {
    const char *path;
    int fd;
    int load_offset; 
    int initialized;
};

int kvdb_open(struct kvdb_t *db, const char *path);
int kvdb_put(struct kvdb_t *db, const char *key, const char *value);
int kvdb_get(struct kvdb_t *db, const char *key, char *buf, size_t length);
int kvdb_close(struct kvdb_t *db);
*/
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_SST 4096

struct mem_entry {
  char *key;
  char *value;
};

struct sst_meta {
  uint64_t off;
  uint64_t size;
  uint32_t count;
  uint32_t pad;
  uint64_t seq;
};

struct kvdb_t {
  const char *path;
  int fd;
  int initialized;
  pthread_mutex_t lock;

  struct mem_entry *mem;
  int mem_cnt;
  int mem_cap;

  struct sst_meta *sst;
  uint32_t sst_cnt;
  uint64_t gen;
  uint64_t data_end;
  uint64_t wal_end;
  uint64_t seen_epoch;
};

int kvdb_open(struct kvdb_t *db, const char *path);
int kvdb_put(struct kvdb_t *db, const char *key, const char *value);
int kvdb_get(struct kvdb_t *db, const char *key, char *buf, size_t length);
int kvdb_close(struct kvdb_t *db);