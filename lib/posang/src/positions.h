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

  void setOrigin(const position_coords p);
  void setCalculatedOrigin(const position_coords p);
  void clearOrigin();

  void setDestination(const position_coords p);
  void setCalculatedDestination(const position_coords p);
  void clearDestination();

  void setCourse(const double c);
  void setCalculatedCourse(const double c);
  void clearCourse();

  void setDistance(const double d);
  void setCalculatedDistance(const double d);
  void clearDistance();

  void setSpeed(const double s);
  void setCalculatedSpeed(const double s);
  void clearSpeed();

  void setDuration(const double d);
  void setCalculatedDuration(const double d);
  void clearDuration();

  void setOffsetDistance(const double od);
  void clearOffsetDistance();
  void setOffsetDirection(const int od);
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

  void processLine();
  void save();

  provenance_option getProvenance(int i);
  char provenanceToChar(provenance_option p);
};












extern PositionalData Positions;




#endif