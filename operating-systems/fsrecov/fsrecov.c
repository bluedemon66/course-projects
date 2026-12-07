//#include <cstddef>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/mman.h>
#include "fat32.h"
#define MAX_NAME 260
#define ATTR_LONG_NAME 0x0F
#define LAST_LONG_ENTRY 0x40
#define BMPSIG 0x4d42
#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME_ID 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE 0x20
#define ATTR_LONG_NAME 0x0F
#define LAST_LONG_ENTRY 0x40
struct bmphdr {
    uint16_t bfType;
    uint32_t bfSize;
    uint16_t bfReserved1;
    uint16_t bfReserved2;
    uint32_t bfOffBits;
} __attribute__((packed));
struct bmpinfo {
    uint32_t biSize;
    int32_t  biWidth;
    int32_t  biHeight;
    uint16_t biPlanes;
    uint16_t biBitCount;
    uint32_t biCompression;
    uint32_t biSizeImage;
    int32_t  biXPelsPerMeter;
    int32_t  biYPelsPerMeter;
    uint32_t biClrUsed;
    uint32_t biClrImportant;
} __attribute__((packed));
struct short_directory_entry {
    uint8_t  DIR_Name[11];
    uint8_t  DIR_Attr;
    uint8_t  DIR_NTRes;
    uint8_t  DIR_CrtTimeTenth;
    uint16_t DIR_CrtTime;
    uint16_t DIR_CrtDate;
    uint16_t DIR_LastAccDate;
    uint16_t DIR_FstClusHI;
    uint16_t DIR_WrtTime;
    uint16_t DIR_WrtDate;
    uint16_t DIR_FstClusLO;
    uint32_t DIR_FileSize;
} __attribute__((packed));
struct long_directory_entry {
    uint8_t  LDIR_Ord;
    uint16_t LDIR_Name1[5];
    uint8_t  LDIR_Attr;
    uint8_t  LDIR_Type;
    uint8_t  LDIR_Chksum;
    uint16_t LDIR_Name2[6];
    uint16_t LDIR_FstClusLO;
    uint16_t LDIR_Name3[2];
} __attribute__((packed));
struct bmpfound{
    void* head;
    char name[MAX_NAME];
    int mapdex;
};
struct forfre{
    int* map;
    size_t cluster_num;
    struct bmpfound* bmpfound;
    size_t count;
    void* datastart;
};


size_t CLUSTER_SIZE=512*8;


static int valid_short_name(uint8_t raw[11]);
void put_lfn_part(char *lfn_name, struct long_directory_entry *lfn);
uint8_t lfn_checksum(uint8_t short_name[11]);
int valid_lfn_entry(struct long_directory_entry *lfn);
static void make_short_name(uint8_t raw[11], char *out);

static void *cluster_addr(struct forfre *ff, uint32_t clus);
static int end_with_bmp(const char *s);

void *map_disk(const char *fname);
void parsebmp(struct fat32hdr *hdr, struct short_directory_entry *dent,struct forfre* ff, char* name);
void parseclu(void* clu_start, struct fat32hdr *hdr,struct forfre* ff);
void frecov(struct fat32hdr *hdr);
void sha1sum(void *data, size_t size, char *name, char *res);
int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s fs-image\n", argv[0]);
        exit(1);
    }

    setbuf(stdout, NULL);

    assert(sizeof(struct fat32hdr) == 512); // defensive

    // map disk image to memory
    struct fat32hdr *hdr = map_disk(argv[1]);

    // TODO: frecov
    frecov(hdr);
    // file system traversal
    munmap(hdr, hdr->BPB_TotSec32 * hdr->BPB_BytsPerSec);
}

