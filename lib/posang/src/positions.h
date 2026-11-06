#ifndef __POSITIONS_H__
#define __POSITIONS_H__

#include <basic_types.h>


class PositionalData {

public:

  position_p origin;
  position_p destination;
  scalar_p course;
  scalar_p distance;
  scalar_p speed;
  scalar_p duration;
  scalar_p offsetDistance;
  int_p offsetDirection;
  double odometer;

  PositionalData();

  void load();
  void save();

  void setOrigin(position_coords p);
  void setCalculatedOrigin(position_coords p);
  void clearOrigin();

  void setDestination(position_coords p);
  void setCalculatedDestination(position_coords p);
  void clearDestination();

  void setCourse(double c);
  void setCalculatedCourse(double c);
  void clearCourse();

  void setDistance(double d);
  void setCalculatedDistance(double d);
  void clearDistance();

  void setSpeed(double s);
  void setCalculatedSpeed(double s);
  void clearSpeed();

  void setDuration(double d);
  void setCalculatedDuration(double d);
  void clearDuration();

  void setOffsetDistance(double od);
  void clearOffsetDistance();
  void setOffsetDirection(int od);
  void clearOffsetDirection();

  void clearCalculated();

  void resetOdometer();

private:

  char buffer[100];
  int length = 0;

  void clearPosition(position_p *p);
  void clearScalar(scalar_p *p);
  void clearCalculatedPosition(position_p *p);
  void clearCalculatedScalar(scalar_p *p);

  void normaliseCourse();

};












extern PositionalData Positions;




#endif