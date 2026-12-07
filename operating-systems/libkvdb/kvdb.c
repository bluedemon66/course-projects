#include "kvdb.h"

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define DB_MAGIC 0x4c534d31u
#define DB_VERSION 1u

#define WAL_MAGIC 0x57414c31u
#define WAL_TAIL_MAGIC 0x57454e44u
#define SST_TAIL_MAGIC 0x53535445u
#define MANIFEST_MAGIC 0x4d414e31u

#define HEADER_SIZE 512ULL
#define WAL_OFFSET HEADER_SIZE
#define WAL_LIMIT (1ULL * 1024 * 1024)
#define MANIFEST_OFFSET (WAL_OFFSET + WAL_LIMIT)
#define MANIFEST_SLOT_SIZE (256ULL * 1024)
#define MANIFEST_SLOTS 2ULL
#define DATA_OFFSET (MANIFEST_OFFSET + MANIFEST_SLOT_SIZE * MANIFEST_SLOTS)

#define MEM_LIMIT 2048
#define MAX_KV_LEN (16ULL * 1024 * 1024)

struct db_header {
  uint32_t magic;
  uint32_t version;
  uint64_t data_offset;
  uint64_t epoch;
};

struct wal_head {
  uint32_t magic;
  uint32_t key_len;
  uint32_t value_len;
  uint32_t pad;
  uint64_t checksum;
};

struct wal_tail {
  uint32_t magic;
  uint32_t pad;
  uint64_t checksum;
};

struct sst_rec_head {
  uint32_t key_len;
  uint32_t value_len;
  uint64_t checksum;
};

struct sst_footer {
  uint32_t magic;
  uint32_t count;
  uint64_t index_off;
  uint64_t total_size;
};

struct manifest_head {
  uint32_t magic;
  uint32_t version;
  uint64_t gen;
  uint64_t data_end;
  uint32_t sst_cnt;
  uint32_t pad;
  uint64_t checksum;
};

static uint64_t fnv_update(uint64_t h, const void *data, size_t n) {
  const unsigned char *p = data;
  for (size_t i = 0; i < n; i++) {
    h ^= p[i];
    h *= 1099511628211ULL;
  }
  return h;
}

static uint64_t mix64(uint64_t x) {
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ULL;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebULL;
  x ^= x >> 31;
  return x;
}
static uint64_t rec_checksum(uint32_t magic, uint32_t klen, uint32_t vlen,
                             const char *key, const char *value) {
  uint64_t h = 1469598103934665603ULL;
  h = fnv_update(h, &magic, sizeof(magic));
  h = fnv_update(h, &klen, sizeof(klen));
  h = fnv_update(h, &vlen, sizeof(vlen));
  h = fnv_update(h, key, klen);
  h = fnv_update(h, value, vlen);
  return mix64(h);
}

static uint64_t buffer_checksum_with_zero_field(unsigned char *buf, size_t n) {
  struct manifest_head *mh = (struct manifest_head *)buf;
  uint64_t old = mh->checksum;
  uint64_t h;
  mh->checksum = 0;
  h = mix64(fnv_update(1469598103934665603ULL, buf, n));
  mh->checksum = old;
  return h;
}

static char *xstrdup(const char *s) {
  size_t n = strlen(s);
  char *p = malloc(n + 1);
  if (!p)
    return NULL;
  memcpy(p, s, n + 1);
  return p;
}
static int pread_full(int fd, void *buf, size_t n, uint64_t off) {
  lseek(fd, (off_t)off, SEEK_SET);
  read(fd, buf, n);
  return 0;
}

static int pwrite_full(int fd, const void *buf, size_t n, uint64_t off) {
  lseek(fd, (off_t)off, SEEK_SET);
  write(fd, buf, n);
  return 0;
}

static void mem_clear(struct kvdb_t *db) {
  for (int i = 0; i < db->mem_cnt; i++) {
    free(db->mem[i].key);
    free(db->mem[i].value);
  }
  db->mem_cnt = 0;
}

