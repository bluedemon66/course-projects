#include <ctype.h>
#include <dirent.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
struct treelink {
  char *name;
  pid_t pid;
  struct treelink **children;
  size_t num_children;
};
pid_t visited[32768];
struct treelink *linklist[32768];
int visited_count = 0;
int root_pointer = -1;
static void print_tree(struct treelink *root, const char *prefix, int is_last,
                       int show_pids) {
  if (prefix[0] != '\0') {
    printf("%s%s", prefix, is_last ? "`- " : "|- ");
  }
  printf("%s", root->name);
  if (show_pids)
    printf("(%d)", root->pid);
  printf("\n");

  for (size_t i = 0; i < root->num_children; i++) {
    char new_prefix[1024];
    if (prefix[0] == '\0') {
      snprintf(new_prefix, sizeof(new_prefix), "%s", is_last ? "   " : "|  ");
    } else {
      snprintf(new_prefix, sizeof(new_prefix), "%s%s", prefix,
               is_last ? "   " : "|  ");
    }
    print_tree(root->children[i], new_prefix,
               (int)(i == root->num_children - 1), show_pids);
  }
}

static int read_comm(pid_t pid, char *buf, size_t n) {
  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/comm", pid);
  FILE *f = fopen(path, "r");
  if (!f)
    return -1;
  if (!fgets(buf, (int)n, f)) {
    fclose(f);
    return -1;
  }
  buf[strcspn(buf, "\n")] = 0;
  fclose(f);
  return 0;
} // know pid name

static int get_ppid_from_stat(pid_t pid, pid_t *ppid_out) {
  char path[64], line[4096];
  snprintf(path, sizeof(path), "/proc/%d/stat", pid);
  FILE *f = fopen(path, "r");
  if (!f)
    return -1;
  if (!fgets(line, sizeof(line), f)) {
    fclose(f);
    return -1;
  }
  fclose(f);

  int id, ppid;
  char comm[256], state;
  if (sscanf(line, "%d (%255[^)]) %c %d", &id, comm, &state, &ppid) != 4)
    return -1;
  *ppid_out = (pid_t)ppid;
  return 0;
}
int isvisited(pid_t pid) {
  for (int i = 0; i < visited_count; i++) {
    if (visited[i] == pid)
      return i;
  }
  if (pid == 0) {
    root_pointer = visited_count;
  }
  visited[visited_count] = pid;
  struct treelink *newlink = malloc(sizeof(struct treelink));
  newlink->pid = pid;
  char *name = malloc(256);
  read_comm(pid, name, sizeof(name));
  newlink->name = name;
  newlink->children = malloc(0);
  newlink->num_children = 0;
  linklist[visited_count] = newlink;
  visited_count++;
  return -1;
}
static int build_tree(struct treelink *child) {
  int ppid;
  get_ppid_from_stat(child->pid, &ppid);
  int num = isvisited(ppid);
  if (num == -1) {
    linklist[visited_count - 1]->children =
        realloc(linklist[visited_count - 1]->children,
                sizeof(struct treelink *) *
                    (linklist[visited_count - 1]->num_children + 1));

    linklist[visited_count - 1]
        ->children[linklist[visited_count - 1]->num_children] = child;

    linklist[visited_count - 1]->num_children++;
    return build_tree(linklist[visited_count - 1]);
  } else {
    struct treelink *parent = linklist[num];
    parent->children =
        realloc(parent->children,
                sizeof(struct treelink *) * (parent->num_children + 1));

    parent->children[parent->num_children] = child;
    parent->num_children++;
    return 0;
  }
}
int compare_by_pid(const void *a, const void *b) {
  struct treelink *aa = *(struct treelink **)a;
  struct treelink *bb = *(struct treelink **)b;
  return aa->pid - bb->pid;
}
void sort_tree(struct treelink *node, int sort_by_pid) {
  if (sort_by_pid) {
    qsort(node->children, node->num_children, sizeof(struct treelink *),
          compare_by_pid);
  }
  for (size_t i = 0; i < node->num_children; i++) {
    sort_tree(node->children[i], sort_by_pid);
  }
}
int main(int argc, char *argv[]) {
  int show_pids = 0;
  int sort_by_pid = 0;
  int opt;
  struct option long_options[] = {{"show-pids", no_argument, NULL, 'p'},
                                  {"numeric-sort", no_argument, NULL, 'n'},
                                  {"version", no_argument, NULL, 'V'},
                                  {NULL, 0, NULL, 0}};
  while ((opt = getopt_long(argc, argv, "pnV", long_options, NULL)) != -1) {
    switch (opt) {
    case 'p':
      show_pids = 1;
      break;
    case 'n':
      sort_by_pid = 1;
      break;
    case 'V':
      printf("pstree version 1.0\n");
      return 0;
    default:
      fprintf(stderr, "Usage: %s [-p] [-n] [-V]\n", argv[0]);
      return 1;
    }
  }
  /*
      pid_t self = getpid();
      pid_t parent = getppid();

      char self_comm[256] = "?", parent_comm[256] = "?";
      read_comm(self, self_comm, sizeof self_comm);
      read_comm(parent, parent_comm, sizeof parent_comm);

      printf("%s(%d)\n", parent_comm, parent);
  */

  DIR *d = opendir("/proc");
  if (!d) {
    perror("opendir /proc");
    return 1;
  }

  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)de->d_name[0]))
      continue;
    pid_t pid = (pid_t)atoi(de->d_name);
    int num = isvisited(pid);
    if (num == -1) {
      build_tree(linklist[visited_count - 1]);
    }
    /*
            pid_t ppid;
            if (get_ppid_from_stat(pid, &ppid) != 0) continue;
            if (ppid != parent) continue;

            char comm[256] = "?";
            read_comm(pid, comm, sizeof comm);

            printf("  |- %s(%d)%s\n", comm, pid, (pid == self) ? "  <== me" :
       "");
    */
  }
  sort_tree(linklist[root_pointer], sort_by_pid);
  print_tree(linklist[root_pointer], "", 1, show_pids);
  return 0;
}