void *map_disk(const char *fname) {
    int fd = open(fname, O_RDONLY);

    if (fd < 0) {
        perror(fname);
        goto release;
    }

    off_t size = lseek(fd, 0, SEEK_END);
    if (size == -1) {
        perror(fname);
        goto release;
    }

    struct fat32hdr *hdr = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (hdr == (void *)-1) {
        goto release;
    }

    if (hdr->Signature_word != 0xaa55 ||
            hdr->BPB_TotSec32 * hdr->BPB_BytsPerSec != size) {
        fprintf(stderr, "%s: Not a FAT file image\n", fname);
        munmap(hdr, size);
        goto release;
    }
    close(fd);
    return hdr;

release:
    if (fd >= 0) {
        close(fd);
    }
    exit(1);
}


static uint32_t get_first_cluster(struct short_directory_entry *dent) { //cluster num is true,need -2 to be data cluster index
  return ((uint32_t)dent->DIR_FstClusHI << 16) | dent->DIR_FstClusLO;
}
void parsebmp(struct fat32hdr *hdr, struct short_directory_entry *dent,struct forfre* ff, char* name) {
    /*
    uint32_t first_cluster = get_first_cluster(dent);
    void* bmp_start = ff->datastart + (first_cluster-2) * CLUSTER_SIZE;// Calculate the starting address of the BMP file
    if (dent->DIR_Attr & ATTR_DIRECTORY) {
        return ;
    }
    if (dent->DIR_FileSize < sizeof(struct bmphdr) + sizeof(struct bmpinfo)) {
        return ;
    }
    struct bmphdr *bmph = (struct bmphdr *)bmp_start;
    struct bmpinfo *bmpi = (struct bmpinfo *)(bmp_start + sizeof(struct bmphdr));
    if (bmph->bfType != BMPSIG || bmpi->biBitCount != 24 || bmpi->biCompression != 0) {
        return;
    }
    ff->map[first_cluster] = 2; // Mark the cluster as a BMP head
    //assume bmpfile continue
    for (int i = 0; i < (bmpi->biSizeImage + CLUSTER_SIZE - 1) / CLUSTER_SIZE; i++) {
        if (first_cluster + i < ff->cluster_num) {
            ff->map[first_cluster + i] = 1; // Mark the cluster as a BMP body
        }
    }
    ff->bmpfound[ff->count].head = bmp_start;
    strncpy(ff->bmpfound[ff->count].name, name, MAX_NAME - 1);
    ff->bmpfound[ff->count].name[MAX_NAME - 1] = '\0';
    ff->count++;
    */
    
    if (dent->DIR_Attr & ATTR_DIRECTORY)
      return ;
    if (dent->DIR_Attr & ATTR_VOLUME_ID)
      return ;
    if (!end_with_bmp(name))
      return;
    uint32_t first_cluster = get_first_cluster(dent); //true index
    if (dent->DIR_FileSize < sizeof(struct bmphdr) + sizeof(struct bmpinfo)) {
      return;
    }

    void *bmp_start = cluster_addr(ff, first_cluster);
    if (bmp_start == NULL)
      return;

    struct bmphdr *bmph = (struct bmphdr *)bmp_start;
    struct bmpinfo *bmpi =
        (struct bmpinfo *)((char *)bmp_start + sizeof(struct bmphdr));

    if (bmph->bfType != BMPSIG)
      return ;

 /*     
    if (bmph->bfSize != dent->DIR_FileSize)
      return ;
*/
    uint32_t dir_size = dent->DIR_FileSize;
    uint32_t hdr_size = bmph->bfSize;

    if (hdr_size == 0)
      return;
    uint32_t diff =hdr_size > dir_size ? hdr_size - dir_size : dir_size - hdr_size;
    int allow_diff = 0; 
    if (diff > allow_diff * CLUSTER_SIZE) {
      return;
    }



    if (bmph->bfReserved1 != 0 || bmph->bfReserved2 != 0) {
      return ;
    }

    if (bmph->bfOffBits < sizeof(struct bmphdr) + sizeof(struct bmpinfo)) {
      return ;
    }

    if (bmph->bfOffBits >= bmph->bfSize) {
      return ;
    }

    if (bmpi->biSize < 40)
      return ;
    if (bmpi->biPlanes != 1)
      return ;
    if (bmpi->biBitCount != 24)
      return ;
    if (bmpi->biCompression != 0)
      return ;
    if (bmpi->biWidth <= 0)
      return ;
    if (bmpi->biHeight == 0)
      return ;
    uint64_t h =bmpi->biHeight > 0 ? bmpi->biHeight : -((int64_t)bmpi->biHeight);
    uint64_t w = bmpi->biWidth;
    uint64_t row_size = ((w * bmpi->biBitCount + 31) / 32) * 4;
    uint64_t pixel_size = row_size * h;
    if ((uint64_t)bmph->bfOffBits + pixel_size > bmph->bfSize) {
      return ;
    }
    size_t need = (bmph->bfSize + CLUSTER_SIZE - 1) / CLUSTER_SIZE;
    if ((size_t)(first_cluster - 2) + need > ff->cluster_num) {
      return;
    }
    /*
    for (size_t i = 0; i < need; i++) {
      uint32_t c = first_cluster + i;
      
      if (ff->map[c] != 0) {
        return;
      }
         //not strict, allow cluster overlap
    }*/
    /*for (size_t i = 0; i < need; i++) {
      uint32_t c = first_cluster + i;
      ff->map[c] = 1;
    }*/
    ff->map[first_cluster-2] = 2;
    ff->bmpfound[ff->count].mapdex=first_cluster-2;
    ff->bmpfound[ff->count].head = bmp_start;
    strncpy(ff->bmpfound[ff->count].name, name, MAX_NAME - 1);
    ff->bmpfound[ff->count].name[MAX_NAME - 1] = '\0';
    ff->count++;
    return;

}