static int mem_reserve(struct kvdb_t *db) {
  if (db->mem_cnt < db->mem_cap)
    return 0;
  int new_cap = db->mem_cap ? db->mem_cap * 2 : 64;
  struct mem_entry *p = realloc(db->mem, sizeof(*p) * (size_t)new_cap);
  if (!p)
    return -1;
  db->mem = p;
  db->mem_cap = new_cap;
  return 0;
}

static uint64_t hash_key(const char *s) {
  uint64_t h = 1469598103934665603ULL;

  while (*s) {
    h ^= (unsigned char)(*s);
    h *= 1099511628211ULL;
    s++;
  }

  return h;
}
static uint64_t findbucket(struct kvdb_t *db, const char *key) {
  uint64_t h = hash_key(key);
  return h % (uint64_t)db->mem_cap;
}
static int so_colli(struct kvdb_t *db, const char *key, const char *value,uint64_t bucket) {//presume no collision,just fill;
  free(db->mem[bucket].key);
  db->mem[bucket].key = xstrdup(key);
  return 0;
}
static int mem_put(struct kvdb_t *db, const char *key, const char *value) {
  
  uint64_t bucket = findbucket(db, key);
  db->mem_cnt=db->mem_cnt<bucket?bucket+1:db->mem_cnt;
  mem_reserve(db);
  if (strcmp(db->mem[bucket].key, key) == 0) {
    char *nv = xstrdup(value);
    if (!nv)
      return -1;
    free(db->mem[bucket].value);
    db->mem[bucket].value = nv;
    return 0;
  }else{
    so_colli(db, key, value, bucket);
  }
  return -1;
}

static const char *mem_get(struct kvdb_t *db, const char *key) {
  uint64_t bucket = findbucket(db, key);
  if (strcmp(db->mem[bucket].key, key) == 0) {
    return db->mem[bucket].value;
  }
  return NULL;
}

static int cmp_mem_entry(const void *a, const void *b) {
  const struct mem_entry *x = a;
  const struct mem_entry *y = b;
  return strcmp(x->key, y->key);
}

static int cmp_key_bytes(const char *a, size_t alen, const char *b,
                         size_t blen) {
  size_t n = alen < blen ? alen : blen;
  int c = memcmp(a, b, n);
  if (c != 0)
    return c;
  if (alen < blen)
    return -1;
  if (alen > blen)
    return 1;
  return 0;
}

static uint64_t manifest_slot_off(int slot) {
  return MANIFEST_OFFSET + (uint64_t)slot * MANIFEST_SLOT_SIZE;
}

static int read_header(struct kvdb_t *db, struct db_header *hdr) {
  if (pread_full(db->fd, hdr, sizeof(*hdr), 0) != 0)
    return -1;
  if (hdr->magic != DB_MAGIC || hdr->version != DB_VERSION ||
      hdr->data_offset != DATA_OFFSET)
    return -1;
  return 0;
}

static int read_epoch(struct kvdb_t *db, uint64_t *epoch) {
  return pread_full(db->fd, epoch, sizeof(*epoch),
                    offsetof(struct db_header, epoch));
}

static int bump_epoch(struct kvdb_t *db) {
  uint64_t e = 0;
  if (read_epoch(db, &e) != 0)
    return -1;
  e++;
  if (pwrite_full(db->fd, &e, sizeof(e), offsetof(struct db_header, epoch)) !=
      0) {
    return -1;
  }
  db->seen_epoch = e;
  return 0;
}

