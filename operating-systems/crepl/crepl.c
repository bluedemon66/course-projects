#include <dlfcn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
// Compile a function definition and load it
// fun() defined should keep until program exit,so we compile it to a shared
// object and load it,then delete the shared object file
int ifadd = 0;
int compile_and_load_function(const char *function_def, int fd_test,
                              char *tmp_c_test, int fd, char *tmp_c) {
  pid_t pid = fork();
  if (pid < 0) {
    perror("fork failed");
    return -1;
  } else if (pid == 0) {
    // Child process: compile the function definition
    FILE *fp = fopen(tmp_c_test, "w");
    if (!fp) {
      perror("fopen failed");
      _exit(1);
    }
    fprintf(fp, "%s\n", function_def);
    fflush(fp);
    fclose(fp);
    execlp("gcc", "gcc", "-fPIC", "-shared", tmp_c_test, "-o",
           "/tmp/crepl_temp.so", NULL);
    perror("execlp failed");
    _exit(1);
  } else {
    // Parent process: wait for the child to finish
    int status;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) &&
        WEXITSTATUS(status) == 0) { // function_def is valid,add into file;
      // Load the compiled shared object
      printf("Added : %s\n", function_def);
      fflush(stdout);
      pid_t pid_add = fork();
      if (pid_add < 0) {
        perror("fork failed");
        return -1;
      } else if (pid_add == 0) {
        // Child process: add the function definition to the main shared object
        ifadd = 1;
        FILE *fp_add = fopen(tmp_c, "a");
        if (!fp_add) {
          perror("fopen failed");
          _exit(1);
        }
        fprintf(fp_add, "%s\n", function_def);
        fflush(fp_add);
        fclose(fp_add);
        unlink("tmp/crepl_temp.so");
        execlp("gcc", "gcc", "-fPIC", "-shared", tmp_c, "-o",
               "/tmp/crepl_main.so", NULL);
        perror("execlp failed");
        _exit(1);
      } else {
        // Parent process: wait for the child to finish
        int status_add;
        waitpid(pid_add, &status_add, 0);
        if (WIFEXITED(status_add) && WEXITSTATUS(status_add) == 0) {
          // Load the updated shared object
          void *handle = dlopen("/tmp/crepl_main.so", RTLD_LAZY);
          if (!handle) {
            fprintf(stderr, "dlopen failed: %s\n", dlerror());
            return -1;
          }
          dlclose(handle);
        } else {
          fprintf(stderr, "Failed to add function definition\n");
          return -1;
        }
      }
    } else {
      fprintf(stderr, "Compilation failed\n");
      return -1;
    }
  }
  return 0;
}