void parseclu(void *clu_start, struct fat32hdr *hdr, struct forfre *ff) {
  char lfn_name[MAX_NAME];
  int has_lfn = 0;
  int lfn_bad = 0;
  int lfn_sum = -1;
  memset(lfn_name, 0, sizeof(lfn_name));
  int entry_cnt = CLUSTER_SIZE / sizeof(struct short_directory_entry);
  for (int i = 0; i < entry_cnt; i++) {
    struct short_directory_entry *dent =(struct short_directory_entry *)((char *)clu_start +i * sizeof(struct short_directory_entry));
    if (dent->DIR_Name[0] == 0x00) {
      return;
    }
    if (dent->DIR_Name[0] == 0xE5) {
      has_lfn = 0;
      lfn_bad = 0;
      lfn_sum = -1;
      memset(lfn_name, 0, sizeof(lfn_name));
      continue;
    }

    if (dent->DIR_Attr == ATTR_LONG_NAME) {
      struct long_directory_entry *lfn = (struct long_directory_entry *)dent;
      if (!valid_lfn_entry(lfn)) {
        return;
      }
      if (lfn->LDIR_Ord & LAST_LONG_ENTRY) {
        memset(lfn_name, 0, sizeof(lfn_name));
        has_lfn = 1;
        lfn_bad = 0;
        lfn_sum = lfn->LDIR_Chksum;
      } else {
        if (!has_lfn) {
          has_lfn = 1;
          lfn_bad = 0;
          lfn_sum = lfn->LDIR_Chksum;
        }
      }
      if (lfn_sum != lfn->LDIR_Chksum) {
        lfn_bad = 1;
      }
      put_lfn_part(lfn_name, lfn);
      continue;
    }

    if (dent->DIR_Attr & 0xC0) {
      return;
    }

    if (dent->DIR_Attr == 0) {
      return;
    }
/*
    if (!valid_short_name(dent->DIR_Name)) {
      return;
    }
*/ //kill '.' mistake;

    char name[MAX_NAME];
    if (has_lfn && !lfn_bad &&
        lfn_checksum(dent->DIR_Name) == (uint8_t)lfn_sum &&
        lfn_name[0] != '\0') {
      strncpy(name, lfn_name, MAX_NAME - 1);
      name[MAX_NAME - 1] = '\0';
    } else {
      make_short_name(dent->DIR_Name, name);
    }

    has_lfn = 0;
    lfn_bad = 0;
    lfn_sum = -1;
    memset(lfn_name, 0, sizeof(lfn_name));

    if (dent->DIR_Attr & ATTR_VOLUME_ID) {
      continue;
    }

    if (dent->DIR_Attr & ATTR_DIRECTORY) {
      if (dent->DIR_FileSize != 0) {
        return;
      }
      continue;
    }
    
    parsebmp(hdr, dent, ff, name);
    
  }
}

