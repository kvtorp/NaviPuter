#include <cstdlib>
#include <cstring>
#include <FS.h>
#include <cmath>
#include "positions.h"
#include <SD.h>



PositionalData::PositionalData() {
  origin.provenance = NOT_SET;
  destination.provenance = NOT_SET;
  course.provenance = NOT_SET;
  distance.provenance = NOT_SET;
  speed.provenance = NOT_SET;
  duration.provenance = NOT_SET;
  odometer = 0;
}

const char *topDir PROGMEM = "/loxo";
const char *stateFile PROGMEM = "/loxo/state.txt";

void PositionalData::load() {
  if (!SD.exists(topDir)) {
    SD.mkdir(topDir);
  }

  File state = SD.open(stateFile, FILE_READ);

  if (!state) return;

  while (state.available()) {
    buffer[length] = state.read();

    if (buffer[length] >= 0x20 && length < 99) {
      length++;
      continue;
    }

    buffer[length] = 0;
    processLine();
    length = 0;
  }

  state.close();
}

void PositionalData::processLine() {
  int payloadStart = 0;
  char *endOfParse;

  // The smallest possible entry is a=b
  if (length < 3) return;

  for (int i = 0; i < length; i++) {
    if (buffer[i] == '=') {
      buffer[i] = 0;
      payloadStart = i + 1;
      break;
    }
  }

  switch (buffer[0]) {
    case 'o':
      if (strcmp(buffer, "oria") == 0) {
        origin.position.latitude = strtod(&buffer[payloadStart], &endOfParse);
        return;
      }

      if (strcmp(buffer, "orio") == 0) {
        origin.position.longitude = strtod(&buffer[payloadStart], &endOfParse);
        return;
      }

      if (strcmp(buffer, "orip") == 0) {
        origin.provenance = getProvenance(payloadStart);
        return;
      }
      break;

    case 'd':
      switch (buffer[1]) {
        case 's':
          if (strcmp(buffer, "dsta") == 0) {
            destination.position.latitude = strtod(&buffer[payloadStart], &endOfParse);
            return;
          }
          if (strcmp(buffer, "dsto") == 0) {
            destination.position.longitude = strtod(&buffer[payloadStart], &endOfParse);
            return;
          }
          if (strcmp(buffer, "dstp") == 0) {
            destination.provenance = getProvenance(payloadStart);
            return;
          }
          break;

        case 'i':
          if (strcmp(buffer, "dis") == 0) {
            distance.value = strtod(&buffer[payloadStart], &endOfParse);
            return;
          }
          if (strcmp(buffer, "disp") == 0) {
            distance.provenance = getProvenance(payloadStart);
            return;
          }
          break;

        case 'u':
          if (strcmp(buffer, "dur") == 0) {
            duration.value = strtod(&buffer[payloadStart], &endOfParse);
            return;
          }
          if (strcmp(buffer, "durp") == 0) {
            duration.provenance = getProvenance(payloadStart);
            return;
          }
          break;
      }
      break;

    case 'c':
      if (strcmp(buffer, "crs") == 0) {
        course.value = strtod(&buffer[payloadStart], &endOfParse);
        return;
      }
      if (strcmp(buffer, "crsp") == 0) {
        course.provenance = getProvenance(payloadStart);
        return;
      }
      break;

    case 's':
      if (strcmp(buffer, "spd") == 0) {
        speed.value = strtod(&buffer[payloadStart], &endOfParse);
        return;
      }
      if (strcmp(buffer, "spdp") == 0) {
        speed.provenance = getProvenance(payloadStart);
        return;
      }
      break;
  }
}

provenance_option PositionalData::getProvenance(int i) {
  switch (buffer[i]) {
    case 'P':
      return PROVIDED;
    case 'C':
      return CALCULATED;
    default:
      return NOT_SET;
  }
}

char PositionalData::provenanceToChar(provenance_option p) {
  switch (p) {
    case PROVIDED:
      return 'P';
    case CALCULATED:
      return 'C';
    default:
      return 'N';
  }
}