// Evaluate an expression
// system() is banned;
int evaluate_expression(const char *expression, int *result, int fd_exp,
                        char *tmp_c_exp) {
  pid_t pid = fork();
  if (pid < 0) {
    perror("fork failed");
    return -1;
  } else if (pid == 0) {
    // Child process: evaluate the expression
    FILE *fp_exp = fopen(tmp_c_exp, "w");
    if (!fp_exp) {
      perror("fopen failed");
      _exit(1);
    }
    fprintf(fp_exp,
            "#include <stdio.h>\nint main() {\n    printf(\"%%d\\n\", %s);\n   "
            " return 0;\n}\n",
            expression);
    fclose(fp_exp);
    if (access("/tmp/crepl_main.so", F_OK) == 0) {
      execlp("gcc", "gcc", "-Wno-implicit-function-declaration", tmp_c_exp,
             "/tmp/crepl_main.so", "-o", "/tmp/crepl_expr", NULL);
    } else {
      execlp("gcc", "gcc", "-Wno-implicit-function-declaration", tmp_c_exp,
             "-o", "/tmp/crepl_expr", NULL);
    }
    perror("execlp failed");
    _exit(1);
  } else {
    // Parent process: wait for the child to finish
    int status;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
      int pipefd[2];
      if (pipe(pipefd) == -1) {
        perror("pipe failed");
        return -1;
      }
      pid_t run_pid = fork();
      if (run_pid < 0) {
        perror("fork failed");
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
      } else if (run_pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execl("/tmp/crepl_expr", "/tmp/crepl_expr", NULL);
        perror("execl failed");
        _exit(1);
      } else {
        close(pipefd[1]);
        char buffer[128];
        ssize_t n = read(pipefd[0], buffer, sizeof(buffer) - 1);
        close(pipefd[0]);
        int run_status;
        waitpid(run_pid, &run_status, 0);
        if (WIFEXITED(run_status) && WEXITSTATUS(run_status) == 0 && n > 0) {
          buffer[n] = '\0';
          *result = atoi(buffer);
        } else {
          fprintf(stderr, "Execution failed\n");
          return -1;
        }
      }
    } else {
      fprintf(stderr, "Compilation failed\n");
      return -1;
    }
  }
  return 0;
}
// if input is a function definition, compile and load it,function always start
// with "int",if not,it is expression, evaluate it and print the result if input
// is an expression, evaluate it and print the result
int main(int argc, char *argv[]) {
  unlink("/tmp/crepl_main.so");
  unlink("/tmp/crepl_expr");
  unlink("/tmp/crepl_temp.so");
  char input[4096];
  char tmp_c[] = "/tmp/crepl_temp_XXXXXX";
  int fd = mkstemp(tmp_c);
  if (fd < 0) {
    perror("mkstemp failed");
    _exit(1);
  }
  char *tmp_c_format = malloc(strlen(tmp_c) + 3); // for ".c"
  sprintf(tmp_c_format, "%s.c", tmp_c);
  rename(tmp_c, tmp_c_format);
  // Clean up any leftover shared object from previous runs

  while (true) {
    printf("crepl> ");
    fflush(stdout);
    if (!fgets(input, sizeof(input), stdin)) {
      break; // EOF
    }
    // Remove trailing newline
    input[strcspn(input, "\n")] = 0;
    if (strncmp(input, "int", 3) == 0) {
      // Function definition
      char tmp_c_test[] = "/tmp/crepl_temp_XXXXXX";
      int fd_test = mkstemp(tmp_c_test);
      if (fd_test < 0) {
        perror("mkstemp failed");
        _exit(1);
      }
      char *tmp_c_format_test = malloc(strlen(tmp_c_test) + 3); // for ".c"
      sprintf(tmp_c_format_test, "%s.c", tmp_c_test);
      rename(tmp_c_test,
             tmp_c_format_test); // Rename to have .c extension for compilation
      if (compile_and_load_function(input, fd_test, tmp_c_format_test, fd,
                                    tmp_c_format) < 0) {
        fprintf(stderr, "Failed to compile and load function\n");
      }
      unlink(tmp_c_format_test);    // Clean up temporary file
      unlink("/tmp/crepl_temp.so"); // Clean up temporary shared object
      free(tmp_c_format_test);

    } else {
      // Expression
      int result;
      char tmp_c_exp[] = "/tmp/crepl_expr_temp_XXXXXX";
      int fd_exp = mkstemp(tmp_c_exp);
      if (fd_exp < 0) {
        perror("mkstemp failed");
        _exit(1);
      }
      char *tmp_c_exp_format = malloc(strlen(tmp_c_exp) + 3); // for ".c"
      sprintf(tmp_c_exp_format, "%s.c", tmp_c_exp);
      rename(tmp_c_exp,
             tmp_c_exp_format); // Rename to have .c extension for compilation

      if (evaluate_expression(input, &result, fd_exp, tmp_c_exp_format) < 0) {
        fprintf(stderr, "Failed to evaluate expression\n");
      } else {
        printf("%d\n", result);
      }

      unlink(tmp_c_exp_format);     // Clean up temporary file
      unlink("/tmp/crepl_expr.so"); // Clean up temporary shared object
      free(tmp_c_exp_format);
    }
  }
  unlink(tmp_c_format); // Clean up main temporary file
  free(tmp_c_format);
  unlink("/tmp/crepl_main.so"); // Clean up main shared object
  return 0;
}