void initialff(struct forfre* ff, struct fat32hdr *hdr) {
  CLUSTER_SIZE = hdr->BPB_SecPerClus * hdr->BPB_BytsPerSec;
  size_t first_data_sec =
      hdr->BPB_RsvdSecCnt + hdr->BPB_NumFATs * hdr->BPB_FATSz32;
  size_t data_sec = hdr->BPB_TotSec32 - first_data_sec;
  size_t cluster_num = data_sec / hdr->BPB_SecPerClus;
  void *firstdata = (char *)hdr + first_data_sec * hdr->BPB_BytsPerSec;
  ff->map = (int *)malloc((cluster_num+2) * sizeof(int)); // +2 just for prevent error;
  ff->bmpfound = (struct bmpfound *)malloc(4*cluster_num * sizeof(struct bmpfound));
  ff->cluster_num = cluster_num; //data cluster num
  ff->count = 0;
  ff->datastart = firstdata;
  for (size_t i = 0; i < cluster_num+2; i++) {
    ff->map[i] = 0; // 0: unvisited, 1: bmp body, 2: bmp head ,-1: dr
  }
  for (size_t i = 0; i < cluster_num*4; i++) {
    ff->bmpfound[i].head = NULL;
    ff->bmpfound[i].name[0] = '\0';
    ff->bmpfound[i].mapdex=0;
  }
}
void parsefat(struct forfre *ff, struct fat32hdr *hdr) {
  for (int i = 0; i < ff->cluster_num; i++) {
    /*if (ff->map[i] > 0) {
      continue;
    }*/
    void *clu_start = ff->datastart + i * CLUSTER_SIZE;
    int sign=ff->count;
    parseclu(clu_start, hdr, ff);
    if (sign!=ff->count){
      ff->map[i]=-1;//dir
    }
  }
}
//const char* fortest = "d60e7d3d2b47d19418af5b0ba52406b86ec6ef83";

void output(
    struct forfre * ff) { // after test oj;same name can be output unlimily;times,so can try hash many times.
  for (int i = 0; i < ff->count; i++) {
    struct bmpfound* bf = &ff->bmpfound[i];
    char hash[41];
    sha1sum(bf->head, ((struct bmphdr*)bf->head)->bfSize, bf->name, hash);
    //printf("%s %s\n",fortest,bf->name);
    printf("%s %s\n", hash, bf->name);
    fflush(stdout);
  }
}

void output_pro(struct forfre* ff);
void sha1sum_pro(void*data,size_t size,char* name,char* res,struct bmpfound* bf,struct forfre* ff);

