#include "angles.h"

#include <Arduino.h>

double rad2deg(double rads) {
  return RAD_TO_DEG * rads;
}

double deg2rad(double degs) {
  return DEG_TO_RAD * degs;
}

double crs_ang(double v) {
  return 90.0 - v;
}

