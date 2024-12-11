#ifndef PICLIB_H
#define PICLIB_H

#include "Picture.h"
#include "Utils.h"

  void initialize_thread_count();
  
  // picture transformation routines
  void invert_picture(struct picture *pic);
  void grayscale_picture(struct picture *pic);
  void rotate_picture(struct picture *pic, int angle);
  void flip_picture(struct picture *pic, char plane);
  void blur_picture(struct picture *pic);
  void parallel_blur_per_row(struct picture *pic);
  void parallel_blur_per_column(struct picture *pic);
  void parallel_blur_per_sector(struct picture *pic);
  void parallel_blur_picture(struct picture *pic);

#endif