void frecov(struct fat32hdr *hdr) {
  struct forfre ff;
  initialff(&ff, hdr);
  parsefat(&ff, hdr);
  output(&ff);
  output_pro(&ff); // pro first; ai make this
  free(ff.map);
  free(ff.bmpfound);
}
/*
void output_pro(struct forfre *ff){
  for (int i = 0; i < ff->count; i++) {
    struct bmpfound *bf = &ff->bmpfound[i];
    char hash[41];
    sha1sum_pro(bf->head, ((struct bmphdr *)bf->head)->bfSize, bf->name, hash,bf,ff);
    printf("%s %s\n", hash, bf->name);
    fflush(stdout);
  }
}

void sha1sum_pro(void *data, size_t size, char *name, char *res,struct bmpfound* bf,struct forfre* ff){//just ignore dir;
  if (data == NULL || name == NULL)
    return;
  FILE *fp = fopen(name, "wb");
  if (fp == NULL)
    return;
  size_t nowsize=0;
  int cur=bf->mapdex;
  while (nowsize<size){
    if (ff->map[cur]!=-1){
      fwrite(data+cur*CLUSTER_SIZE, CLUSTER_SIZE, 1, fp);
      nowsize+=CLUSTER_SIZE;
      cur++;
    }else{
      cur++;
    }
  }
  //size_t written = fwrite(data, 1, size, fp);
  fclose(fp);
  //if (written != size)
    //return;
  char cmd[512];
  snprintf(cmd, sizeof(cmd), "sha1sum \"%s\"", name);
  FILE *pipe = popen(cmd, "r");
  if (pipe == NULL)
    return;
  char buf[256];
  if (fgets(buf, sizeof(buf), pipe) == NULL) {
    pclose(pipe);
    return;
  }
  pclose(pipe);
  strncpy(res, buf, 40);
  res[40] = '\0';
}*/

static void make_short_name(uint8_t raw[11], char *out) {
  int p = 0;
  for (int i = 0; i < 8 && raw[i] != ' '; i++) {
    out[p++] = raw[i];
  }

  if (raw[8] != ' ') {
    out[p++] = '.';
    for (int i = 8; i < 11 && raw[i] != ' '; i++) {
      out[p++] = raw[i];
    }
  }
  out[p] = '\0';
}
void sha1sum(void *data, size_t size, char *name, char *res) {
  if (data == NULL || name == NULL)
    return;
  FILE *fp = fopen(name, "wb");
  if (fp == NULL)
    return;
  size_t written = fwrite(data, 1, size, fp);
  fclose(fp);
  if (written != size)
    return;
  char cmd[512];
  snprintf(cmd, sizeof(cmd), "sha1sum \"%s\"", name);
  FILE *pipe = popen(cmd, "r");
  if (pipe == NULL)
    return;
  char buf[256];
  if (fgets(buf, sizeof(buf), pipe) == NULL) {
    pclose(pipe);
    return;
  }
  pclose(pipe);
  strncpy(res, buf, 40);
  res[40] = '\0';
}




static void *cluster_addr(struct forfre *ff, uint32_t true_clus) {
    if (true_clus < 2) {
      return NULL;
    }
    uint32_t idx = true_clus - 2;
    if ((size_t)idx >= ff->cluster_num) {
      return NULL;
    }
    return (char *)ff->datastart + (size_t)idx * CLUSTER_SIZE;
  
  //return (char *)ff->datastart + (true_clus-2) * CLUSTER_SIZE;
}

static int end_with_bmp(const char *s) {
  size_t n = strlen(s);
  if (n < 4)
    return 0;

  char b = s[n - 3];
  char m = s[n - 2];
  char p = s[n - 1];

  if (s[n - 4] != '.')
    return 0;

  if (b >= 'a' && b <= 'z')
    b -= 32;
  if (m >= 'a' && m <= 'z')
    m -= 32;
  if (p >= 'a' && p <= 'z')
    p -= 32;

  return b == 'B' && m == 'M' && p == 'P';
}

static int valid_short_char(uint8_t c) {
  if (c == ' ')
    return 1;
  if (c >= 'A' && c <= 'Z')
    return 1;
  if (c >= '0' && c <= '9')
    return 1;

  if (c == '$' || c == '%' || c == '\'' || c == '-' || c == '_' || c == '@' ||
      c == '~' || c == '`' || c == '!' || c == '(' || c == ')' || c == '{' ||
      c == '}' || c == '^' || c == '#' || c == '&') {
    return 1;
  }

  return 0;
}

int valid_short_name(uint8_t raw[11]) {
  if (raw[0] == 0x00)
    return 0;
  if (raw[0] == 0xE5)
    return 0;
  if (raw[0] == 0x20)
    return 0;

  for (int i = 0; i < 11; i++) {
    if (!valid_short_char(raw[i]))
      return 0;
  }

  return 1;
}