static int manifest_slot_valid(int fd, int slot, uint64_t *gen_out) {
  unsigned char *buf = malloc(MANIFEST_SLOT_SIZE);
  if (!buf)
    return 0;
  if (pread_full(fd, buf, MANIFEST_SLOT_SIZE, manifest_slot_off(slot)) != 0) {
    free(buf);
    return 0;
  }
  struct manifest_head *mh = (struct manifest_head *)buf;
  int ok = 0;
  if (mh->magic == MANIFEST_MAGIC && mh->version == DB_VERSION &&
      mh->sst_cnt <= MAX_SST &&
      mh->checksum ==
          buffer_checksum_with_zero_field(buf, MANIFEST_SLOT_SIZE)) {
    ok = 1;
    *gen_out = mh->gen;
  }
  free(buf);
  return ok;
}

static int load_manifest_slot(struct kvdb_t *db, int slot) {
  unsigned char *buf = malloc(MANIFEST_SLOT_SIZE);
  if (!buf)
    return -1;
  if (pread_full(db->fd, buf, MANIFEST_SLOT_SIZE, manifest_slot_off(slot)) !=
      0) {
    free(buf);
    return -1;
  }
  struct manifest_head *mh = (struct manifest_head *)buf;
  if (mh->magic != MANIFEST_MAGIC || mh->version != DB_VERSION ||
      mh->sst_cnt > MAX_SST ||
      mh->checksum !=
          buffer_checksum_with_zero_field(buf, MANIFEST_SLOT_SIZE)) {
    free(buf);
    return -1;
  }
  struct sst_meta *metas =
      (struct sst_meta *)(buf + sizeof(struct manifest_head));
  db->gen = mh->gen;
  db->data_end = mh->data_end < DATA_OFFSET ? DATA_OFFSET : mh->data_end;
  db->sst_cnt = mh->sst_cnt;
  memcpy(db->sst, metas, sizeof(struct sst_meta) * (size_t)db->sst_cnt);
  free(buf);
  return 0;
}

static int load_manifest(struct kvdb_t *db) {
  uint64_t g0 = 0, g1 = 0;
  int v0 = manifest_slot_valid(db->fd, 0, &g0);
  int v1 = manifest_slot_valid(db->fd, 1, &g1);
  if (!v0 && !v1)
    return -1;
  int slot = (v0 && (!v1 || g0 >= g1)) ? 0 : 1;
  return load_manifest_slot(db, slot);
}

static int save_manifest(struct kvdb_t *db) {
  unsigned char *buf = calloc(1, MANIFEST_SLOT_SIZE);
  if (!buf)
    return -1;
  struct manifest_head *mh = (struct manifest_head *)buf;
  struct sst_meta *metas =
      (struct sst_meta *)(buf + sizeof(struct manifest_head));

  uint64_t new_gen = db->gen + 1;
  int slot = (int)(new_gen & 1ULL);

  mh->magic = MANIFEST_MAGIC;
  mh->version = DB_VERSION;
  mh->gen = new_gen;
  mh->data_end = db->data_end;
  mh->sst_cnt = db->sst_cnt;
  memcpy(metas, db->sst, sizeof(struct sst_meta) * (size_t)db->sst_cnt);
  mh->checksum = buffer_checksum_with_zero_field(buf, MANIFEST_SLOT_SIZE);

  int ret = 0;
  if (pwrite_full(db->fd, buf, MANIFEST_SLOT_SIZE, manifest_slot_off(slot)) !=
          0 ||
      fsync(db->fd) != 0)
    ret = -1;
  else
    db->gen = new_gen;

  free(buf);
  return ret;
}

static int clear_wal(struct kvdb_t *db) {
  char zero[65536];
  memset(zero, 0, sizeof(zero));

  uint64_t off = WAL_OFFSET;
  uint64_t left = WAL_LIMIT;
  while (left > 0) {
    size_t n = left > sizeof(zero) ? sizeof(zero) : (size_t)left;
    if (pwrite_full(db->fd, zero, n, off) != 0)
      return -1;
    off += n;
    left -= n;
  }
  if (fsync(db->fd) != 0)
    return -1;
  db->wal_end = WAL_OFFSET;
  return 0;
}

