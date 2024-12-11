#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include "Utils.h"
#include "Picture.h"
#include "PicProcess.h"

  #define SEC_TO_NANO 1000000000L

// ---------- MAIN PROGRAM ---------- \\

  // Function to get passed time
  uint64_t get_time_ns() {
      struct timespec ts;
      if(clock_gettime(CLOCK_MONOTONIC, &ts) != 0){
          fprintf(stderr, "[!] Failed to get passed time.");
          exit(EXIT_FAILURE);
      }
      return SEC_TO_NANO * ts.tv_sec + ts.tv_nsec;
  }

  int main(int argc, char **argv){

    printf("Support Code for Running the Blur Optimisation Experiments... \n");
    //TODO: implement your blur optimisation experiments in this file

  }
