// #include <fstream>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// Don't include these in another file.
#include "thread-sync.h"
#include "thread.h"

#define BUFFER_SIZE 4096
#define MAX_PATH_LENGTH 1024
#define DEFAULT_PORT 8080
extern char **environ;
#define QUEUESIZE 1024
#define MYLOG
struct task {
  int client_socket;
  long long int request_id;
};
pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
struct task t_queue[QUEUESIZE];
int t_queue_front = 0;
int t_queue_rear = 0;
int t_queue_full() { return (t_queue_rear + 1) % QUEUESIZE == t_queue_front; }
int t_queue_empty() { return t_queue_front == t_queue_rear; }
void t_queue_push(struct task t) {
  if (t_queue_full()) {
    printf("Task queue is full. Cannot add new task.\n");
    printf("rear: %d, front: %d\n", t_queue_rear, t_queue_front);
    return;
  }
  
  t_queue[t_queue_rear] = t;
  t_queue_rear = (t_queue_rear + 1) % QUEUESIZE;
}
struct task t_queue_pop() {
  if (t_queue_empty()) {
    printf("Task queue is empty. Cannot pop task.\n");
    return (struct task){-1, -1}; // Return an invalid task
  }
  
  struct task t = t_queue[t_queue_front];
  t_queue_front = (t_queue_front + 1) % QUEUESIZE;
  return t;
}
long long int maxid = 0;
pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

long long int idnow = 0;
char *log_buffer[QUEUESIZE];
void log_initial(){
    for(int i=0;i<QUEUESIZE;i++){
        log_buffer[i]=NULL;
    }
    
    idnow=0;
}



// Revise this.
void handle_request(struct task t);
void *T_worker(void *arg);
// Call this.
void log_request(const char *method, const char *path, int status_code,long long int id);

int main(int argc, char *argv[]) {
  // Socket variables
  int server_socket, client_socket;
  struct sockaddr_in server_addr, client_addr;
  socklen_t client_len = sizeof(client_addr);

  // Get port from command line or use default
  int port = (argc > 1) ? atoi(argv[1]) : DEFAULT_PORT;

  // Set up signal handler for SIGPIPE to prevent crashes
  // when client disconnects
  signal(SIGPIPE, SIG_IGN);

  // Create socket
  if ((server_socket = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
    perror("Socket creation failed");
    exit(EXIT_FAILURE);
  }

  // Set socket options to reuse address
  // (prevents "Address already in use" errors)
  int opt = 1;
  if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) <
      0) {
    perror("Setsockopt failed");
    exit(EXIT_FAILURE);
  }

  // Configure server address
  memset(&server_addr, 0, sizeof(server_addr));
  server_addr.sin_family = AF_INET; // IPv4
  server_addr.sin_addr.s_addr =
      INADDR_ANY;                     // Accept connections on any interface
  server_addr.sin_port = htons(port); // Convert port to network byte order

  // Bind socket to address and port
  if (bind(server_socket, (struct sockaddr *)&server_addr,
           sizeof(server_addr)) < 0) {
    perror("Bind failed");
    exit(EXIT_FAILURE);
  }

  // Listen for incoming connections with system-defined maximum backlog
  if (listen(server_socket, SOMAXCONN) < 0) {
    perror("Listen failed");
    exit(EXIT_FAILURE);
  }

  printf("Server listening on port %d...\n", port);

  // my add for phase2;
  // create for 4 worker threads;
  int worker_thread_count = 4;
  pthread_t worker_threads[worker_thread_count];
  for (int i = 0; i < 4; i++) {
    pthread_create(&worker_threads[i], NULL, T_worker, NULL);
  }
  // end my add for phase2;

  // Main server loop - accept and process connections indefinitely
  log_initial();
  while (1) {
    // Accept new client connection
    if ((client_socket = accept(server_socket, (struct sockaddr *)&client_addr,
                                &client_len)) < 0) {
      perror("Accept failed");
      continue; // Continue listening for other connections
    }

    // Set timeouts to prevent hanging on slow or dead connections
    struct timeval timeout;
    timeout.tv_sec = 30; // 30 seconds timeout
    timeout.tv_usec = 0;
    setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout,
               sizeof(timeout));
    setsockopt(client_socket, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout,
               sizeof(timeout));

    // Process the client request
    /*//phase1;
    //handle_request(client_socket);
    // */
    // phase2;
    struct task t;
    t.client_socket = client_socket;
    t.request_id = maxid;
    maxid++;
    //printf("New task added to queue: %lld\n", t.request_id);
    pthread_mutex_lock(&queue_lock);
    //printf("New task added to queue: %lld\n", t.request_id);
    //printf("rear: %d, front: %d\n", t_queue_rear, t_queue_front);
    t_queue_push(t);
    pthread_mutex_unlock(&queue_lock);
  }

  // Clean up (note: this code is never reached in this example)
  close(server_socket);
  return 0;
}
int if_cgi_request(char *buffer); // Check if the request is for a CGI script
void handle_cgi_request(
    int client_socket, const char *method,
    const char *path,long long int id); // Handle CGI requests (not implemented yet)