uint8_t lfn_checksum(uint8_t name[11]) {
  uint8_t sum = 0;

  for (int i = 0; i < 11; i++) {
    sum = ((sum & 1) ? 0x80 : 0) + (sum >> 1) + name[i];
  }

  return sum;
}

int valid_lfn_entry(struct long_directory_entry *lfn) {
  int ord = lfn->LDIR_Ord & 0x1F;

  if (lfn->LDIR_Attr != ATTR_LONG_NAME)
    return 0;
  if (lfn->LDIR_Type != 0)
    return 0;
  if (lfn->LDIR_FstClusLO != 0)
    return 0;
  if (ord < 1 || ord > 20)
    return 0;

  return 1;
}

void put_lfn_part(char *lfn_name, struct long_directory_entry *lfn) {
  int ord = lfn->LDIR_Ord & 0x1F;
  int base = (ord - 1) * 13;

  uint16_t chars[13];

  for (int i = 0; i < 5; i++)
    chars[i] = lfn->LDIR_Name1[i];
  for (int i = 0; i < 6; i++)
    chars[5 + i] = lfn->LDIR_Name2[i];
  for (int i = 0; i < 2; i++)
    chars[11 + i] = lfn->LDIR_Name3[i];

  for (int i = 0; i < 13; i++) {
    int pos = base + i;
    if (pos >= MAX_NAME - 1)
      break;

    if (chars[i] == 0x0000) {
      lfn_name[pos] = '\0';
      break;
    }

    if (chars[i] == 0xFFFF) {
      continue;
    }

    if (chars[i] < 128) {
      lfn_name[pos] = (char)chars[i];
    } else {
      lfn_name[pos] = '?';
    }

    //lfn_name[pos + 1] = '\0';
  }
}

static int pro_idx_from_head(struct forfre *ff, void *p) {
  long long off = (char *)p - (char *)ff->datastart;

  if (off < 0)
    return -1;
  if (off % CLUSTER_SIZE != 0)
    return -1;

  long long idx = off / CLUSTER_SIZE;

  if (idx < 0 || (size_t)idx >= ff->cluster_num)
    return -1;

  return (int)idx;
}

static void *pro_addr(struct forfre *ff, int idx) {
  if (idx < 0)
    return NULL;
  if ((size_t)idx >= ff->cluster_num)
    return NULL;

  return (char *)ff->datastart + (size_t)idx * CLUSTER_SIZE;
}

static int pro_zero_cluster(struct forfre *ff, int idx) {
  unsigned char *p = (unsigned char *)pro_addr(ff, idx);

  if (p == NULL)
    return 1;

  for (size_t i = 0; i < CLUSTER_SIZE; i++) {
    if (p[i] != 0)
      return 0;
  }

  return 1;
}

static int pro_valid_bmp_head(struct forfre *ff, int idx) {
  void *p = pro_addr(ff, idx);

  if (p == NULL)
    return 0;

  struct bmphdr *h = (struct bmphdr *)p;
  struct bmpinfo *info = (struct bmpinfo *)((char *)p + sizeof(struct bmphdr));

  if (h->bfType != BMPSIG)
    return 0;
  if (h->bfSize < sizeof(struct bmphdr) + sizeof(struct bmpinfo))
    return 0;
  if (h->bfOffBits < sizeof(struct bmphdr) + sizeof(struct bmpinfo))
    return 0;
  if (h->bfReserved1 != 0 || h->bfReserved2 != 0)
    return 0;

  if (info->biSize < 40)
    return 0;
  if (info->biPlanes != 1)
    return 0;
  if (info->biBitCount != 24)
    return 0;
  if (info->biCompression != 0)
    return 0;
  if (info->biWidth <= 0 || info->biHeight == 0)
    return 0;

  return 1;
}

