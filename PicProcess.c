#include "PicProcess.h"

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/resource.h>
#include <limits.h>

  #define NO_RGB_COMPONENTS 3
  #define BLUR_REGION_SIZE 9
  #define SECTORS 64 // Number of sectors in sector-wise parallel implementation
  #define THREADS_IF_LIMIT_FAILS 1024 // Number of threads assumed in the OS, if getting max thread limit fails

  // Maximum number of threads determined in run-time according to CPU
  int max_concurrent_threads = 1;

  // Struct to pass arguments to thread functions for pixel-wise blur
  struct pixel_blur_args {
    struct picture *src;
    struct picture *dest;
    int x;
    int y;
  };

  // Struct to pass arguments to thread functions for row-wise, column-wise, sector-wise blur
  struct blur_args {
  struct picture *src;
  struct picture *dest;
  int index;
  };

  // Semaphore for excessive thread's waiting for each other
  sem_t thread_semaphore;

  // Function to determine the number of allowed concurrent threads
  static int get_max_allowed_threads() {
    struct rlimit limit;
    if (getrlimit(RLIMIT_NPROC, &limit) == 0) {
        // Bound maximum number of threads by INT_MAX for safety
        uint64_t val = (uint64_t)limit.rlim_cur;
        if (val > (uint64_t)INT_MAX) {
            val = INT_MAX;
        }
        return (int)val;
    }

    // If we can't get the limit, then assume there are pre-defined number of threads
    return THREADS_IF_LIMIT_FAILS; 
  }

  void initialize_thread_count() {
    max_concurrent_threads = get_max_allowed_threads();
    printf("[*] Detected %d allowed concurrent threads. Setting max_concurrent_threads to %d.\n",
           max_concurrent_threads, max_concurrent_threads);
  }


  void invert_picture(struct picture *pic){
    // iterate over each pixel in the picture
    for(int i = 0 ; i < pic->width; i++){
      for(int j = 0 ; j < pic->height; j++){
        struct pixel rgb = get_pixel(pic, i, j);
        
        // invert RGB values of pixel
        rgb.red = MAX_PIXEL_INTENSITY - rgb.red;
        rgb.green = MAX_PIXEL_INTENSITY - rgb.green;
        rgb.blue = MAX_PIXEL_INTENSITY - rgb.blue;
        
        // set pixel to inverted RBG values
        set_pixel(pic, i, j, &rgb);
      }
    }   
  }

  void grayscale_picture(struct picture *pic){
    // iterate over each pixel in the picture
    for(int i = 0 ; i < pic->width; i++){
      for(int j = 0 ; j < pic->height; j++){
        struct pixel rgb = get_pixel(pic, i, j);
        
        // compute gray average of pixel's RGB values
        int avg = (rgb.red + rgb.green + rgb.blue) / NO_RGB_COMPONENTS;
        rgb.red = avg;
        rgb.green = avg;
        rgb.blue = avg;
        
        // set pixel to gray-scale RBG value
        set_pixel(pic, i, j, &rgb);
      }
    }    
  }

  void rotate_picture(struct picture *pic, int angle){
    // capture current picture size
    int new_width = pic->width;
    int new_height = pic->height;
  
    // adjust output picture size as necessary
    if(angle == 90 || angle == 270){
      new_width = pic->height;
      new_height = pic->width;
    }
    
    // make new temporary picture to work in
    struct picture tmp;
    init_picture_from_size(&tmp, new_width, new_height);     
  
    // iterate over each pixel in the picture
    for(int i = 0 ; i < new_width; i++){
      for(int j = 0 ; j < new_height; j++){
        struct pixel rgb;
        // determine rotation angle and execute corresponding pixel update
        switch(angle){
          case(90):
            rgb = get_pixel(pic, j, new_width -1 - i); 
            break;
          case(180):
            rgb = get_pixel(pic, new_width - 1 - i, new_height - 1 - j);
            break;
          case(270):
            rgb = get_pixel(pic, new_height - 1 - j, i);
            break;
          default:
            printf("[!] rotate is undefined for angle %i (must be 90, 180 or 270)\n", angle);
            clear_picture(&tmp);
            clear_picture(pic);
            exit(IO_ERROR);
        }
        set_pixel(&tmp, i,j, &rgb);
      }
    }
    
    // clean-up the old picture and replace with new picture
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
  }

  void flip_picture(struct picture *pic, char plane){
    // make new temporary picture to work in
    struct picture tmp;
    init_picture_from_size(&tmp, pic->width, pic->height);
    
    // iterate over each pixel in the picture
    for(int i = 0 ; i < tmp.width; i++){
      for(int j = 0 ; j < tmp.height; j++){    
        struct pixel rgb;
        // determine flip plane and execute corresponding pixel update
        switch(plane){
          case('V'):
            rgb = get_pixel(pic, i, tmp.height - 1 - j);
            break;
          case('H'):
            rgb = get_pixel(pic, tmp.width - 1 - i, j);
            break;
          default:
            printf("[!] flip is undefined for plane %c\n", plane);
            clear_picture(&tmp);
            clear_picture(pic);
            exit(IO_ERROR);
        } 
        set_pixel(&tmp, i, j, &rgb);
      }
    }

    // clean-up the old picture and replace with new picture
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
  }

  void blur_picture(struct picture *pic){
    // make new temporary picture to work in
    struct picture tmp;
    init_picture_from_size(&tmp, pic->width, pic->height);
  
    // iterate over each pixel in the picture
    for(int i = 0 ; i < tmp.width; i++){
      for(int j = 0 ; j < tmp.height; j++){
      
        // set-up a local pixel on the stack
        struct pixel rgb = get_pixel(pic, i, j);
        
        // don't need to modify boundary pixels
        if(i != 0 && j != 0 && i != tmp.width - 1 && j != tmp.height - 1){
        
          // set up running RGB component totals for pixel region
          int sum_red = rgb.red;
          int sum_green = rgb.green;
          int sum_blue = rgb.blue;
      
          // check the surrounding pixel region
          for(int n = -1; n <= 1; n++){
            for(int m = -1; m <= 1; m++){
              if(n != 0 || m != 0){
                rgb = get_pixel(pic, i+n, j+m);
                sum_red += rgb.red;
                sum_green += rgb.green;
                sum_blue += rgb.blue;
              }
            }
          }
      
          // compute average pixel RGB value
          rgb.red = sum_red / BLUR_REGION_SIZE;
          rgb.green = sum_green / BLUR_REGION_SIZE;
          rgb.blue = sum_blue / BLUR_REGION_SIZE;
        }
      
        // set pixel to computed region RBG value (unmodified if boundary)
        set_pixel(&tmp, i, j, &rgb);
      }
    }
    
    // clean-up the old picture and replace with new picture
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
  }

    // Function pointer for row-wise parallel blur
    void *row_blur_func(void *args) {
    struct blur_args *blur_args = (struct blur_args *)args;
    struct picture *src = blur_args->src;
    struct picture *dest = blur_args->dest;
    int row = blur_args->index;

    for(int j = 0; j < src->height; j++) {
      struct pixel rgb = get_pixel(src, row, j);

      // Prevent modifying boundary pixels
      if(row != 0 && j != 0 && row != src->width - 1 && j != src->height - 1){
        int sum_red = rgb.red;
        int sum_green = rgb.green;
        int sum_blue = rgb.blue;

        for(int m = -1; m <= 1; m++){
          for(int n = -1; n <= 1; n++){
            if(m != 0 || n != 0){
              struct pixel neighbor = get_pixel(src, row + m, j + n);
              sum_red += neighbor.red;
              sum_green += neighbor.green;
              sum_blue += neighbor.blue;
            }
          }
        }

        rgb.red = sum_red / BLUR_REGION_SIZE;
        rgb.green = sum_green / BLUR_REGION_SIZE;
        rgb.blue = sum_blue / BLUR_REGION_SIZE;
      }

      set_pixel(dest, row, j, &rgb);
    }

    // Free the allocated memory for arguments
    free(blur_args);

    // Increase the semaphore
    sem_post(&thread_semaphore);

    return NULL;
  }

  // Function pointer for column-wise parallel blur
  void *column_blur_func(void *args) {
    struct blur_args *blur_args = (struct blur_args *)args;
    struct picture *src = blur_args->src;
    struct picture *dest = blur_args->dest;
    int column = blur_args->index;

    for(int i = 0; i < src->width; i++) {
      struct pixel rgb = get_pixel(src, i, column);

      // Prevent modifying boundary pixels
      if(i != 0 && column != 0 && i != src->width - 1 && column != src->height - 1){
        int sum_red = rgb.red;
        int sum_green = rgb.green;
        int sum_blue = rgb.blue;

        for(int m = -1; m <= 1; m++){
          for(int n = -1; n <= 1; n++){
            if(m != 0 || n != 0){
              struct pixel neighbor = get_pixel(src, i + m, column + n);
              sum_red += neighbor.red;
              sum_green += neighbor.green;
              sum_blue += neighbor.blue;
            }
          }
        }

        rgb.red = sum_red / BLUR_REGION_SIZE;
        rgb.green = sum_green / BLUR_REGION_SIZE;
        rgb.blue = sum_blue / BLUR_REGION_SIZE;
      }

      set_pixel(dest, i, column, &rgb);
    }

    // Free the allocated memory for arguments
    free(blur_args);

    // Increase the semaphore
    sem_post(&thread_semaphore);

    return NULL;
  }

  // Function pointer for sector-wise parallel blur
  void *sector_blur_func(void *args) {
    struct blur_args *blur_args = (struct blur_args *)args;
    struct picture *src = blur_args->src;
    struct picture *dest = blur_args->dest;
    int sector = blur_args->index;

    int rows_per_sector = src->width / SECTORS;
    int start_row = sector * rows_per_sector;
    int end_row = (sector == SECTORS - 1) ? src->width : start_row + rows_per_sector;

    for(int i = start_row; i < end_row; i++) {
      for(int j = 0; j < src->height; j++) {
        struct pixel rgb = get_pixel(src, i, j);

        // Prevent modifying boundary pixels
        if(i != 0 && j != 0 && i != src->width - 1 && j != src->height - 1){
          int sum_red = rgb.red;
          int sum_green = rgb.green;
          int sum_blue = rgb.blue;

          for(int m = -1; m <= 1; m++){
            for(int n = -1; n <= 1; n++){
              if(m != 0 || n != 0){
                struct pixel neighbor = get_pixel(src, i + m, j + n);
                sum_red += neighbor.red;
                sum_green += neighbor.green;
                sum_blue += neighbor.blue;
              }
            }
          }

          rgb.red = sum_red / BLUR_REGION_SIZE;
          rgb.green = sum_green / BLUR_REGION_SIZE;
          rgb.blue = sum_blue / BLUR_REGION_SIZE;
        }

        set_pixel(dest, i, j, &rgb);
      }
    }

    // Free the allocated memory for arguments
    free(blur_args);

    // Release the semaphore slot
    sem_post(&thread_semaphore);

    return NULL;
  }

  // Function pointer for pixel-wise parallel blur
  void *pixel_blur_func(void *args) {
    struct pixel_blur_args *pb_args = (struct pixel_blur_args *)args;
    struct picture *src = pb_args->src;
    struct picture *dest = pb_args->dest;
    int i = pb_args->x;
    int j = pb_args->y;
    
    struct pixel rgb = get_pixel(src, i, j);
    
    // Prevent modifying boundry pixels
    if(i != 0 && j != 0 && i != src->width - 1 && j != src->height - 1){
      int sum_red = rgb.red;
      int sum_green = rgb.green;
      int sum_blue = rgb.blue;
      
      for(int m = -1; m <= 1; m++){
        for(int n = -1; n <= 1; n++){
          if(m != 0 || n != 0){
            struct pixel neighbor = get_pixel(src, i + m, j + n);
            sum_red += neighbor.red;
            sum_green += neighbor.green;
            sum_blue += neighbor.blue;
          }
        }
      }
      
      rgb.red = sum_red / BLUR_REGION_SIZE;
      rgb.green = sum_green / BLUR_REGION_SIZE;
      rgb.blue = sum_blue / BLUR_REGION_SIZE;
    }
    
    set_pixel(dest, i, j, &rgb);
    
    // Free the allocated memory for arguments
    free(pb_args);
    
    // Increase the semaphore
    sem_post(&thread_semaphore);
    
    return NULL;
  }

    // Row-wise parallel blur function
    void parallel_blur_per_row(struct picture *pic){

    // Initialize semaphore
    if(sem_init(&thread_semaphore, 0, max_concurrent_threads) != 0){
      fprintf(stderr, "[!] Failed to initialize semaphore for row-wise parallel blur.\n");
      exit(EXIT_FAILURE);
    }

    // Create a temporary picture to store blurred pixels
    struct picture tmp;
    if(!init_picture_from_size(&tmp, pic->width, pic->height)){
      fprintf(stderr, "[!] Failed to initialize temporary picture for row-wise parallel blur.\n");
      sem_destroy(&thread_semaphore);
      exit(EXIT_FAILURE);
    }

    // Allocate stack space for threads array
    pthread_t threads[max_concurrent_threads];

    // Counter for total threads
    int thread_count = 0;

    // Iterate over each row in the picture
    for(int i = 0 ; i < pic->width; i++){

      // Allocate memory for thread arguments
      struct blur_args *args = malloc(sizeof(struct blur_args));
      if(args == NULL){
        fprintf(stderr, "[!] Failed to allocate memory for thread arguments in row-wise parallel blur.\n");

        // Wait for running threads to terminate before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      args->src = pic;
      args->dest = &tmp;
      args->index = i;  // Assign row number

      // Wait for an available thread slot
      if(sem_wait(&thread_semaphore) != 0){
        fprintf(stderr, "[!] Failed to acquaire a thread slot.\n");
        free(args);

        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }
        
        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Create a new thread
      int thr = pthread_create(&threads[thread_count], NULL, row_blur_func, args);

      if(thr != 0){
        fprintf(stderr, "[!] Failed to create thread for row %d: %s\n", i, strerror(thr));
        free(args);
        sem_post(&thread_semaphore);  // Increase semaphore on failure
        continue;
      }

      thread_count++;

      /* If thread limit reached, join first thread on threads list,
        and shift the remaining threads in the list */
      if(thread_count == max_concurrent_threads){
        pthread_join(threads[0], NULL);
        memmove(&threads[0], &threads[1], sizeof(pthread_t) * (max_concurrent_threads - 1));
        thread_count--;
      }
    }

    // Join the remaining threads
    for(int t = 0; t < thread_count; t++){
      pthread_join(threads[t], NULL);
    }

    // Clean up
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
    sem_destroy(&thread_semaphore);
  }

  // Column-wise parallel blur function
  void parallel_blur_per_column(struct picture *pic){

    // Initialize semaphore
    if(sem_init(&thread_semaphore, 0, max_concurrent_threads) != 0){
      fprintf(stderr, "[!] Failed to initialize semaphore for column-wise parallel blur.\n");
      exit(EXIT_FAILURE);
    }

    // Create a temporary picture to store blurred pixels
    struct picture tmp;
    if(!init_picture_from_size(&tmp, pic->width, pic->height)){
      fprintf(stderr, "[!] Failed to initialize temporary picture for column-wise parallel blur.\n");
      sem_destroy(&thread_semaphore);
      exit(EXIT_FAILURE);
    }

    // Allocate stack space for threads array
    pthread_t threads[max_concurrent_threads];

    // Counter for total threads
    int thread_count = 0;

    // Iterate over each column in the picture
    for(int j = 0 ; j < pic->height; j++){

      // Allocate memory for thread arguments
      struct blur_args *args = malloc(sizeof(struct blur_args));
      if(args == NULL){
        fprintf(stderr, "[!] Failed to allocate memory for thread arguments in column-wise parallel blur.\n");

        // Wait for running threads to terminate before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      args->src = pic;
      args->dest = &tmp;
      args->index = j;  // Assign column number

      // Wait for an available thread slot
      if(sem_wait(&thread_semaphore) != 0){
        fprintf(stderr, "[!] Failed to acquaire a thread slot.\n");
        free(args);

        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }
        
        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Create a new thread
      int thr = pthread_create(&threads[thread_count], NULL, column_blur_func, args);

      if(thr != 0){
        fprintf(stderr, "[!] Failed to create thread for column %d: %s\n", j, strerror(thr));
        free(args);
        sem_post(&thread_semaphore);  // Increase semaphore on failure
        continue;
      }

      thread_count++;

      /* If thread limit reached, join first thread on threads list,
        and shift the remaining threads in the list */
      if(thread_count == max_concurrent_threads){
        pthread_join(threads[0], NULL);
        memmove(&threads[0], &threads[1], sizeof(pthread_t) * (max_concurrent_threads - 1));
        thread_count--;
      }
    }

    // Join the remaining threads
    for(int t = 0; t < thread_count; t++){
      pthread_join(threads[t], NULL);
    }

    // Clean up
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
    sem_destroy(&thread_semaphore);
  }

  // Sector-wise parallel blur function
  void parallel_blur_per_sector(struct picture *pic){

    // Initialize semaphore
    if(sem_init(&thread_semaphore, 0, max_concurrent_threads) != 0){
      fprintf(stderr, "[!] Failed to initialize semaphore for sector-wise parallel blur.\n");
      exit(EXIT_FAILURE);
    }

    // Create a temporary picture to store blurred pixels
    struct picture tmp;
    if(!init_picture_from_size(&tmp, pic->width, pic->height)){
      fprintf(stderr, "[!] Failed to initialize temporary picture for sector-wise parallel blur.\n");
      sem_destroy(&thread_semaphore);
      exit(EXIT_FAILURE);
    }

    // Allocate stack space for threads array
    pthread_t threads[max_concurrent_threads];

    // Counter for total threads
    int thread_count = 0;

    int rows_per_sector = pic->width / SECTORS;
    if(rows_per_sector == 0) rows_per_sector = 1; // Ensure at least one row per sector

    // Iterate over each sector in the picture
    for(int s = 0 ; s < SECTORS; s++){

      // Calculate start and end rows for the sector
      int start_row = s * rows_per_sector;
      int end_row = (s == SECTORS - 1) ? pic->width : start_row + rows_per_sector;

      // Allocate memory for thread arguments
      struct blur_args *args = malloc(sizeof(struct blur_args));
      if(args == NULL){
        fprintf(stderr, "[!] Failed to allocate memory for thread arguments in sector-wise parallel blur.\n");

        // Wait for running threads to terminate before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      args->src = pic;
      args->dest = &tmp;
      args->index = s;  // Sector number

      // Wait for an available thread slot
      if(sem_wait(&thread_semaphore) != 0){
        fprintf(stderr, "[!] Failed to acquaire a thread slot.\n");
        free(args);

        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }
        
        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Create a new thread
      int thr = pthread_create(&threads[thread_count], NULL, sector_blur_func, args);

      if(thr != 0){
        fprintf(stderr, "[!] Failed to create thread for sector %d: %s\n", s, strerror(thr));
        free(args);
        sem_post(&thread_semaphore);  // Increase semaphore on failure
        continue;
      }

      thread_count++;

      /* If thread limit reached, join first thread on threads list,
        and shift the remaining threads in the list */
      if(thread_count == max_concurrent_threads){
        pthread_join(threads[0], NULL);
        memmove(&threads[0], &threads[1], sizeof(pthread_t) * (max_concurrent_threads - 1));
        thread_count--;
      }
    }

    // Join the remaining threads
    for(int t = 0; t < thread_count; t++){
      pthread_join(threads[t], NULL);
    }

    // Clean up
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
    sem_destroy(&thread_semaphore);
  }
    
  // Pixel-wise parallel blur function
  void parallel_blur_picture(struct picture *pic){

  // Initialize semaphore
  if(sem_init(&thread_semaphore, 0, max_concurrent_threads) != 0){
    fprintf(stderr, "[!] Failed to initialize semaphore for parallel blur.\n");
    exit(EXIT_FAILURE);
  }

  // Create a temporary picture to store blurred pixels
  struct picture tmp;
  if(!init_picture_from_size(&tmp, pic->width, pic->height)){
    fprintf(stderr, "[!] Failed to initialize temporary picture for parallel blur.\n");
    sem_destroy(&thread_semaphore);
    exit(EXIT_FAILURE);
  }

  // Allocate stack space for threads array 
  pthread_t threads[max_concurrent_threads];

  // Counter for total threads
  int thread_count = 0;

  // Iterate over each pixel in the picture
  for(int i = 0 ; i < pic->width; i++){
    for(int j = 0 ; j < pic->height; j++){ 

      // Allocate memory for thread arguments
      struct pixel_blur_args *args = malloc(sizeof(struct pixel_blur_args));
      if(args == NULL){
        fprintf(stderr, "[!] Failed to allocate memory for thread arguments in parallel blur.\n");

        // Wait for running threads to terminate before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      args->src = pic;
      args->dest = &tmp;
      args->x = i;
      args->y = j;

      // Wait for an available thread slot
      if(sem_wait(&thread_semaphore) != 0){
        fprintf(stderr, "[!] Failed to acquaire a thread slot.\n");
        free(args);

        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }
        
        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Create a new thread
      int thr = pthread_create(&threads[thread_count], NULL, pixel_blur_func, args);

      if(thr != 0){
        fprintf(stderr, "[!] Failed to create thread for pixel (%d, %d): %s\n", i, j, strerror(thr));
        free(args);
        sem_post(&thread_semaphore);  // Increase semaphore on failure
        continue;
      }

      thread_count++;

      /* If thread limit reached, join first thread on threads list,
         and shift the remaining threads in the list */
      if(thread_count == max_concurrent_threads){
        pthread_join(threads[0], NULL);
        memmove(&threads[0], &threads[1], sizeof(pthread_t) * (max_concurrent_threads - 1));
        thread_count--;
      }
    }
  }

  // Join the remaining threads
  for(int t = 0; t < thread_count; t++){
    pthread_join(threads[t], NULL);
  }

  // Clean up
  clear_picture(pic);
  overwrite_picture(pic, &tmp);
  sem_destroy(&thread_semaphore);
  }
