#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <math.h>
#include "Utils.h"
#include "Picture.h"
#include "PicProcess.h"

  #define SEC_TO_NANO 1000000000L
  #define MAX_ITERATIONS 1000 // Maximum number of iterations for experiment

// ---------- MAIN PROGRAM ---------- \\

  // Function to get passed time
  static uint64_t get_time_ns(){
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC, &ts) != 0){
      fprintf(stderr, "[!] Failed to get passed time.");
      exit(EXIT_FAILURE);
    }
    return (uint64_t)ts.tv_sec * SEC_TO_NANO + (uint64_t)ts.tv_nsec;
  }

  // Helper function to copy image data from src_pic to dest_pic
  static void copy_picture(struct picture *dest, struct picture *src){
    // Clear dest if it was previously used
    clear_picture(dest);
    dest->img = copy_image(src->img);
    dest->width = src->width;
    dest->height = src->height;
  }

  // Helper function to reload the original source image
  static void reload_source(struct picture *src_pic, const char *path){
    clear_picture(src_pic);
    if(!init_picture_from_file(src_pic, path)){
      fprintf(stderr, "[!] Failed to reload image: %s\n", path);
      exit(EXIT_FAILURE);
    }
  }

  // Function to calculate mean
  static double calculate_mean(double *times, int count){
    double sum = 0.0;
    for (int i = 0; i < count; i++){
      sum += times[i];
    }
    return sum / count;
  }

  // Function to calculate standard deviation
  static double calculate_std_dev(double *times, int count, double mean){
    double sum_sq_diff = 0.0;
    for (int i = 0; i < count; i++){
      double diff = times[i] - mean;
      sum_sq_diff += diff * diff;
    }
    return sqrt(sum_sq_diff / count);
  }

  // Input format: ./blur_opt_exprmt <image_path> <no_of_iterations>
  int main(int argc, char **argv){
    if(argc != 3){
      printf("Usage: %s <input_image_path> <number_of_iterations>\n", argv[0]);
      return EXIT_FAILURE;
    }

    const char *input_path = argv[1];
    int num_iterations = atoi(argv[2]);

    if(num_iterations <= 0 || num_iterations > MAX_ITERATIONS){
      fprintf(stderr, "[!] Number of iterations must be between 1 and %d\n", MAX_ITERATIONS);
      return EXIT_FAILURE;
    }

    printf("Blur Experiment\n");
    printf("Input Image: %s\n", input_path);
    printf("Number of Iterations: %d\n\n", num_iterations);

    // Prepare times arrays for each method
    double seq_times[MAX_ITERATIONS];
    double row_times[MAX_ITERATIONS];
    double col_times[MAX_ITERATIONS];
    double sec_times[MAX_ITERATIONS];
    double pix_times[MAX_ITERATIONS];

    uint64_t start_time, end_time;

    // Load the original image
    struct picture src_pic;
    if(!init_picture_from_file(&src_pic, input_path)){
      fprintf(stderr, "[!] Failed to load image: %s\n", input_path);
      return EXIT_FAILURE;
    }

    // Initialize thread count (max_concurrent_threads) based on CPU
    initialize_thread_count();

    // Perform iterations for each blur method
    for (int iter = 0; iter < num_iterations; iter++){
      // 1. Sequential Blur
      start_time = get_time_ns();
      blur_picture(&src_pic);
      end_time = get_time_ns();
      seq_times[iter] = (double)(end_time - start_time) / SEC_TO_NANO;
      reload_source(&src_pic, input_path);

      // 2. Row-wise Parallel Blur
      start_time = get_time_ns();
      parallel_blur_per_row(&src_pic);
      end_time = get_time_ns();
      row_times[iter] = (double)(end_time - start_time) / SEC_TO_NANO;
      reload_source(&src_pic, input_path);

      // 3. Column-wise Parallel Blur
      start_time = get_time_ns();
      parallel_blur_per_column(&src_pic);
      end_time = get_time_ns();
      col_times[iter] = (double)(end_time - start_time) / SEC_TO_NANO;
      reload_source(&src_pic, input_path);

      // 4. Sector-wise Parallel Blur
      start_time = get_time_ns();
      parallel_blur_per_sector(&src_pic);
      end_time = get_time_ns();
      sec_times[iter] = (double)(end_time - start_time) / SEC_TO_NANO;
      reload_source(&src_pic, input_path);

      // 5. Pixel-wise Parallel Blur
      start_time = get_time_ns();
      parallel_blur_picture(&src_pic);
      end_time = get_time_ns();
      pix_times[iter] = (double)(end_time - start_time) / SEC_TO_NANO;
      reload_source(&src_pic, input_path);
    }

    // Calculate mean and standard deviation for each method
    double seq_mean = calculate_mean(seq_times, num_iterations);
    double row_mean = calculate_mean(row_times, num_iterations);
    double col_mean = calculate_mean(col_times, num_iterations);
    double sec_mean = calculate_mean(sec_times, num_iterations);
    double pix_mean = calculate_mean(pix_times, num_iterations);

    double seq_std = calculate_std_dev(seq_times, num_iterations, seq_mean);
    double row_std = calculate_std_dev(row_times, num_iterations, row_mean);
    double col_std = calculate_std_dev(col_times, num_iterations, col_mean);
    double sec_std = calculate_std_dev(sec_times, num_iterations, sec_mean);
    double pix_std = calculate_std_dev(pix_times, num_iterations, pix_mean);

    // Display results
    printf("Execution Time Results (Mean ± Standard Deviation in seconds):\n");
    printf("-------------------------------------------------------------\n");
    printf("| %-30s | %-15s | %-15s |\n", "Strategy", "Mean Time (s)", "Std Deviation");
    printf("-------------------------------------------------------------\n");
    printf("| %-30s | %-15.6f | %-15.6f |\n", "Sequential Blur", seq_mean, seq_std);
    printf("| %-30s | %-15.6f | %-15.6f |\n", "Row-wise Parallel", row_mean, row_std);
    printf("| %-30s | %-15.6f | %-15.6f |\n", "Column-wise Parallel", col_mean, col_std);
    printf("| %-30s | %-15.6f | %-15.6f |\n", "Sector-wise Parallel", sec_mean, sec_std);
    printf("| %-30s | %-15.6f | %-15.6f |\n", "Pixel-wise Parallel", pix_mean, pix_std);
    printf("-------------------------------------------------------------\n");

    // Clean up
    clear_picture(&src_pic);

    return EXIT_SUCCESS;
  }