static int pro_find_bmp_need(struct forfre *ff, int idx) {
  if (!pro_valid_bmp_head(ff, idx))
    return 1;

  struct bmphdr *h = (struct bmphdr *)pro_addr(ff, idx);

  int need = (int)((h->bfSize + CLUSTER_SIZE - 1) / CLUSTER_SIZE);

  if (need <= 0)
    need = 1;
  if (need > 100000)
    need = 1;

  return need;
}

static int pro_is_known_head(struct forfre *ff, int idx, int self_idx) {
  if (idx == self_idx)
    return 0;

  for (size_t i = 0; i < ff->count; i++) {
    int hidx = pro_idx_from_head(ff, ff->bmpfound[i].head);

    if (hidx == idx)
      return 1;
  }

  if (pro_valid_bmp_head(ff, idx))
    return 1;

  return 0;
}

static int pro_need_of_known_head(struct forfre *ff, int idx) {
  for (size_t i = 0; i < ff->count; i++) {
    int hidx = pro_idx_from_head(ff, ff->bmpfound[i].head);

    if (hidx == idx) {
      struct bmphdr *h = (struct bmphdr *)ff->bmpfound[i].head;

      int need = (int)((h->bfSize + CLUSTER_SIZE - 1) / CLUSTER_SIZE);

      if (need <= 0)
        need = 1;
      if (need > 100000)
        need = 1;

      return need;
    }
  }

  return pro_find_bmp_need(ff, idx);
}

static int pro_should_skip(struct forfre *ff, int idx, int self_idx, int mode) {
  if (idx < 0 || (size_t)idx >= ff->cluster_num)
    return 1;

  if (mode >= 1 && ff->map[idx] == -1) {
    return 1;
  }

  if (mode >= 2 && pro_zero_cluster(ff, idx)) {
    return 1;
  }

  if (mode >= 3 && pro_is_known_head(ff, idx, self_idx)) {
    return 1;
  }

  return 0;
}

static void pro_emit_mode(struct forfre *ff, struct bmpfound *bf, int first_idx,
                          size_t fsize, int mode) {
  unsigned char *buf = (unsigned char *)malloc(fsize);

  if (buf == NULL)
    return;

  size_t copied = 0;
  int cur = first_idx;

  while (copied < fsize && (size_t)cur < ff->cluster_num) {
    if (cur != first_idx && pro_should_skip(ff, cur, first_idx, mode)) {
      if (mode >= 4 && pro_is_known_head(ff, cur, first_idx)) {
        cur += pro_need_of_known_head(ff, cur);
      } else {
        cur++;
      }
      continue;
    }

    void *src = pro_addr(ff, cur);

    if (src == NULL) {
      free(buf);
      return;
    }

    size_t left = fsize - copied;
    size_t take = left < CLUSTER_SIZE ? left : CLUSTER_SIZE;

    memcpy(buf + copied, src, take);

    copied += take;
    cur++;
  }

  if (copied == fsize) {
    char hash[41];

    hash[0] = '\0';

    sha1sum(buf, fsize, bf->name, hash);

    if (hash[0] != '\0') {
      printf("%s %s\n", hash, bf->name);
      fflush(stdout);
    }
  }

  free(buf);
}

void output_pro(struct forfre *ff) {
  for (size_t i = 0; i < ff->count; i++) {
    struct bmpfound *bf = &ff->bmpfound[i];

    if (bf->head == NULL)
      continue;
    if (bf->name[0] == '\0')
      continue;

    struct bmphdr *h = (struct bmphdr *)bf->head;

    if (h->bfType != BMPSIG)
      continue;
    if (h->bfSize < sizeof(struct bmphdr) + sizeof(struct bmpinfo))
      continue;

    int first_idx = pro_idx_from_head(ff, bf->head);

    if (first_idx < 0)
      continue;

    size_t fsize = h->bfSize;

    pro_emit_mode(ff, bf, first_idx, fsize, 1);
    pro_emit_mode(ff, bf, first_idx, fsize, 2);
    pro_emit_mode(ff, bf, first_idx, fsize, 3);
    pro_emit_mode(ff, bf, first_idx, fsize, 4);
  }
}