void handle_request(struct task t) {
  int client_socket = t.client_socket;
  char buffer[BUFFER_SIZE];
  int bytes_received;

  // Read request
  bytes_received = recv(client_socket, buffer, BUFFER_SIZE - 1, 0);
  if (bytes_received <= 0) {
    // add one line;
    close(client_socket);
    return;
  }
  buffer[bytes_received] = '\0';

  printf("Got a new request:\n%s\n", buffer);

  // Send "Under construction" response
  if (if_cgi_request(buffer)) {
    char method[16], path[MAX_PATH_LENGTH];
    sscanf(buffer, "%15s %1023s", method, path);
    handle_cgi_request(client_socket, method, path, t.request_id);
    return;
  } else {
    const char *response_body = "Under construction";
    int body_length = strlen(response_body);

    char content_length_header[64];
    sprintf(content_length_header, "Content-Length: %d\r\n", body_length);

    send(client_socket, "HTTP/1.1 200 OK\r\n", 17, 0);
    send(client_socket, "Content-Type: text/plain\r\n", 26, 0);
    send(client_socket, content_length_header, strlen(content_length_header),
         0);
    send(client_socket, "Connection: close\r\n", 19, 0);
    send(client_socket, "\r\n", 2, 0);
    send(client_socket, response_body, body_length, 0);

    // Close the connection
    close(client_socket);
    return;
  }
}

void my_log_request(const char *method, const char *path, int status_code,
                    long long int id) {
  time_t now;
  struct tm *tm_info;
  char timestamp[26];

  time(&now);
  tm_info = localtime(&now);
  strftime(timestamp, 26, "%Y-%m-%d %H:%M:%S", tm_info);

  // In real systems, we write to a log file,
  // like /var/log/nginx/access.log
  char buffer[128];
  sprintf(buffer, "[%s] [%s] [%s] [%d]\n", timestamp, method, path,
          status_code);
  char *thislog = malloc(strlen(buffer) + 1);
  strcpy(thislog, buffer);
  pthread_mutex_lock(&log_lock);
  log_buffer[id % QUEUESIZE] = thislog;
  while (log_buffer[idnow % QUEUESIZE] != NULL) {
    printf("%s", log_buffer[idnow % QUEUESIZE]);
    fflush(stdout);
    free(log_buffer[idnow % QUEUESIZE]);
    log_buffer[idnow % QUEUESIZE] = NULL;
    idnow++;
  }
  pthread_mutex_unlock(&log_lock);
}
void log_request(const char *method, const char *path, int status_code,long long int id) {
#ifdef MYLOG
  my_log_request(method, path, status_code, id);
#else
  time_t now;
  struct tm *tm_info;
  char timestamp[26];

  time(&now);
  tm_info = localtime(&now);
  strftime(timestamp, 26, "%Y-%m-%d %H:%M:%S", tm_info);

  // In real systems, we write to a log file,
  // like /var/log/nginx/access.log
  printf("[%s] [%s] [%s] [%d]\n", timestamp, method, path, status_code);
  fflush(stdout);
#endif
}