static int read_wal_record(struct kvdb_t *db, uint64_t off, char **key_out,
                           char **value_out, uint64_t *next_out) {
  struct wal_head h;
  struct wal_tail t;
  char *key = NULL;
  char *value = NULL;
  uint64_t tail_off;
  uint64_t sum;

  if (off + sizeof(h) > WAL_OFFSET + WAL_LIMIT)
    return 0;
  if (pread_full(db->fd, &h, sizeof(h), off) != 0)
    return 0;
  if (h.magic != WAL_MAGIC)
    return 0;
  if (h.key_len > MAX_KV_LEN || h.value_len > MAX_KV_LEN)
    return 0;
  if (off + sizeof(h) + h.key_len + h.value_len + sizeof(t) >
      WAL_OFFSET + WAL_LIMIT) {
    return 0;
  }

  key = malloc((size_t)h.key_len + 1);
  value = malloc((size_t)h.value_len + 1);
  if (!key || !value) {
    free(key);
    free(value);
    return 0;
  }

  if (pread_full(db->fd, key, h.key_len, off + sizeof(h)) != 0 ||
      pread_full(db->fd, value, h.value_len, off + sizeof(h) + h.key_len) !=
          0) {
    free(key);
    free(value);
    return 0;
  }
  key[h.key_len] = '\0';
  value[h.value_len] = '\0';

  tail_off = off + sizeof(h) + h.key_len + h.value_len;
  if (pread_full(db->fd, &t, sizeof(t), tail_off) != 0) {
    free(key);
    free(value);
    return 0;
  }

  sum = rec_checksum(WAL_MAGIC, h.key_len, h.value_len, key, value);
  if (t.magic != WAL_TAIL_MAGIC || h.checksum != sum || t.checksum != sum) {
    free(key);
    free(value);
    return 0;
  }

  *key_out = key;
  *value_out = value;
  *next_out = tail_off + sizeof(t);
  return 1;
}

static int replay_wal(struct kvdb_t *db) {
  uint64_t off = WAL_OFFSET;
  mem_clear(db);

  while (1) {
    char *key = NULL;
    char *value = NULL;
    uint64_t next = off;
    int ok = read_wal_record(db, off, &key, &value, &next);
    if (!ok)
      break;
    if (mem_put(db, key, value) != 0) {
      free(key);
      free(value);
      return -1;
    }
    free(key);
    free(value);
    off = next;
  }
  db->wal_end = off;
  return 0;
}

static int refresh_state(struct kvdb_t *db) {
  if (load_manifest(db) != 0)
    return -1;
  if (replay_wal(db) != 0)
    return -1;
  if (read_epoch(db, &db->seen_epoch) != 0)
    db->seen_epoch = 0;
  return 0;
}

static int maybe_refresh(struct kvdb_t *db) {
  uint64_t e = 0;
  if (read_epoch(db, &e) != 0)
    return -1;
  if (e != db->seen_epoch)
    return refresh_state(db);
  return 0;
}

static int init_file(struct kvdb_t *db) {
  struct db_header hdr;
  memset(&hdr, 0, sizeof(hdr));
  hdr.magic = DB_MAGIC;
  hdr.version = DB_VERSION;
  hdr.data_offset = DATA_OFFSET;
  hdr.epoch = 1;

  db->gen = 0;
  db->data_end = DATA_OFFSET;
  db->sst_cnt = 0;
  db->wal_end = WAL_OFFSET;
  db->seen_epoch = hdr.epoch;
  mem_clear(db);

  if (ftruncate(db->fd, (off_t)DATA_OFFSET) != 0)
    return -1;
  if (pwrite_full(db->fd, &hdr, sizeof(hdr), 0) != 0)
    return -1;
  if (clear_wal(db) != 0)
    return -1;
  if (save_manifest(db) != 0)
    return -1;
  return fsync(db->fd);
}