void PositionalData::save() {

  if (!SD.exists(topDir)) {
    SD.mkdir(topDir);
  }

  if (SD.exists(stateFile)) {
    SD.remove(stateFile);
  }


  File state = SD.open(stateFile, FILE_WRITE);

  if (!state) return;

  if (origin.provenance != NOT_SET) {
    state.printf("oria=%f", origin.position.latitude);
    state.println();
    state.printf("orio=%f", origin.position.longitude);
    state.println();
    state.print("orip=");
    state.println(provenanceToChar(origin.provenance));
  }


  if (destination.provenance != NOT_SET) {
    state.printf("dsta=%f", destination.position.latitude);
    state.println();
    state.printf("dsto=%f", destination.position.longitude);
    state.println();
    state.print("dstp=");
    state.println(provenanceToChar(destination.provenance));
  }

  if (distance.provenance != NOT_SET) {
    state.printf("dis=%f", distance.value);
    state.println();
    state.print("disp=");
    state.println(provenanceToChar(distance.provenance));
  }

  if (duration.provenance != NOT_SET) {
    state.printf("dur=%f", duration.value);
    state.println();
    state.print("durp=");
    state.println(provenanceToChar(duration.provenance));
  }

  if (course.provenance != NOT_SET) {
    state.printf("crs=%f", course.value);
    state.println();
    state.print("crsp=");
    state.println(provenanceToChar(course.provenance));
  }

  if (speed.provenance != NOT_SET) {
    state.printf("spd=%f", speed.value);
    state.println();
    state.print("spdp=");
    state.println(provenanceToChar(speed.provenance));
  }

  state.close();
}


void PositionalData::setOrigin(const position_coords p) {
  origin.position = p;
  origin.provenance = PROVIDED;
  save();
}

void PositionalData::setCalculatedOrigin(const position_coords p) {
  origin.position = p;
  origin.provenance = CALCULATED;
  save();
}

void PositionalData::clearOrigin() {
  clearPosition(&origin);
  save();
}


void PositionalData::setDestination(const position_coords p) {
  destination.position = p;
  destination.provenance = PROVIDED;
  save();
}

void PositionalData::setCalculatedDestination(const position_coords p) {
  destination.position = p;
  destination.provenance = CALCULATED;
  save();
}

void PositionalData::clearDestination() {
  clearPosition(&destination);
  save();
}

void PositionalData::setCourse(const double c) {
  course.value = c;
  course.provenance = PROVIDED;
  normaliseCourse();
  save();
}

void PositionalData::setCalculatedCourse(const double c) {
  course.value = c;
  course.provenance = CALCULATED;
  normaliseCourse();
  save();
}

void PositionalData::normaliseCourse() {
  while (course.value >= 360) {
    course.value -= 360;
  }

  while (course.value < 0) {
    course.value += 360;
  }
}

void PositionalData::clearCourse() {
  clearScalar(&course);
  save();
}

void PositionalData::setDistance(const double d) {
  distance.value = d;
  distance.provenance = PROVIDED;
  save();
}

void PositionalData::setCalculatedDistance(const double d) {
  distance.value = d;
  distance.provenance = CALCULATED;
  save();
}

void PositionalData::clearDistance() {
  clearScalar(&distance);
  save();
  save();
}


void PositionalData::setSpeed(const double s) {
  speed.value = s;
  speed.provenance = PROVIDED;
  save();
}

void PositionalData::setCalculatedSpeed(const double s) {
  save();
  speed.value = s;
  speed.provenance = CALCULATED;
}

void PositionalData::clearSpeed() {
  clearScalar(&speed);
  save();
}


void PositionalData::setDuration(const double d) {
  duration.value = d;
  duration.provenance = PROVIDED;
  save();
}

void PositionalData::setCalculatedDuration(const double d) {
  duration.value = d;
  duration.provenance = CALCULATED;
  save();
}

void PositionalData::clearDuration() {
  clearScalar(&duration);
  save();
}


void PositionalData::setOffsetDistance(const double od) {
  offsetDistance.value = od;
  offsetDistance.provenance = PROVIDED;
}

void PositionalData::clearOffsetDistance() {
  clearScalar(&offsetDistance);
}

void PositionalData::setOffsetDirection(const int od) {
  offsetDirection.value = od;
  offsetDirection.provenance = PROVIDED;
}

void PositionalData::clearOffsetDirection() {
  offsetDirection.value = 0;
  offsetDirection.provenance = NOT_SET;
}


void PositionalData::clearCalculated() {
  clearCalculatedPosition(&origin);
  clearCalculatedPosition(&destination);
  clearCalculatedScalar(&course);
  clearCalculatedScalar(&distance);
  clearCalculatedScalar(&speed);
  clearCalculatedScalar(&duration);
}

void PositionalData::clearPosition(position_p *p) {
  p->position.longitude = 0;
  p->position.latitude = 0;
  p->provenance = NOT_SET;
}

void PositionalData::clearScalar(scalar_p *v) {
  v->value = 0;
  v->provenance = NOT_SET;
}

void PositionalData::clearCalculatedPosition(position_p *p) {
  if (p->provenance == CALCULATED) {
    p->position.longitude = 0;
    p->position.latitude = 0;
    p->provenance = NOT_SET;
  }
}

void PositionalData::clearCalculatedScalar(scalar_p *v) {
  if (v->provenance == CALCULATED) {
    v->value = 0;
    v->provenance = NOT_SET;
  }
}




PositionalData Positions;




























//