// for cgi;
int if_cgi_request(char *buffer) { // Check if the request is for a CGI script
  char method[16], path[MAX_PATH_LENGTH];
  sscanf(buffer, "%15s %1023s", method, path);
  return strncmp(path, "/cgi-bin/", 9) == 0;
}
int if_path_valid(
    const char *path) { // Check if the requested path is valid and exists
  // For simplicity, we only check if the file exists in the current directory
  return access(path, F_OK) == 0;
}
void handle_cgi_request(int client_socket, const char *method,
                        const char *path,long long int id) { // Handle CGI requests;
  // parse the path to get the script name and query string

  char script_path[MAX_PATH_LENGTH];
  char *query_string = NULL;
  char *question_mark = strchr(path, '?');
  if (question_mark) {
    size_t script_length = question_mark - path;
    strncpy(script_path, path, script_length);
    script_path[script_length] = '\0';
    query_string = question_mark + 1;
  } else {
    strncpy(script_path, path, MAX_PATH_LENGTH - 1);
    script_path[MAX_PATH_LENGTH - 1] = '\0';
  }
  // invalid path or program is not exist, return 404;
  const char *fs_path = script_path[0] == '/' ? script_path + 1 : script_path;
  if (!if_path_valid(fs_path)) {
    log_request(method, path, 404, id);
    send(client_socket, "HTTP/1.1 404 Not Found\r\n", 24, 0);
    send(client_socket, "Content-Type: text/plain\r\n", 26, 0);
    send(client_socket, "Connection: close\r\n", 19, 0);
    send(client_socket, "\r\n", 2, 0);
    send(client_socket, "CGI script not found.\n", 22, 0);
    // send(client_socket, fs_path, strlen(fs_path), 0); //for test;
    close(client_socket);
    return;
  }
  //  add environ and execve;
  setenv("REQUEST_METHOD", method, 1);
  if (query_string) {
    setenv("QUERY_STRING", query_string, 1);
  } else {
    setenv("QUERY_STRING", "", 1);
  }
  int output_pipe[2];
  if (pipe(output_pipe) < 0) {
    perror("Pipe failed");
    exit(EXIT_FAILURE);
  }
  pid_t pid = fork();
  if (pid < 0) {
    perror("Fork failed");
    return;
  } else if (pid == 0) {
    // Child process - execute CGI script
    if (dup2(output_pipe[1], STDOUT_FILENO) < 0) {
      perror("Dup2 failed");
      exit(EXIT_FAILURE);
    }
    close(output_pipe[0]);
    close(client_socket);
    execl(fs_path, fs_path, NULL);
    perror("Exec failed");
    exit(EXIT_FAILURE);
  } else {
    // Parent process - read CGI output and send response
    // if program failed, return 500;

    close(output_pipe[1]);
    int status;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
      log_request(method, path, 500, id);
      send(client_socket, "HTTP/1.1 500 Internal Server Error\r\n", 36, 0);
      send(client_socket, "Content-Type: text/plain\r\n", 26, 0);
      send(client_socket, "Connection: close\r\n", 19, 0);
      send(client_socket, "\r\n", 2, 0);
      send(client_socket, "CGI script execution failed.\n", 29, 0);
      close(output_pipe[0]);
      close(client_socket);
      return;
    }
    char cgi_output[BUFFER_SIZE];
    int bytes_read = read(output_pipe[0], cgi_output, BUFFER_SIZE - 1);
    if (bytes_read < 0) {
      perror("Read from CGI failed");
      close(output_pipe[0]);
      return;
    } else {
      cgi_output[bytes_read] = '\0';
      char content_length_header[64];
      sprintf(content_length_header, "Content-Length: %d\r\n", bytes_read);
      int status_code = 200;

      if (strncmp(cgi_output, "HTTP/1.1 ", 9) == 0) {
        status_code = atoi(cgi_output + 9);
      } else if (strncmp(cgi_output, "Status: ", 8) == 0) {
        status_code = atoi(cgi_output + 8);
      }
      log_request(method, path, status_code, id); // Log successful CGI request
      send(client_socket, "HTTP/1.1 200 OK\r\n", 17, 0);
      send(client_socket, "Content-Type: text/plain\r\n", 26, 0);
      send(client_socket, content_length_header, strlen(content_length_header),
           0);
      send(client_socket, "Connection: close\r\n", 19, 0);
      send(client_socket, "\r\n", 2, 0);
      send(client_socket, cgi_output, bytes_read, 0);

      close(output_pipe[0]);
      close(client_socket);
    }
  }
}

// for thread;
void *T_worker(void* arg) { // read arg from queue, and call handle_request;
  while (1) {
    pthread_mutex_lock(&queue_lock);
    if (!t_queue_empty()) {
      struct task t = t_queue_pop();
      pthread_mutex_unlock(&queue_lock);
      handle_request(t);
    } else {
      pthread_mutex_unlock(&queue_lock);
      //printf("Worker thread %ld is idle, waiting for tasks...\n", pthread_self());
      usleep(1000);
    }
  }
}