static int check_or_init_file(struct kvdb_t *db) {
  struct stat st;
  struct db_header hdr;
  if (fstat(db->fd, &st) != 0)
    return -1;
  if (st.st_size < (off_t)DATA_OFFSET)
    return init_file(db);
  if (read_header(db, &hdr) != 0)
    return init_file(db);
  return refresh_state(db);
}

static int append_wal(struct kvdb_t *db, const char *key, const char *value) {
  struct wal_head h;
  struct wal_tail t;
  uint32_t klen = (uint32_t)strlen(key);
  uint32_t vlen = (uint32_t)strlen(value);
  uint64_t need = sizeof(h) + (uint64_t)klen + vlen + sizeof(t);
  uint64_t sum;

  if ((uint64_t)klen > MAX_KV_LEN || (uint64_t)vlen > MAX_KV_LEN)
    return -1;
  if (need > WAL_LIMIT)
    return -1;
  if (db->wal_end + need > WAL_OFFSET + WAL_LIMIT)
    return -2;

  sum = rec_checksum(WAL_MAGIC, klen, vlen, key, value);
  memset(&h, 0, sizeof(h));
  h.magic = WAL_MAGIC;
  h.key_len = klen;
  h.value_len = vlen;
  h.checksum = sum;
  memset(&t, 0, sizeof(t));
  t.magic = WAL_TAIL_MAGIC;
  t.checksum = sum;

  uint64_t off = db->wal_end;
  if (pwrite_full(db->fd, &h, sizeof(h), off) != 0)
    return -1;
  off += sizeof(h);
  if (pwrite_full(db->fd, key, klen, off) != 0)
    return -1;
  off += klen;
  if (pwrite_full(db->fd, value, vlen, off) != 0)
    return -1;
  off += vlen;
  if (pwrite_full(db->fd, &t, sizeof(t), off) != 0)
    return -1;
  off += sizeof(t);

  if (fsync(db->fd) != 0)
    return -1;
  db->wal_end = off;
  return 0;
}

static int write_sstable(struct kvdb_t *db, struct sst_meta *out) {
  uint64_t off = db->data_end;
  uint64_t cur = off;
  uint64_t *index = NULL;
  struct sst_footer footer;
  if (db->mem_cnt == 0)
    return -1;
  qsort(db->mem, (size_t)db->mem_cnt, sizeof(db->mem[0]), cmp_mem_entry);
  index = malloc(sizeof(uint64_t) * (size_t)db->mem_cnt);
  if (!index)
    return -1;

  for (int i = 0; i < db->mem_cnt; i++) {
    struct sst_rec_head rh;
    uint32_t klen = (uint32_t)strlen(db->mem[i].key);
    uint32_t vlen = (uint32_t)strlen(db->mem[i].value);
    index[i] = cur;

    memset(&rh, 0, sizeof(rh));
    rh.key_len = klen;
    rh.value_len = vlen;
    rh.checksum = rec_checksum(0, klen, vlen, db->mem[i].key, db->mem[i].value);

    if (pwrite_full(db->fd, &rh, sizeof(rh), cur) != 0)
      goto fail;
    cur += sizeof(rh);
    if (pwrite_full(db->fd, db->mem[i].key, klen, cur) != 0)
      goto fail;
    cur += klen;
    if (pwrite_full(db->fd, db->mem[i].value, vlen, cur) != 0)
      goto fail;
    cur += vlen;
  }

  uint64_t index_off = cur;
  if (pwrite_full(db->fd, index, sizeof(uint64_t) * (size_t)db->mem_cnt, cur) !=
      0)
    goto fail;
  cur += sizeof(uint64_t) * (uint64_t)db->mem_cnt;

  memset(&footer, 0, sizeof(footer));
  footer.magic = SST_TAIL_MAGIC;
  footer.count = (uint32_t)db->mem_cnt;
  footer.index_off = index_off;
  footer.total_size = cur + sizeof(footer) - off;

  if (pwrite_full(db->fd, &footer, sizeof(footer), cur) != 0)
    goto fail;
  cur += sizeof(footer);
  if (fsync(db->fd) != 0)
    goto fail;

  out->off = off;
  out->size = cur - off;
  out->count = (uint32_t)db->mem_cnt;
  out->seq = db->gen + 1;
  db->data_end = cur;
  free(index);
  return 0;

fail:
  free(index);
  return -1;
}

