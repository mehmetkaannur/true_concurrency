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

  // Maximum number of threads determined in run-time according to CPU
  int max_concurrent_threads = 1;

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

  // Helper for computing blurred pixels
  static struct pixel compute_blurred_pixel(struct picture *src, int x, int y) {

    // Get the pixel to blur
    struct pixel center = get_pixel(src, x, y);

    // If boundary pixel, return without modifying
    if(x == 0 || y == 0 || x == src->width - 1 || y == src->height - 1) {
      return center;
    }

    int sum_red = center.red;
    int sum_green = center.green;
    int sum_blue = center.blue;

    // Find sum of the neighbour pixels' RGB values
    for(int dx = -1; dx <= 1; dx++){
      for(int dy = -1; dy <= 1; dy++){
        if(dx != 0 || dy != 0){
          struct pixel nbr = get_pixel(src, x+dx, y+dy);
          sum_red += nbr.red;
          sum_green += nbr.green;
          sum_blue += nbr.blue;
        }
      }
    }

    // Get the average of neighbour pixels' RGB values
    struct pixel result;
    result.red = sum_red / BLUR_REGION_SIZE;
    result.green = sum_green / BLUR_REGION_SIZE;
    result.blue = sum_blue / BLUR_REGION_SIZE;
    return result;
  }

  /* ----- PARALLEL BLUR FUNCTION POINTERS FOR THREADS ----- */

  // Function pointer for row-wise parallel blur
  void *row_blur_func(void *args) {
    struct blur_args *blur_args = (struct blur_args *)args;
    struct picture *src = blur_args->src;
    struct picture *dest = blur_args->dest;
    int row = blur_args->index;

    for(int j = 0; j < src->height; j++) {
      struct pixel rgb = compute_blurred_pixel(src, row, j);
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
      struct pixel rgb = compute_blurred_pixel(src, i, column);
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
    if(rows_per_sector == 0){
      rows_per_sector = 1;
    }
    int start_row = sector * rows_per_sector;
    int end_row = (sector == SECTORS - 1) ? src->width : start_row + rows_per_sector;

    for(int i = start_row; i < end_row; i++) {
      for(int j = 0; j < src->height; j++) {
        struct pixel rgb = compute_blurred_pixel(src, i, j);
        set_pixel(dest, i, j, &rgb);
      }
    }

    // Free the allocated memory for arguments
    free(blur_args);

    // Increase the semaphore
    sem_post(&thread_semaphore);

    return NULL;
  }

  // Function pointer for pixel-wise parallel blur
  void *pixel_blur_func(void *args) {
    struct pixel_blur_args *pb_args = (struct pixel_blur_args *)args;
    struct pixel rgb = compute_blurred_pixel(pb_args->src, pb_args->x, pb_args->y);
    set_pixel(pb_args->dest, pb_args->x, pb_args->y, &rgb);
    
    // Free the allocated memory for arguments
    free(pb_args);

    // Increase the semaphore
    sem_post(&thread_semaphore);

    return NULL;
  }

  // Helper for parallel blur functions to reduce code duplication
  static void run_parallel_blur(struct picture *pic, 
                                int num_tasks,
                                size_t arg_size,
                                void (*init_args_func)(void *arg_ptr, struct picture *src, struct picture *dest, int index),
                                void *(*thread_func)(void*)) 
  {

    // Initialize semaphore
    if(sem_init(&thread_semaphore, 0, max_concurrent_threads) != 0){
      fprintf(stderr, "[!] Failed to initialize semaphore.\n");
      exit(EXIT_FAILURE);
    }

    // Create a temporary picture to store blurred pixels
    struct picture tmp;
    if(!init_picture_from_size(&tmp, pic->width, pic->height)){
      fprintf(stderr, "[!] Failed to initialize temporary picture.\n");
      sem_destroy(&thread_semaphore);
      exit(EXIT_FAILURE);
    }

    // Allocate stack space for threads array
    pthread_t threads[max_concurrent_threads];

    // Counter for total threads
    int thread_count = 0;

    // Iterate over the desired structure in the picture
    for(int task_idx = 0; task_idx < num_tasks; task_idx++) {

      // Wait for an available thread slot
      if(sem_wait(&thread_semaphore) != 0) {
        fprintf(stderr, "[!] Failed to acquire a thread slot.\n");
        
        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Allocate memory for thread arguments
      void *args = malloc(arg_size);
      if(!args){
        fprintf(stderr, "[!] Failed to allocate memory for thread arguments.\n");

        // Wait for existing threads to finish before exiting
        for(int t = 0; t < thread_count; t++){
          pthread_join(threads[t], NULL);
        }

        clear_picture(&tmp);
        sem_destroy(&thread_semaphore);
        exit(EXIT_FAILURE);
      }

      // Initialize arguments accoding to the input function pointer
      init_args_func(args, pic, &tmp, task_idx);

      // Create a new thread
      int thr = pthread_create(&threads[thread_count], NULL, thread_func, args);
      if(thr != 0){
        fprintf(stderr, "[!] Failed to create thread for task %d: %s\n", task_idx, strerror(thr));
        free(args);
        sem_post(&thread_semaphore);
        continue;
      }

      // Increase thread counter
      thread_count++;

      /* If thread limit reached, join first thread on threads list,
        and shift the remaining threads in the list */
      if(thread_count == max_concurrent_threads){
        pthread_join(threads[0], NULL);
        memmove(&threads[0], &threads[1], sizeof(pthread_t) * (max_concurrent_threads - 1));
        thread_count--;
      }
    }

    // Join remaining threads
    for(int t = 0; t < thread_count; t++){
      pthread_join(threads[t], NULL);
    }

    // Clean up memory
    clear_picture(pic);
    overwrite_picture(pic, &tmp);
    sem_destroy(&thread_semaphore);
  }

  /* ----- HELPERS FOR INITIALIZING THREAD ARGUMENTS ----- */
  
  // Helper function for initializing row-wise parallel blur arguments
  static void init_row_args(void *arg_ptr, struct picture *src, struct picture *dest, int index) {
    struct blur_args *args = (struct blur_args *)arg_ptr;
    args->src = src;
    args->dest = dest;
    args->index = index; // Assign row index
  }

  // Helper function for initializing column-wise parallel blur arguments
  static void init_col_args(void *arg_ptr, struct picture *src, struct picture *dest, int index) {
    struct blur_args *args = (struct blur_args *)arg_ptr;
    args->src = src;
    args->dest = dest;
    args->index = index; // Assign column index
  }

  // Helper function for initializing sector-wise parallel blur arguments
  static void init_sector_args(void *arg_ptr, struct picture *src, struct picture *dest, int index) {
    struct blur_args *args = (struct blur_args *)arg_ptr;
    args->src = src;
    args->dest = dest;
    args->index = index; // Assign sector index
  }

  // Helper function for initializing pixel-wise parallel blur arguments
  static void init_pixel_args(void *arg_ptr, struct picture *src, struct picture *dest, int index) {
    struct pixel_blur_args *args = (struct pixel_blur_args *)arg_ptr;
    int x = index / dest->height;
    int y = index % dest->height;
    args->src = src;
    args->dest = dest;
    args->x = x;
    args->y = y;
  }

  /* ----- PARALLEL BLUR FUNCTIONS ----- */

  // Row-wise parallel blur function
  void parallel_blur_per_row(struct picture *pic){
    int num_tasks = pic->width; // Per row
    run_parallel_blur(pic, num_tasks, sizeof(struct blur_args), init_row_args, row_blur_func);
  }

  // Column-wise parallel blur function
  void parallel_blur_per_column(struct picture *pic){
    int num_tasks = pic->height; // Per column
    run_parallel_blur(pic, num_tasks, sizeof(struct blur_args), init_col_args, column_blur_func);
  }

  // Sector-wise parallel blur function
  void parallel_blur_per_sector(struct picture *pic){
    int num_tasks = SECTORS; // Per sector
    run_parallel_blur(pic, num_tasks, sizeof(struct blur_args), init_sector_args, sector_blur_func);
  }

  // Pixel-wise parallel blur function
  void parallel_blur_picture(struct picture *pic){
    int num_tasks = pic->width * pic->height; // Per pixel
    run_parallel_blur(pic, num_tasks, sizeof(struct pixel_blur_args), init_pixel_args, pixel_blur_func);
  }
