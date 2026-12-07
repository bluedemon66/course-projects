#include "labyrinth.h"
#include "../testkit/testkit.h"
#include <assert.h>
#include <getopt.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char *argv[]) {
  static struct option long_options[] = {{"version", no_argument, 0, 'v'},
                                         {"map", required_argument, 0, 'm'},
                                         {"player", required_argument, 0, 'p'},
                                         {"move", required_argument, 0, 'o'},
                                         {0, 0, 0, 0}};
  int opt;
  int option_index = 0;
  // TODO: Implement this function

  Labyrinth *labyrinth = malloc(sizeof(Labyrinth));
  char *mapFilename = NULL;
  char playerId = '\0';
  char *moveDirection = NULL;
  while ((opt = getopt_long(argc, argv, "vm:p:o:", long_options,
                            &option_index)) != -1) {
    switch (opt) {
    case 'v':
      printf("Labyrinth Game version 1.0\n");
      return 0;
    case 'm':
      mapFilename = optarg;
      break;
    case 'p':
      playerId = optarg[0];
      if (!isValidPlayer(playerId)) {
        return 1; // invalid player id
      }
      if (optind == argc) {
        if (!loadMap(labyrinth, mapFilename)) {
          return 1; // failed to load map
        }
        if (!isConnected(labyrinth)) {
          return 1;
        }
        for (int i = 0; i < labyrinth->rows; i++) {
          printf("%s\n", labyrinth->map[i]);
        }
        return 0;
      }
      break;
    case 'o':
      moveDirection = optarg;
      if (!loadMap(labyrinth, mapFilename)) {
        return 1; // failed to load map
      }
      if (!movePlayer(labyrinth, playerId, moveDirection)) {
        return 1; // failed to move player
      } else {
        if (!saveMap(labyrinth, mapFilename)) {
          return 1; // failed to save map
        }
        if (optind == argc) {
          return 0;
        } else {
          return 1;
        }
      }
      break;
    default:
      return 1;
    }
  }
  return 0;
}

int isValidPlayer(char playerId) {
  // TODO: Implement this function
  if (playerId >= '0' && playerId <= '9') {
    return true;
  }
  return false;
}

int loadMap(Labyrinth *labyrinth, const char *filename) {
  // TODO: Implement this function
  FILE *fp = fopen(filename, "r");
  if (fp == NULL) {
    fprintf(stderr, "Error: Could not open file %s\n", filename);
    return false;
  }
  labyrinth->rows = 0;
  char line[MAX_COLS + 2];
  while (fgets(line, sizeof(line), fp) != NULL) {
    if (line[0] == '\n')
      return false;
    int len = strlen(line);
    if (len >= MAX_COLS + 2) {
      return false;
    } else {
      len--; // Remove newline character
    }
    //  Check if the line is too long
    if (labyrinth->rows == 0) {
      labyrinth->cols = len;
    } else if (len != labyrinth->cols) {
      return false;
    } // length must be same
    strcpy(labyrinth->map[labyrinth->rows], line);
    labyrinth->rows++;
    if (labyrinth->rows > MAX_ROWS) {
      return false;
    }
  }
  fclose(fp);
  return true;
}

Position findPlayer(Labyrinth *labyrinth, char playerId) {
  // TODO: Implement this function
  Position pos = {-1, -1};
  for (int i = 0; i < labyrinth->cols; i++) {
    for (int j = 0; j < labyrinth->rows; j++) {
      if (labyrinth->map[j][i] == playerId) {
        pos.row = j;
        pos.col = i;
        return pos;
      }
    }
  }
  return pos;
}

Position findFirstEmptySpace(Labyrinth *labyrinth) {
  // TODO: Implement this function
  Position pos = {-1, -1};
  for (int i = 0; i < labyrinth->cols; i++) {
    for (int j = 0; j < labyrinth->rows; j++) {
      if (labyrinth->map[j][i] == '.') {
        pos.row = j;
        pos.col = i;
        return pos;
      }
    }
  }
  return pos;
}

int isEmptySpace(Labyrinth *labyrinth, int row, int col) {
  // TODO: Implement this function
  if (labyrinth->map[row][col] == '.') {
    return true;
  }
  return false;
}

int movePlayer(Labyrinth *labyrinth, char playerId, const char *direction) {
  // TODO: Implement this function
  Position pos = findPlayer(labyrinth, playerId);
  if (pos.row == -1 || pos.col == -1) {
    Position emptyPos = findFirstEmptySpace(labyrinth);
    if (emptyPos.row == -1 || emptyPos.col == -1) {
      return false; // no empty space
    }
    labyrinth->map[emptyPos.row][emptyPos.col] = playerId;
    pos = emptyPos;
    // return true;
  }
  int newRow = pos.row;
  int newCol = pos.col;
  if (strcmp(direction, "up") == 0) {
    newRow--;
  } else if (strcmp(direction, "down") == 0) {
    newRow++;
  } else if (strcmp(direction, "left") == 0) {
    newCol--;
  } else if (strcmp(direction, "right") == 0) {
    newCol++;
  } else {
    return false;
  }
  if (newRow < 0 || newRow >= labyrinth->rows || newCol < 0 ||
      newCol >= labyrinth->cols) {
    return false;
  }
  if (!isEmptySpace(labyrinth, newRow, newCol)) {
    return false;
  }
  labyrinth->map[pos.row][pos.col] = '.';
  labyrinth->map[newRow][newCol] = playerId;
  return true;
}

int saveMap(Labyrinth *labyrinth, const char *filename) {
  // TODO: Implement this function
  FILE *fp = fopen(filename, "w");
  if (fp == NULL) {
    fprintf(stderr, "Error: Could not open file%s\n", filename);
    return false;
  }
  for (int i = 0; i < labyrinth->rows; i++) {
    fprintf(fp, "%s\n", labyrinth->map[i]);
  }
  fclose(fp);
  return true;
}

// Check if all empty spaces are connected using DFS
void dfs(Labyrinth *labyrinth, int row, int col,
         bool visited[MAX_ROWS][MAX_COLS]) {
  // TODO: Implement this function
  if (row < 0 || row >= labyrinth->rows || col < 0 || col >= labyrinth->cols) {
    return;
  }
  if (labyrinth->map[row][col] != '.' || visited[row][col]) {
    return;
  }
  visited[row][col] = true;
  dfs(labyrinth, row - 1, col, visited);
  dfs(labyrinth, row + 1, col, visited);
  dfs(labyrinth, row, col - 1, visited);
  dfs(labyrinth, row, col + 1, visited);
}

int isConnected(Labyrinth *labyrinth) {
  // TODO: Implement this function
  bool visited[MAX_ROWS][MAX_COLS] = {false};
  Position pos = findFirstEmptySpace(labyrinth);
  if (pos.row == -1 || pos.col == -1) {
    return false;
  }
  dfs(labyrinth, pos.row, pos.col, visited);
  for (int i = 0; i < labyrinth->rows; i++) {
    for (int j = 0; j < labyrinth->cols; j++) {
      if (labyrinth->map[i][j] == '.' && !visited[i][j]) {
        return false;
      }
    }
  }
  return true;
}