static int flush_memtable(struct kvdb_t *db) {
  struct sst_meta meta;
  if (db->mem_cnt == 0)
    return clear_wal(db);
  if (db->sst_cnt >= MAX_SST)
    return -1;
  if (write_sstable(db, &meta) != 0)
    return -1;
  db->sst[db->sst_cnt++] = meta;
  if (save_manifest(db) != 0)
    return -1;
  if (clear_wal(db) != 0)
    return -1;
  mem_clear(db);
  return 0;
}

static int sst_read_key(struct kvdb_t *db, uint64_t rec_off, char **key_out,
                        uint32_t *klen_out, struct sst_rec_head *rh_out) {
  struct sst_rec_head rh;
  char *key;
  if (pread_full(db->fd, &rh, sizeof(rh), rec_off) != 0)
    return -1;
  if (rh.key_len > MAX_KV_LEN || rh.value_len > MAX_KV_LEN)
    return -1;
  key = malloc((size_t)rh.key_len + 1);
  if (!key)
    return -1;
  if (pread_full(db->fd, key, rh.key_len, rec_off + sizeof(rh)) != 0) {
    free(key);
    return -1;
  }
  key[rh.key_len] = '\0';
  *key_out = key;
  *klen_out = rh.key_len;
  *rh_out = rh;
  return 0;
}

static int sst_get(struct kvdb_t *db, struct sst_meta *meta, const char *key,
                   char *buf, size_t length) {
  struct sst_footer footer;
  size_t key_len = strlen(key);
  int l, r;

  if (meta->size < sizeof(footer))
    return -1;
  if (pread_full(db->fd, &footer, sizeof(footer),
                 meta->off + meta->size - sizeof(footer)) != 0) {
    return -1;
  }
  if (footer.magic != SST_TAIL_MAGIC || footer.count != meta->count)
    return -1;

  l = 0;
  r = (int)footer.count - 1;
  while (l <= r) {
    int mid = l + (r - l) / 2;
    uint64_t rec_off;
    char *mid_key = NULL;
    uint32_t mid_len = 0;
    struct sst_rec_head rh;
    int c;

    if (pread_full(db->fd, &rec_off, sizeof(rec_off),
                   footer.index_off + (uint64_t)mid * sizeof(uint64_t)) != 0) {
      return -1;
    }
    if (sst_read_key(db, rec_off, &mid_key, &mid_len, &rh) != 0)
      return -1;
    c = cmp_key_bytes(key, key_len, mid_key, mid_len);

    if (c == 0) {
      char *value = malloc((size_t)rh.value_len + 1);
      if (!value) {
        free(mid_key);
        return -1;
      }
      if (pread_full(db->fd, value, rh.value_len,
                     rec_off + sizeof(rh) + rh.key_len) != 0) {
        free(mid_key);
        free(value);
        return -1;
      }
      value[rh.value_len] = '\0';
      uint64_t sum = rec_checksum(0, rh.key_len, rh.value_len, mid_key, value);
      if (sum != rh.checksum) {
        free(mid_key);
        free(value);
        return -1;
      }
      size_t copy_len = rh.value_len;
      if (copy_len >= length)
        copy_len = length - 1;
      memcpy(buf, value, copy_len);
      buf[copy_len] = '\0';
      free(mid_key);
      free(value);
      return (int)copy_len;
    }

    free(mid_key);
    if (c < 0)
      r = mid - 1;
    else
      l = mid + 1;
  }
  return -1;
}

