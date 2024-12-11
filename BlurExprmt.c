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
    return (uint64_t)ts.tv_sec * SEC_TO_NANO + (uint64_t)ts.tv_nsec;
  }

  // Utility function to copy image data from src_pic to dest_pic using copy_image()
  static void copy_picture(struct picture *dest, struct picture *src) {
      // Clear dest if it was previously used
      clear_picture(dest);
      dest->img = copy_image(src->img);
      dest->width = src->width;
      dest->height = src->height;
  }

  // Utility function to reload the original source image from file
  static void reload_source(struct picture *src_pic, const char *path) {
      clear_picture(src_pic);
      if(!init_picture_from_file(src_pic, path)) {
          fprintf(stderr, "[!] Failed to reload image: %s\n", path);
          exit(EXIT_FAILURE);
      }
  }

  int main(int argc, char **argv){
      if(argc != 2){
        printf("Usage: %s <input_image_path>\n", argv[0]);
        return EXIT_FAILURE;
      }

      const char *input_path = argv[1];
      printf("Blur Optimization Experiment\n");
      printf("Input Image: %s\n", input_path);

      // Load the original image
      struct picture src_pic;
      if(!init_picture_from_file(&src_pic, input_path)){
        fprintf(stderr, "[!] Failed to load image: %s\n", input_path);
        return EXIT_FAILURE;
      }

      // Prepare destination pictures
      struct picture dest_seq, dest_row, dest_col, dest_sec, dest_pix;
      if(!init_picture_from_size(&dest_seq, src_pic.width, src_pic.height) ||
        !init_picture_from_size(&dest_row, src_pic.width, src_pic.height) ||
        !init_picture_from_size(&dest_col, src_pic.width, src_pic.height) ||
        !init_picture_from_size(&dest_sec, src_pic.width, src_pic.height) ||
        !init_picture_from_size(&dest_pix, src_pic.width, src_pic.height)) {

        fprintf(stderr, "[!] Failed to initialize destination images.\n");
        clear_picture(&src_pic);
        return EXIT_FAILURE;
      }

      uint64_t start_time, end_time;
      double seq_time, row_time, col_time, sec_time, pix_time;

      // Initialize thread count (max_concurrent_threads) based on CPU
      initialize_thread_count();

      // 1. Sequential Blur
      printf("\nRunning Sequential Blur...\n");
      start_time = get_time_ns();
      blur_picture(&src_pic);  // Apply sequential blur
      end_time = get_time_ns();
      seq_time = (double)(end_time - start_time) / SEC_TO_NANO;
      printf("Sequential Blur Time: %.6f seconds\n", seq_time);

      // Copy src_pic into dest_seq
      copy_picture(&dest_seq, &src_pic);

      // Reload the original source image
      reload_source(&src_pic, input_path);

      // 2. Row-wise Parallel Blur
      printf("\nRunning Row-wise Parallel Blur...\n");
      start_time = get_time_ns();
      parallel_blur_per_row(&src_pic); 
      end_time = get_time_ns();
      row_time = (double)(end_time - start_time) / SEC_TO_NANO;
      printf("Row-wise Parallel Blur Time: %.6f seconds\n", row_time);

      copy_picture(&dest_row, &src_pic);
      reload_source(&src_pic, input_path);

      // 3. Column-wise Parallel Blur
      printf("\nRunning Column-wise Parallel Blur...\n");
      start_time = get_time_ns();
      parallel_blur_per_column(&src_pic);
      end_time = get_time_ns();
      col_time = (double)(end_time - start_time) / SEC_TO_NANO;
      printf("Column-wise Parallel Blur Time: %.6f seconds\n", col_time);

      copy_picture(&dest_col, &src_pic);
      reload_source(&src_pic, input_path);

      // 4. Sector-wise Parallel Blur
      printf("\nRunning Sector-wise Parallel Blur...\n");
      start_time = get_time_ns();
      parallel_blur_per_sector(&src_pic);
      end_time = get_time_ns();
      sec_time = (double)(end_time - start_time) / SEC_TO_NANO;
      printf("Sector-wise Parallel Blur Time: %.6f seconds\n", sec_time);

      copy_picture(&dest_sec, &src_pic);
      reload_source(&src_pic, input_path);

      // 5. Pixel-wise Parallel Blur
      printf("\nRunning Pixel-wise Parallel Blur...\n");
      start_time = get_time_ns();
      parallel_blur_picture(&src_pic); 
      end_time = get_time_ns();
      pix_time = (double)(end_time - start_time) / SEC_TO_NANO;
      printf("Pixel-wise Parallel Blur Time: %.6f seconds\n", pix_time);

      copy_picture(&dest_pix, &src_pic);

      // Save blurred images
      printf("\nSaving Blurred Images...\n");
      if(!save_picture_to_file(&dest_seq, "blur_sequential.jpg")) {
          fprintf(stderr, "[!] Failed to save blur_sequential.jpg\n");
      }
      if(!save_picture_to_file(&dest_row, "blur_row_parallel.jpg")) {
          fprintf(stderr, "[!] Failed to save blur_row_parallel.jpg\n");
      }
      if(!save_picture_to_file(&dest_col, "blur_column_parallel.jpg")) {
          fprintf(stderr, "[!] Failed to save blur_column_parallel.jpg\n");
      }
      if(!save_picture_to_file(&dest_sec, "blur_sector_parallel.jpg")) {
          fprintf(stderr, "[!] Failed to save blur_sector_parallel.jpg\n");
      }
      if(!save_picture_to_file(&dest_pix, "blur_pixel_parallel.jpg")) {
          fprintf(stderr, "[!] Failed to save blur_pixel_parallel.jpg\n");
      }
      printf("Blurred images saved successfully.\n");

      // Display execution times
      printf("\nExecution Time Results (in seconds):\n");
      printf("-------------------------------------------------------------\n");
      printf("| %-30s | %-10s |\n", "Strategy", "Time (s)");
      printf("-------------------------------------------------------------\n");
      printf("| %-30s | %-10.6f |\n", "Sequential Blur", seq_time);
      printf("| %-30s | %-10.6f |\n", "Row-wise Parallel", row_time);
      printf("| %-30s | %-10.6f |\n", "Column-wise Parallel", col_time);
      printf("| %-30s | %-10.6f |\n", "Sector-wise Parallel", sec_time);
      printf("| %-30s | %-10.6f |\n", "Pixel-wise Parallel", pix_time);
      printf("-------------------------------------------------------------\n");

      // Clean up
      clear_picture(&src_pic);
      clear_picture(&dest_seq);
      clear_picture(&dest_row);
      clear_picture(&dest_col);
      clear_picture(&dest_sec);
      clear_picture(&dest_pix);

      return EXIT_SUCCESS;
  }