static int map_put(struct kvdb_t *db, const char *key, const char *value) {
  int ret = append_wal(db, key, value);
  if (ret == -2) {
    if (flush_memtable(db) != 0)
      return -1;
    ret = append_wal(db, key, value);
  }
  if (ret != 0)
    return -1;
  if (mem_put(db, key, value) != 0)
    return -1;
  if (db->mem_cnt >= MEM_LIMIT)
    return flush_memtable(db);
  return 0;
}

static int map_get(struct kvdb_t *db, const char *key, char *buf,
                   size_t length) {
  const char *v = mem_get(db, key);
  if (v) {
    size_t n = strlen(v);
    if (n >= length)
      n = length - 1;
    memcpy(buf, v, n);
    buf[n] = '\0';
    return (int)n;
  }

  for (int i = (int)db->sst_cnt - 1; i >= 0; i--) {
    int ret = sst_get(db, &db->sst[i], key, buf, length);
    if (ret >= 0)
      return ret;
  }
  return -1;
}

int kvdb_open(struct kvdb_t *db, const char *path) {
  if (!db || !path)
    return -1;

  memset(db, 0, sizeof(*db));
  db->fd = -1;
  db->path = path;
  db->sst = calloc(MAX_SST, sizeof(struct sst_meta));
  if (!db->sst)
    return -1;

  if (pthread_mutex_init(&db->lock, NULL) != 0) {
    free(db->sst);
    db->sst = NULL;
    return -1;
  }

  db->fd = open(path, O_CREAT | O_RDWR, 0666);
  if (db->fd < 0) {
    pthread_mutex_destroy(&db->lock);
    free(db->sst);
    db->sst = NULL;
    return -1;
  }

  flock(db->fd, LOCK_EX);
  if (check_or_init_file(db) != 0) {
    flock(db->fd, LOCK_UN);
    close(db->fd);
    db->fd = -1;
    mem_clear(db);
    free(db->mem);
    free(db->sst);
    pthread_mutex_destroy(&db->lock);
    return -1;
  }
  flock(db->fd, LOCK_UN);

  db->initialized = 1;
  return 0;
}

int kvdb_put(struct kvdb_t *db, const char *key, const char *value) {
  int ret;
  if (!db || db->fd < 0 || !key || !value)
    return -1;

  pthread_mutex_lock(&db->lock);
  flock(db->fd, LOCK_EX);

  ret = maybe_refresh(db);
  if (ret == 0)
    ret = map_put(db, key, value);
  if (ret == 0)
    ret = bump_epoch(db);

  flock(db->fd, LOCK_UN);
  pthread_mutex_unlock(&db->lock);
  return ret == 0 ? 0 : -1;
}

int kvdb_get(struct kvdb_t *db, const char *key, char *buf, size_t length) {
  int ret;
  if (!db || db->fd < 0 || !key || !buf || length == 0)
    return -1;

  pthread_mutex_lock(&db->lock);
  flock(db->fd, LOCK_EX);

  if (maybe_refresh(db) != 0) {
    flock(db->fd, LOCK_UN);
    pthread_mutex_unlock(&db->lock);
    return -1;
  }

  ret = map_get(db, key, buf, length);

  flock(db->fd, LOCK_UN);
  pthread_mutex_unlock(&db->lock);
  return ret;
}

int kvdb_close(struct kvdb_t *db) {
  if (!db || !db->initialized)
    return -1;

  pthread_mutex_lock(&db->lock);
  if (db->fd >= 0) {
    close(db->fd);
    db->fd = -1;
  }
  mem_clear(db);
  free(db->mem);
  db->mem = NULL;
  db->mem_cap = 0;
  free(db->sst);
  db->sst = NULL;
  db->sst_cnt = 0;
  db->initialized = 0;
  pthread_mutex_unlock(&db->lock);
  pthread_mutex_destroy(&db->lock);
  return 0;
}
